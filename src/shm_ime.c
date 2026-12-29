#include "shm_agent_internal.h"

/* Windows-local IPC shared memory to nt-tsf64.dll / nt-tsf32.dll */
static HANDLE         g_local_ime_file = INVALID_HANDLE_VALUE;
static HANDLE         g_local_ime_map  = NULL;
static NtLocalImeShm *g_local_ime      = NULL;

int init_local_ime_ipc(void) {
    /* Grant SYSTEM, Admins, Authenticated Users, ALL APPLICATION PACKAGES (UWP/WinUI3),
     * and ALL RESTRICTED APPLICATION PACKAGES (LPAC) full R/W + Low Mandatory Integrity Label. */
    static const WCHAR kSddl[] =
        L"D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;GA;;;AU)(A;;GA;;;AC)(A;;GA;;;S-1-15-2-2)S:(ML;;NW;;;LW)";
    PSECURITY_DESCRIPTOR sd = NULL;
    SECURITY_ATTRIBUTES sa;
    ZeroMemory(&sa, sizeof(sa));
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = FALSE;
    if (ConvertStringSecurityDescriptorToSecurityDescriptorW(kSddl, SDDL_REVISION_1, &sd, NULL)) {
        sa.lpSecurityDescriptor = sd;
    } else {
        logmsg("[ime] ConvertStringSecurityDescriptor failed err=%lu", GetLastError());
    }

    HANDLE hf = CreateFileW(NT_LOCAL_IME_FILE_PATH, GENERIC_READ | GENERIC_WRITE,
                            FILE_SHARE_READ | FILE_SHARE_WRITE, sd ? &sa : NULL,
                            OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf != INVALID_HANDLE_VALUE) {
        if (sd) {
            SetKernelObjectSecurity(hf, DACL_SECURITY_INFORMATION | LABEL_SECURITY_INFORMATION, sd);
        }
        LARGE_INTEGER sz;
        sz.QuadPart = (LONGLONG)sizeof(NtLocalImeShm);
        SetFilePointerEx(hf, sz, NULL, FILE_BEGIN);
        SetEndOfFile(hf);
    } else {
        logmsg("[ime] CreateFile(%ls) failed err=%lu (falling back to pagefile section)",
               NT_LOCAL_IME_FILE_PATH, GetLastError());
    }

    HANDLE hm = CreateFileMappingW(hf != INVALID_HANDLE_VALUE ? hf : INVALID_HANDLE_VALUE,
                                   sd ? &sa : NULL, PAGE_READWRITE, 0,
                                   (DWORD)sizeof(NtLocalImeShm), NT_LOCAL_IME_MAP_NAME);
    if (hm && sd) {
        SetKernelObjectSecurity(hm, DACL_SECURITY_INFORMATION | LABEL_SECURITY_INFORMATION, sd);
    }
    if (sd) LocalFree(sd);

    if (!hm) {
        logmsg("[ime] CreateFileMapping(%ls) failed err=%lu", NT_LOCAL_IME_MAP_NAME, GetLastError());
        if (hf != INVALID_HANDLE_VALUE) CloseHandle(hf);
        return -1;
    }

    NtLocalImeShm *view = (NtLocalImeShm *)MapViewOfFile(hm, FILE_MAP_READ | FILE_MAP_WRITE,
                                                         0, 0, sizeof(NtLocalImeShm));
    if (!view) {
        logmsg("[ime] MapViewOfFile failed err=%lu", GetLastError());
        CloseHandle(hm);
        if (hf != INVALID_HANDLE_VALUE) CloseHandle(hf);
        return -1;
    }

    ZeroMemory(view, sizeof(*view));
    view->version = NT_LOCAL_IME_VERSION;
    __atomic_store_n(&view->magic, NT_LOCAL_IME_MAGIC, __ATOMIC_RELEASE);

    g_local_ime_file = hf;
    g_local_ime_map  = hm;
    g_local_ime      = view;
    logmsg("[ime] Local TSF IPC ready (%ls, %u bytes, file_backed=%d)",
           NT_LOCAL_IME_MAP_NAME, (unsigned)sizeof(NtLocalImeShm), hf != INVALID_HANDLE_VALUE ? 1 : 0);
    return 0;
}

void activate_nt_tsf_profile(void) {
    static const CLSID kClsidTip = {
        0x9a7c2f10, 0x4e8b, 0x4a31, {0x9d, 0x12, 0x7e, 0x5b, 0x8c, 0x1f, 0x42, 0x01}
    };
    static const GUID kGuidProfile = {
        0x9a7c2f10, 0x4e8b, 0x4a31, {0x9d, 0x12, 0x7e, 0x5b, 0x8c, 0x1f, 0x42, 0x02}
    };
    static const CLSID kClsidProfMgr = {
        0x33c53a50, 0xf456, 0x4884, {0xb0, 0x49, 0x85, 0xfd, 0x64, 0x3e, 0xcf, 0xed}
    };
    static const IID kIidProfMgr = {
        0x71c6e74c, 0x0f28, 0x11d8, {0xa8, 0x2a, 0x00, 0x06, 0x5b, 0x84, 0x43, 0x5c}
    };
    HRESULT hrCo = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ITfInputProcessorProfileMgr *pm = NULL;
    HRESULT hr = CoCreateInstance(&kClsidProfMgr, NULL, CLSCTX_INPROC_SERVER, &kIidProfMgr, (void **)&pm);
    if (SUCCEEDED(hr) && pm) {
        /* 0x0001 = TF_PROFILETYPE_INPUTPROCESSOR, 0x00000001 = TF_IPPMF_FORSESSION | 0x00000004 = DONTCARE */
        HRESULT hra = pm->lpVtbl->ActivateProfile(pm, 0x0001, 0x0409, &kClsidTip, &kGuidProfile,
                                                  NULL, 0x00000001u | 0x00000004u);
        logmsg("[ime] TSF ActivateProfile(FORSESSION) hr=0x%08lx", (unsigned long)hra);
        pm->lpVtbl->Release(pm);
    } else {
        logmsg("[ime] CoCreateInstance(ITfInputProcessorProfileMgr) failed hr=0x%08lx", (unsigned long)hr);
    }
    if (SUCCEEDED(hrCo)) CoUninitialize();
}

static void send_unicode_fallback(const uint16_t *text, uint32_t len) {
    if (!text || len == 0) return;
    if (len > NT_IME_MAX_CHARS) len = NT_IME_MAX_CHARS;
    INPUT inputs[NT_IME_MAX_CHARS * 2];
    ZeroMemory(inputs, sizeof(INPUT) * len * 2);
    for (uint32_t i = 0; i < len; i++) {
        inputs[i * 2 + 0].type = INPUT_KEYBOARD;
        inputs[i * 2 + 0].ki.wScan = text[i];
        inputs[i * 2 + 0].ki.dwFlags = KEYEVENTF_UNICODE;
        inputs[i * 2 + 1].type = INPUT_KEYBOARD;
        inputs[i * 2 + 1].ki.wScan = text[i];
        inputs[i * 2 + 1].ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
    }
    SendInput(len * 2, inputs, sizeof(INPUT));
}

void poll_ime_bridge(void) {
    static uint32_t s_last_local_cseq = 0xFFFFFFFFu;
    static uint32_t s_cmd_seq = 0;
    static DWORD    s_last_gti_ms = 0;
    static int32_t  s_gti_x = 0, s_gti_y = 0, s_gti_h = 0;
    static uint32_t s_gti_valid = 0;
    if (!g_hdr) return;

    /* 1. Drain Linux -> Windows IME commands from IVSHMEM */
    uint32_t ridx = __atomic_load_n(&g_hdr->ime.cmd_read_idx, __ATOMIC_RELAXED);
    uint32_t widx = __atomic_load_n(&g_hdr->ime.cmd_write_idx, __ATOMIC_ACQUIRE);
    while (ridx != widx) {
        NtShmImeCmd cmd = g_hdr->ime.cmd_ring[ridx & (NT_IME_RING_SZ - 1u)];
        ridx++;
        __atomic_store_n(&g_hdr->ime.cmd_read_idx, ridx, __ATOMIC_RELEASE);

        if (++s_cmd_seq == 0) s_cmd_seq = 1;
        cmd.seq = s_cmd_seq;

        HWND tsf_hwnd = NULL;
        int has_tsf = 0;
        if (g_local_ime && g_local_ime->tsf_active && g_local_ime->msg_hwnd != 0) {
            tsf_hwnd = (HWND)(uintptr_t)g_local_ime->msg_hwnd;
            if (IsWindow(tsf_hwnd)) {
                has_tsf = 1;
            } else {
                g_local_ime->tsf_active = 0;
                g_local_ime->msg_hwnd = 0;
                g_local_ime->caret_valid = 0;
            }
        }

        if (has_tsf) {
            uint32_t lw = __atomic_load_n(&g_local_ime->cmd_write_idx, __ATOMIC_RELAXED);
            g_local_ime->cmd_ring[lw & (NT_IME_RING_SZ - 1u)] = cmd;
            __atomic_store_n(&g_local_ime->cmd_write_idx, lw + 1u, __ATOMIC_RELEASE);
            PostMessageW(tsf_hwnd, WM_NT_IME_CMD, (WPARAM)cmd.seq, 0);

            if (cmd.kind == NT_IME_CMD_COMMIT && cmd.len > 0) {
                /* Wait briefly (<15ms) for TSF TIP to commit; if target context rejected/died, fallback cleanly */
                int acked = 0;
                for (int wait = 0; wait < 15; wait++) {
                    if (__atomic_load_n(&g_local_ime->tsf_ack_seq, __ATOMIC_ACQUIRE) == cmd.seq) {
                        acked = 1;
                        break;
                    }
                    Sleep(1);
                }
                if (!acked) {
                    logmsg("[ime] TSF commit seq=%u not acked -> SendInput fallback (len=%u)", cmd.seq, cmd.len);
                    send_unicode_fallback(cmd.text, cmd.len);
                }
            }
        } else if (cmd.kind == NT_IME_CMD_COMMIT && cmd.len > 0) {
            /* Non-TSF window (legacy game / raw console): transparent SendInput(KEYEVENTF_UNICODE) */
            send_unicode_fallback(cmd.text, cmd.len);
        }
    }

    /* 2. Mirror Windows TSF caret/focus state -> IVSHMEM (for Linux XNSpotLocation!) */
    int tsf_has_caret = 0;
    if (g_local_ime) {
        if (g_local_ime->tsf_active && g_local_ime->msg_hwnd != 0 &&
            !IsWindow((HWND)(uintptr_t)g_local_ime->msg_hwnd)) {
            g_local_ime->tsf_active = 0;
            g_local_ime->caret_valid = 0;
            g_local_ime->msg_hwnd = 0;
            __atomic_add_fetch(&g_local_ime->caret_seq, 1u, __ATOMIC_RELEASE);
        }
        uint32_t cseq = __atomic_load_n(&g_local_ime->caret_seq, __ATOMIC_ACQUIRE);
        if (g_local_ime->tsf_active && g_local_ime->caret_valid) tsf_has_caret = 1;
        if (cseq != s_last_local_cseq) {
            s_last_local_cseq = cseq;
            g_hdr->ime.tsf_active  = g_local_ime->tsf_active;
            g_hdr->ime.focus_hwnd  = g_local_ime->focus_hwnd;
            g_hdr->ime.focus_pid   = g_local_ime->active_pid;
            if (g_local_ime->caret_valid) {
                g_hdr->ime.caret_x     = g_local_ime->caret_x;
                g_hdr->ime.caret_y     = g_local_ime->caret_y;
                g_hdr->ime.caret_w     = g_local_ime->caret_w;
                g_hdr->ime.caret_h     = g_local_ime->caret_h;
                g_hdr->ime.caret_valid = 1;
            }
            __atomic_add_fetch(&g_hdr->ime.state_seq, 1u, __ATOMIC_RELEASE);
        }
    }

    /* Live Win32 GetGUIThreadInfo caret tracking (50ms): tracks real blinking '|' caret in
     * Edit/RichEdit/Paint/Classic Notepad even when caret moves by mouse click or box creation! */
    DWORD now = GetTickCount();
    if (now - s_last_gti_ms >= 50) {
        s_last_gti_ms = now;
        HWND fg = GetForegroundWindow();
        GUITHREADINFO gti;
        ZeroMemory(&gti, sizeof(gti));
        gti.cbSize = sizeof(gti);
        uint32_t valid = 0;
        int32_t cx = 0, cy = 0, ch = 20;
        if (fg && GetGUIThreadInfo(GetWindowThreadProcessId(fg, NULL), &gti) &&
            gti.hwndCaret && gti.rcCaret.bottom > gti.rcCaret.top) {
            POINT tl = { gti.rcCaret.left, gti.rcCaret.top };
            POINT br = { gti.rcCaret.right, gti.rcCaret.bottom };
            if (ClientToScreen(gti.hwndCaret, &tl) && ClientToScreen(gti.hwndCaret, &br)) {
                cx = tl.x;
                cy = tl.y;
                ch = (br.y > tl.y) ? (br.y - tl.y) : 20;
                valid = 1;
            }
        }
        if (valid) {
            if (!s_gti_valid || cx != s_gti_x || cy != s_gti_y || ch != s_gti_h ||
                g_hdr->ime.caret_x != cx || g_hdr->ime.caret_y != cy || !g_hdr->ime.caret_valid) {
                s_gti_valid = 1;
                s_gti_x = cx; s_gti_y = cy; s_gti_h = ch;
                g_hdr->ime.focus_hwnd  = (uint32_t)(uintptr_t)fg;
                g_hdr->ime.caret_x     = cx;
                g_hdr->ime.caret_y     = cy;
                g_hdr->ime.caret_w     = 2;
                g_hdr->ime.caret_h     = ch;
                g_hdr->ime.caret_valid = 1;
                __atomic_add_fetch(&g_hdr->ime.state_seq, 1u, __ATOMIC_RELEASE);
            }
        } else if (!tsf_has_caret && s_gti_valid) {
            s_gti_valid = 0;
            g_hdr->ime.caret_valid = 0;
            __atomic_add_fetch(&g_hdr->ime.state_seq, 1u, __ATOMIC_RELEASE);
        }
    }
}
