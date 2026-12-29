#include "shm_agent_internal.h"

/* ==================== Red Hat IVSHMEM Driver Interface ==================== */
static const GUID GUID_DEVINTERFACE_IVSHMEM_LOCAL = {
    0xdf576976, 0x569d, 0x4672, {0x95, 0xa0, 0xf5, 0x7e, 0x4e, 0xa0, 0xb2, 0x10}
};

#define IOCTL_IVSHMEM_REQUEST_PEERID CTL_CODE(FILE_DEVICE_UNKNOWN, 0x800, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_IVSHMEM_REQUEST_SIZE   CTL_CODE(FILE_DEVICE_UNKNOWN, 0x801, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_IVSHMEM_REQUEST_MMAP   CTL_CODE(FILE_DEVICE_UNKNOWN, 0x802, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_IVSHMEM_RELEASE_MMAP   CTL_CODE(FILE_DEVICE_UNKNOWN, 0x803, METHOD_BUFFERED, FILE_ANY_ACCESS)

typedef struct {
    UINT16 peerID;
    UINT64 size;
    PVOID  ptr;
    UINT16 vectors;
} IVSHMEM_MMAP;


/* ==================== Global State ==================== */
static FILE *g_log = NULL;
static FILE *g_dlog = NULL;
static CRITICAL_SECTION g_dlog_cs;

static int64_t win_epoch_ms(void) {
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    uint64_t t = ((uint64_t)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
    return (int64_t)((t - 116444736000000000ULL) / 10000ULL);
}

void logmsg(const char *fmt, ...) {
    if (!g_log) return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(g_log, fmt, ap);
    fprintf(g_log, "\n");
    fflush(g_log);
    va_end(ap);
}

void dtelem(const char *fmt, ...) {
    if (!g_dlog) return;
    EnterCriticalSection(&g_dlog_cs);
    fprintf(g_dlog, "[%lld] ", (long long)win_epoch_ms());
    va_list ap;
    va_start(ap, fmt);
    vfprintf(g_dlog, fmt, ap);
    va_end(ap);
    fputc('\n', g_dlog);
    fflush(g_dlog);
    LeaveCriticalSection(&g_dlog_cs);
}

static HANDLE         g_ivshmem_dev = INVALID_HANDLE_VALUE;
uint8_t       *g_shm_base = NULL;
NtShmHeader   *g_hdr = NULL;
NtShmIconTable *g_icon_tbl = NULL;


CaptureSlot g_slots[NT_SHM_MAX_SLOTS];

static int open_ivshmem(void) {
    HDEVINFO devs = SetupDiGetClassDevsW(&GUID_DEVINTERFACE_IVSHMEM_LOCAL, NULL, NULL,
                                         DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (devs == INVALID_HANDLE_VALUE) {
        logmsg("[shm] SetupDiGetClassDevs failed err=%lu", GetLastError());
        return -1;
    }

    SP_DEVICE_INTERFACE_DATA did;
    ZeroMemory(&did, sizeof(did));
    did.cbSize = sizeof(did);
    if (!SetupDiEnumDeviceInterfaces(devs, NULL, &GUID_DEVINTERFACE_IVSHMEM_LOCAL, 0, &did)) {
        logmsg("[shm] No IVSHMEM device found (err=%lu)", GetLastError());
        SetupDiDestroyDeviceInfoList(devs);
        return -1;
    }

    DWORD req = 0;
    SetupDiGetDeviceInterfaceDetailW(devs, &did, NULL, 0, &req, NULL);
    SP_DEVICE_INTERFACE_DETAIL_DATA_W *det = (SP_DEVICE_INTERFACE_DETAIL_DATA_W *)malloc(req);
    if (!det) { SetupDiDestroyDeviceInfoList(devs); return -1; }
    det->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
    if (!SetupDiGetDeviceInterfaceDetailW(devs, &did, det, req, NULL, NULL)) {
        free(det);
        SetupDiDestroyDeviceInfoList(devs);
        return -1;
    }

    g_ivshmem_dev = CreateFileW(det->DevicePath, GENERIC_READ | GENERIC_WRITE,
                                FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                                OPEN_EXISTING, 0, NULL);
    free(det);
    SetupDiDestroyDeviceInfoList(devs);
    if (g_ivshmem_dev == INVALID_HANDLE_VALUE) {
        logmsg("[shm] CreateFile(IVSHMEM) failed err=%lu", GetLastError());
        return -1;
    }

    IVSHMEM_MMAP mm;
    ZeroMemory(&mm, sizeof(mm));
    DWORD br = 0;
    if (!DeviceIoControl(g_ivshmem_dev, IOCTL_IVSHMEM_REQUEST_MMAP,
                         NULL, 0, &mm, sizeof(mm), &br, NULL) || !mm.ptr) {
        logmsg("[shm] IOCTL_IVSHMEM_REQUEST_MMAP failed err=%lu", GetLastError());
        CloseHandle(g_ivshmem_dev);
        g_ivshmem_dev = INVALID_HANDLE_VALUE;
        return -1;
    }

    logmsg("[shm] Mapped IVSHMEM: ptr=%p size=%llu bytes (%.1f MB)",
           mm.ptr, (unsigned long long)mm.size, (double)mm.size / (1024.0 * 1024.0));
    if (mm.size < NT_SHM_TOTAL_BYTES) {
        logmsg("[shm] ERROR: IVSHMEM size %llu < required %u", (unsigned long long)mm.size, NT_SHM_TOTAL_BYTES);
        return -1;
    }

    g_shm_base = (uint8_t *)mm.ptr;
    g_hdr = (NtShmHeader *)g_shm_base;
    /* Clear control tables (prevents stale bytes from previous SHM version or crashed sessions),
     * while preserving Linux-written whitelist.exe_names/exe_count across agent hot-restarts. */
    int same_abi = (__atomic_load_n(&g_hdr->magic, __ATOMIC_ACQUIRE) == NT_SHM_MAGIC &&
                    __atomic_load_n(&g_hdr->version, __ATOMIC_ACQUIRE) == NT_SHM_VERSION);
    memset((void *)g_hdr->desired, 0, sizeof(g_hdr->desired));
    memset((void *)&g_hdr->ime, 0, sizeof(g_hdr->ime));
    if (!same_abi) {
        memset((void *)&g_hdr->whitelist, 0, sizeof(g_hdr->whitelist));
    }
    memset((void *)&g_hdr->cursor, 0, sizeof(g_hdr->cursor));
    g_hdr->last_down_seq = 0;
    g_hdr->last_down_hwnd = 0;
    g_hdr->last_down_ht = 0;
    /* Keep agent_pid unpublished until refresh_whitelist_verdicts() populates allowed_app_names[]
     * so nt-rail never observes a freshly-restarted agent with allowed_count == 0! */
    __atomic_store_n(&g_hdr->input_read_idx,
                     __atomic_load_n(&g_hdr->input_write_idx, __ATOMIC_ACQUIRE),
                     __ATOMIC_RELEASE);
    for (uint32_t i = 0; i < NT_SHM_MAX_SLOTS; i++) {
        g_hdr->slots[i].data_offset = 0;
        g_hdr->slots[i].width = 0;
        g_hdr->slots[i].height = 0;
        g_hdr->slots[i].applied_gen = 0;
        g_hdr->slots[i].win_state = 0;
    }
    __atomic_store_n(&g_hdr->version, NT_SHM_VERSION, __ATOMIC_RELEASE);
    __atomic_store_n(&g_hdr->magic, NT_SHM_MAGIC, __ATOMIC_RELEASE);

    g_icon_tbl = (NtShmIconTable *)(g_shm_base + NT_ICON_SHM_OFFSET);
    memset((void *)g_icon_tbl, 0, sizeof(*g_icon_tbl));
    __atomic_store_n(&g_icon_tbl->version, NT_ICON_VERSION, __ATOMIC_RELEASE);
    __atomic_store_n(&g_icon_tbl->magic, NT_ICON_MAGIC, __ATOMIC_RELEASE);
    return 0;
}

static void sync_targets_from_shm(void) {
    static uint32_t last_tseq = 0xFFFFFFFFu;
    uint32_t tseq = __atomic_load_n(&g_hdr->target_seq, __ATOMIC_ACQUIRE);
    if (tseq == last_tseq) return;
    last_tseq = tseq;

    uint32_t cnt = __atomic_load_n(&g_hdr->target_count, __ATOMIC_ACQUIRE);
    if (cnt > NT_SHM_MAX_SLOTS) cnt = NT_SHM_MAX_SLOTS;
    uint32_t wanted[NT_SHM_MAX_SLOTS];
    ZeroMemory(wanted, sizeof(wanted));
    for (uint32_t i = 0; i < cnt; i++) {
        wanted[i] = __atomic_load_n(&g_hdr->target_hwnds[i], __ATOMIC_ACQUIRE);
    }

    for (int i = 0; i < (int)NT_SHM_MAX_SLOTS; i++) {
        if (!g_slots[i].hwnd) continue;
        int keep = 0;
        for (uint32_t j = 0; j < cnt; j++) {
            if (wanted[j] == g_slots[i].hwnd) { keep = 1; break; }
        }
        if (!keep) {
            uint32_t old_hwnd = g_slots[i].hwnd;
            logmsg("[shm] -Target slot %d hwnd=0x%x", i, old_hwnd);
            release_slot_wgc(&g_slots[i]);
            ZeroMemory(&g_slots[i], sizeof(g_slots[i]));
            g_hdr->slots[i].hwnd = 0;
            g_hdr->slots[i].applied_gen = 0;
            g_hdr->slots[i].win_state = 0;
            if (g_icon_tbl) g_icon_tbl->slots[i].hwnd = 0;
            for (uint32_t k = 0; k < NT_SHM_MAX_SLOTS; k++) {
                if (g_hdr->desired[k].hwnd == old_hwnd) {
                    g_hdr->desired[k].gen = 0;
                    g_hdr->desired[k].hwnd = 0;
                }
            }
        }
    }

    for (uint32_t j = 0; j < cnt; j++) {
        uint32_t wid = wanted[j];
        if (!wid) continue;
        int found = 0;
        for (int i = 0; i < (int)NT_SHM_MAX_SLOTS; i++) {
            if (g_slots[i].hwnd == wid) { found = 1; break; }
        }
        if (found) continue;
        for (int i = 0; i < (int)NT_SHM_MAX_SLOTS; i++) {
            if (g_slots[i].hwnd == 0) {
                ZeroMemory(&g_slots[i], sizeof(g_slots[i]));
                g_slots[i].hwnd = wid;
                logmsg("[shm] +Target slot %d hwnd=0x%x", i, wid);
                start_wgc_for_slot(&g_slots[i]);
                break;
            }
        }
    }
}

static void poll_win_gui_telemetry(void) {
    static DWORD last_poll_ms = 0;
    static HWND  prev_fg = NULL;
    static DWORD prev_flags = 0xFFFFFFFFu;
    static HWND  prev_cap = NULL;
    static HWND  prev_mvsz = NULL;
    static int   prev_lbtn = -1;

    DWORD now = GetTickCount();
    if (now - last_poll_ms < 5) return;
    last_poll_ms = now;

    HWND fg = GetForegroundWindow();
    GUITHREADINFO gti;
    ZeroMemory(&gti, sizeof(gti));
    gti.cbSize = sizeof(gti);
    if (fg) GetGUIThreadInfo(GetWindowThreadProcessId(fg, NULL), &gti);
    int lbtn = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) ? 1 : 0;

    if (fg != prev_fg || gti.flags != prev_flags || gti.hwndCapture != prev_cap ||
        gti.hwndMoveSize != prev_mvsz || lbtn != prev_lbtn) {
        POINT cur = {0, 0};
        GetCursorPos(&cur);
        dtelem("WIN_GUI_STATE fg=0x%x flags=0x%lx cap=0x%x mvsz=0x%x act=0x%x asyncL=%d cur=(%ld,%ld)",
               (unsigned)(uintptr_t)fg, (unsigned long)gti.flags,
               (unsigned)(uintptr_t)gti.hwndCapture, (unsigned)(uintptr_t)gti.hwndMoveSize,
               (unsigned)(uintptr_t)gti.hwndActive, lbtn, cur.x, cur.y);
        prev_fg = fg;
        prev_flags = gti.flags;
        prev_cap = gti.hwndCapture;
        prev_mvsz = gti.hwndMoveSize;
        prev_lbtn = lbtn;
    }
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPSTR lpCmd, int nShow) {
    (void)hInst; (void)hPrev; (void)lpCmd; (void)nShow;

    HANDLE hMutex = CreateMutexW(NULL, FALSE, L"Local\\NTShmAgentMutex");
    if (hMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(hMutex);
        return 0;
    }

    InitializeCriticalSection(&g_dlog_cs);
    g_log = fopen("C:\\nt-seamless\\shm-agent.log", "w");
    g_dlog = fopen("C:\\nt-seamless\\shm-drag-telemetry.log", "w");
    logmsg("[shm] nt-shm-agent starting...");
    dtelem("WIN_AGENT_START pid=%lu", (unsigned long)GetCurrentProcessId());

    typedef BOOL (WINAPI *PFN_SetDpi)(DPI_AWARENESS_CONTEXT);
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    if (u32) {
        PFN_SetDpi fn = (PFN_SetDpi)(void *)GetProcAddress(u32, "SetProcessDpiAwarenessContext");
        if (fn) fn((DPI_AWARENESS_CONTEXT)-4);
    }

    timeBeginPeriod(1);

    while (open_ivshmem() < 0) {
        Sleep(1000);
    }

    nt_audio_start(g_shm_base);
    logmsg("[shm] Low-latency IVSHMEM audio module started (IAudioClient3 loopback + selectable mic)");

    init_local_ime_ipc();
    activate_nt_tsf_profile();
    init_std_cursors();

    if (init_wgc() == 0) {
        g_hdr->capture_mode = 2;
    } else {
        g_hdr->capture_mode = 1;
    }

    HANDLE hInp = CreateThread(NULL, 0, input_thread_proc, NULL, 0, NULL);
    if (hInp) CloseHandle(hInp);
    logmsg("[shm] High-frequency SHM input thread started (1000Hz ring)");

    /* Populate whitelist + allowed_app_names[] BEFORE announcing agent_pid to Linux */
    refresh_whitelist_verdicts();
    __atomic_store_n(&g_hdr->agent_pid, GetCurrentProcessId(), __ATOMIC_RELEASE);

    for (;;) {
        __atomic_add_fetch(&g_hdr->agent_heartbeat, 1u, __ATOMIC_RELAXED);
        refresh_whitelist_verdicts();
        sync_targets_from_shm();
        poll_win_gui_telemetry();

        int active = 0;
        for (int i = 0; i < (int)NT_SHM_MAX_SLOTS; i++) {
            if (!g_slots[i].hwnd) continue;
            active++;
            apply_desired_geom_for_slot(&g_slots[i]);
            if (!g_slots[i].use_wgc && g_wgc_ready && !g_slots[i].wgc_failed) {
                start_wgc_for_slot(&g_slots[i]);
            }
            if (g_slots[i].use_wgc) {
                poll_wgc_slot(i, &g_slots[i]);
            } else {
                poll_gdi_slot(i, &g_slots[i]);
            }
            poll_slot_icon(i, &g_slots[i]);
        }
        Sleep(active > 0 ? 1 : 30);
    }

    timeEndPeriod(1);
    return 0;
}
