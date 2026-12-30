#include "shm_agent_internal.h"

/* ==================== Process-Tree & RAIL-Launched Window Whitelist ==================== */
typedef struct {
    DWORD pid;
    DWORD ppid;
    char  exe[64];
    int   allowed;
} WlProc;

typedef struct {
    WlProc  *procs;
    int      nproc;
    uint32_t allowed[NT_WL_MAX_HWNDS];
    uint32_t n_allowed;
    uint32_t blocked[NT_WL_MAX_HWNDS];
    uint32_t n_blocked;
} WlEvalCtx;

static void str_to_lower(char *dst, size_t cap, const char *src) {
    size_t i = 0;
    for (; src[i] && i + 1 < cap; i++) {
        dst[i] = (char)tolower((unsigned char)src[i]);
    }
    dst[i] = '\0';
}

static int wl_pid_is_allowed(const WlEvalCtx *c, DWORD pid) {
    for (int i = 0; i < c->nproc; i++) {
        if (c->procs[i].pid == pid) return c->procs[i].allowed;
    }
    return 0;
}

static const char *wl_pid_exe(const WlEvalCtx *c, DWORD pid) {
    for (int i = 0; i < c->nproc; i++) {
        if (c->procs[i].pid == pid) return c->procs[i].exe;
    }
    return "?";
}

BOOL CALLBACK find_uwp_child_cb(HWND ch, LPARAM lp) {
    DWORD *out_pid = (DWORD *)lp;
    char cls[64] = {0};
    if (GetClassNameA(ch, cls, (int)sizeof(cls)) > 0 &&
        strcmp(cls, "Windows.UI.Core.CoreWindow") == 0) {
        DWORD cpid = 0;
        GetWindowThreadProcessId(ch, &cpid);
        if (cpid) {
            *out_pid = cpid;
            return FALSE;
        }
    }
    return TRUE;
}

static const char *wl_hwnd_exe(const WlEvalCtx *c, HWND hwnd) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    const char *exe = wl_pid_exe(c, pid);
    if (strcmp(exe, "applicationframehost.exe") == 0) {
        DWORD cpid = 0;
        EnumChildWindows(hwnd, find_uwp_child_cb, (LPARAM)&cpid);
        if (cpid) {
            const char *cexe = wl_pid_exe(c, cpid);
            if (cexe && cexe[0] && cexe[0] != '?') return cexe;
        }
    }
    return exe;
}

static void wl_add_hwnd(WlEvalCtx *c, HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd)) return;
    uint32_t wid = (uint32_t)(uintptr_t)hwnd;
    for (uint32_t i = 0; i < c->n_allowed; i++) if (c->allowed[i] == wid) return;
    for (uint32_t i = 0; i < c->n_blocked; i++) if (c->blocked[i] == wid) return;

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    int ok = wl_pid_is_allowed(c, pid);
    if (!ok) {
        HWND owner = GetWindow(hwnd, GW_OWNER);
        if (owner) {
            DWORD opid = 0;
            GetWindowThreadProcessId(owner, &opid);
            if (wl_pid_is_allowed(c, opid)) ok = 1;
        }
    }
    if (ok) {
        if (c->n_allowed < NT_WL_MAX_HWNDS) c->allowed[c->n_allowed++] = wid;
    } else {
        if (c->n_blocked < NT_WL_MAX_HWNDS) c->blocked[c->n_blocked++] = wid;
    }
}

static BOOL CALLBACK wl_enum_wnd_cb(HWND hwnd, LPARAM lp) {
    if (!IsWindowVisible(hwnd)) return TRUE;
    wl_add_hwnd((WlEvalCtx *)lp, hwnd);
    return TRUE;
}

void refresh_whitelist_verdicts(void) {
    static DWORD    s_last_ms = 0;
    static uint32_t s_last_eseq = 0xFFFFFFFFu;
    static uint32_t s_last_qseq = 0xFFFFFFFFu;
    static uint32_t s_last_tseq = 0xFFFFFFFFu;
    static uint32_t s_logged_blocked[32];
    static int      s_logged_blocked_cnt = 0;
    if (!g_hdr) return;

    uint32_t eseq = __atomic_load_n(&g_hdr->whitelist.exe_seq, __ATOMIC_ACQUIRE);
    uint32_t qseq = __atomic_load_n(&g_hdr->whitelist.query_seq, __ATOMIC_ACQUIRE);
    uint32_t tseq = __atomic_load_n(&g_hdr->target_seq, __ATOMIC_ACQUIRE);
    DWORD now = GetTickCount();
    /* Re-scan immediately on any query/target/exe change; otherwise poll every 2000ms (power saving) */
    if (eseq == s_last_eseq && qseq == s_last_qseq && tseq == s_last_tseq && (now - s_last_ms < 2000)) return;
    s_last_eseq = eseq;
    s_last_qseq = qseq;
    s_last_tseq = tseq;
    s_last_ms = now;

    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return;

    WlProc procs[512];
    int nproc = 0;
    PROCESSENTRY32 pe;
    ZeroMemory(&pe, sizeof(pe));
    pe.dwSize = sizeof(pe);
    if (Process32First(snap, &pe)) {
        do {
            if (nproc >= 512) break;
            procs[nproc].pid  = pe.th32ProcessID;
            procs[nproc].ppid = pe.th32ParentProcessID;
            str_to_lower(procs[nproc].exe, sizeof(procs[nproc].exe), pe.szExeFile);
            procs[nproc].allowed = 0;
            nproc++;
        } while (Process32Next(snap, &pe));
    }
    CloseHandle(snap);

    /* Find RAIL launcher PIDs (rdpinit.exe / rdpshell.exe) in current session */
    DWORD rdp_launchers[16];
    int n_rdp = 0;
    for (int i = 0; i < nproc; i++) {
        if (strcmp(procs[i].exe, "rdpinit.exe") == 0 || strcmp(procs[i].exe, "rdpshell.exe") == 0) {
            if (n_rdp < 16) rdp_launchers[n_rdp++] = procs[i].pid;
        }
    }

    /* Snapshot explicit RAIL-launched exe basenames from Linux */
    uint32_t ecnt = __atomic_load_n(&g_hdr->whitelist.exe_count, __ATOMIC_ACQUIRE);
    if (ecnt > NT_WL_MAX_EXES) ecnt = NT_WL_MAX_EXES;
    char exes[NT_WL_MAX_EXES][64];
    int explorer_launched = 0;
    int edge_launched = 0;
    for (uint32_t i = 0; i < ecnt; i++) {
        str_to_lower(exes[i], sizeof(exes[i]), g_hdr->whitelist.exe_names[i]);
        if (strcmp(exes[i], "explorer.exe") == 0) explorer_launched = 1;
        if (strcmp(exes[i], "msedge.exe") == 0) edge_launched = 1;
    }

    static const char *const kShellNoise[] = {
        "rdpinit.exe", "rdpshell.exe", "shellappruntime.exe", "svchost.exe",
        "sihost.exe", "startmenuexperiencehost.exe", "shellexperiencehost.exe",
        "searchhost.exe", "searchapp.exe", "textinputhost.exe", "lockapp.exe",
        "widgets.exe", "runtimebroker.exe", "taskhostw.exe", "ctfmon.exe",
        "dwm.exe", "csrss.exe", "winlogon.exe", "systemsettingsbroker.exe",
        "backgroundtaskhost.exe", "nt-shm-agent.exe", "nt-fs-agent.exe", NULL
    };

    /* Seed allowed_pids:
     *   1) Any process whose exe basename was explicitly launched via RAIL (supports UWP/brokered apps)
     *   2) Any process spawned directly by rdpinit.exe / rdpshell.exe (excluding rdpinit/rdpshell itself)
     *   3) When explorer.exe is active, any interactive user app launched via COM/ShellExecute
     *      (e.g. double-clicking music/media/documents -> wmplayer.exe, Photos, PDF viewers),
     *      while still blocking Windows background shell noise & unrequested Edge FRE popups. */
    for (int i = 0; i < nproc; i++) {
        if (strcmp(procs[i].exe, "rdpinit.exe") == 0 || strcmp(procs[i].exe, "rdpshell.exe") == 0) {
            continue;
        }
        for (uint32_t k = 0; k < ecnt; k++) {
            if (exes[k][0] && strcmp(procs[i].exe, exes[k]) == 0) {
                procs[i].allowed = 1;
                break;
            }
        }
        if (!procs[i].allowed) {
            for (int r = 0; r < n_rdp; r++) {
                if (procs[i].ppid == rdp_launchers[r]) {
                    procs[i].allowed = 1;
                    break;
                }
            }
        }
        if (!procs[i].allowed && explorer_launched) {
            int is_noise = 0;
            if (!edge_launched && strcmp(procs[i].exe, "msedge.exe") == 0) is_noise = 1;
            for (int n = 0; !is_noise && kShellNoise[n]; n++) {
                if (strcmp(procs[i].exe, kShellNoise[n]) == 0) is_noise = 1;
            }
            if (!is_noise) procs[i].allowed = 1;
        }
    }

    /* Transitive process-tree propagation: any child/descendant of an allowed app is allowed */
    for (int pass = 0; pass < 8; pass++) {
        int changed = 0;
        for (int i = 0; i < nproc; i++) {
            if (procs[i].allowed) continue;
            for (int j = 0; j < nproc; j++) {
                if (procs[j].allowed && procs[i].ppid == procs[j].pid) {
                    procs[i].allowed = 1;
                    changed = 1;
                    break;
                }
            }
        }
        if (!changed) break;
    }

    WlEvalCtx ctx;
    ZeroMemory(&ctx, sizeof(ctx));
    ctx.procs = procs;
    ctx.nproc = nproc;

    /* Any HWND already accepted/mapped by Linux into target_hwnds[] (e.g. --allow-all / --attach
     * mode, or after an agent hot-restart) must always publish its real exe name in
     * allowed_app_names[] so Linux WM_CLASS + taskbar icons never degrade to nt-win-nt-rail! */
    uint32_t tcnt = __atomic_load_n(&g_hdr->target_count, __ATOMIC_ACQUIRE);
    if (tcnt > NT_SHM_MAX_SLOTS) tcnt = NT_SHM_MAX_SLOTS;
    for (uint32_t i = 0; i < tcnt; i++) {
        uint32_t th = __atomic_load_n(&g_hdr->target_hwnds[i], __ATOMIC_ACQUIRE);
        if (!th) continue;
        HWND thw = (HWND)(uintptr_t)th;
        if (!IsWindow(thw)) continue;
        int dup = 0;
        for (uint32_t k = 0; k < ctx.n_allowed; k++) {
            if (ctx.allowed[k] == th) { dup = 1; break; }
        }
        if (!dup && ctx.n_allowed < NT_WL_MAX_HWNDS) {
            ctx.allowed[ctx.n_allowed++] = th;
        }
    }
    uint32_t qh = __atomic_load_n(&g_hdr->whitelist.query_hwnd, __ATOMIC_ACQUIRE);
    if (qh) wl_add_hwnd(&ctx, (HWND)(uintptr_t)qh);
    EnumWindows(wl_enum_wnd_cb, (LPARAM)&ctx);

    /* Log newly blocked non-whitelisted visible windows once */
    for (uint32_t i = 0; i < ctx.n_blocked; i++) {
        uint32_t bh = ctx.blocked[i];
        int seen = 0;
        for (int j = 0; j < s_logged_blocked_cnt; j++) {
            if (s_logged_blocked[j] == bh) { seen = 1; break; }
        }
        if (!seen) {
            if (s_logged_blocked_cnt < 32) s_logged_blocked[s_logged_blocked_cnt++] = bh;
            DWORD bpid = 0;
            GetWindowThreadProcessId((HWND)(uintptr_t)bh, &bpid);
            logmsg("[wl] BLOCKED hwnd=0x%x pid=%lu exe=%s", bh, (unsigned long)bpid, wl_pid_exe(&ctx, bpid));
        }
    }

    for (uint32_t i = 0; i < ctx.n_allowed; i++) {
        g_hdr->whitelist.allowed_hwnds[i] = ctx.allowed[i];
        const char *exe = wl_hwnd_exe(&ctx, (HWND)(uintptr_t)ctx.allowed[i]);
        snprintf(g_hdr->allowed_app_names[i], sizeof(g_hdr->allowed_app_names[i]), "%s",
                 (exe && exe[0] && exe[0] != '?') ? exe : "");
    }
    g_hdr->whitelist.allowed_count = ctx.n_allowed;
    for (uint32_t i = 0; i < ctx.n_blocked; i++) g_hdr->whitelist.blocked_hwnds[i] = ctx.blocked[i];
    g_hdr->whitelist.blocked_count = ctx.n_blocked;
    __atomic_add_fetch(&g_hdr->whitelist.verdict_seq, 1u, __ATOMIC_RELEASE);
}
