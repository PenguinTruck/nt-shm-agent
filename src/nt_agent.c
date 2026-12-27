#define _WIN32_WINNT 0x0A00
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <dwmapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include "protocol.h"

#ifndef PW_RENDERFULLCONTENT
#define PW_RENDERFULLCONTENT 0x00000002
#endif
#ifndef DWMWA_EXTENDED_FRAME_BOUNDS
#define DWMWA_EXTENDED_FRAME_BOUNDS 9
#endif
#ifndef DWMWA_CLOAKED
#define DWMWA_CLOAKED 14
#endif

#define VMADDR_CID_HOST 2u
#define MAX_TRACKED 128

typedef struct {
    ADDRESS_FAMILY svm_family;
    USHORT         svm_reserved1;
    UINT           svm_port;
    UINT           svm_cid;
} SOCKADDR_VM;

typedef struct {
    HWND     hwnd;
    HWND     owner;
    int      x, y, w, h;
    uint32_t flags;
    char     title[256];
    uint64_t last_hash;
    int      seen;
    int      sent_info;
} TrackedWin;

static TrackedWin g_wins[MAX_TRACKED];
static int        g_win_count = 0;

static CRITICAL_SECTION g_send_lock;
static CRITICAL_SECTION g_drag_lock;
static volatile SOCKET  g_sock = INVALID_SOCKET;
static volatile LONG    g_connected = 0;

/* State for universal SetWinEventHook drag detection (SC_MOVE + manual SetWindowPos) */
static HWND g_drag_watch_hwnd = NULL;
static int  g_drag_watch_vis_x = 0, g_drag_watch_vis_y = 0;
static int  g_drag_watch_full_x = 0, g_drag_watch_full_y = 0;
static int  g_drag_watch_w = 0, g_drag_watch_h = 0;
static int  g_mouse_btn1_down = 0;

/* Optional TCP target if --tcp host:port is passed */
static char g_tcp_host[128] = {0};
static int  g_port = NT_SEAMLESS_PORT;

/* Reusable capture buffers (only used on main capture thread) */
static HDC     g_mem_dc = NULL;
static HBITMAP g_dib = NULL;
static void   *g_dib_bits = NULL;
static int     g_dib_w = 0, g_dib_h = 0;
static uint8_t *g_crop_buf = NULL;
static size_t   g_crop_cap = 0;

static int send_all(SOCKET s, const void *buf, size_t len) {
    const char *p = (const char *)buf;
    int retries = 0;
    while (len > 0) {
        int chunk = (len > 8192) ? 8192 : (int)len;
        int n = send(s, p, chunk, 0);
        if (n <= 0) {
            int err = WSAGetLastError();
            /* viosock can return NTSTATUS STATUS_BUFFER_TOO_SMALL (0xC0000023) when ring is full */
            if ((err == WSAEINTR || err == WSAEWOULDBLOCK || err == WSAENOBUFS ||
                 (unsigned int)err == 0xC0000023u) && retries < 2000) {
                retries++;
                Sleep(1);
                continue;
            }
            fprintf(stderr, "[nt-agent] send failed: n=%d err=%d (0x%08x)\n", n, err, (unsigned)err);
            fflush(stderr);
            return -1;
        }
        retries = 0;
        p += n;
        len -= (size_t)n;
    }
    return 0;
}

static int recv_all(SOCKET s, void *buf, size_t len) {
    char *p = (char *)buf;
    while (len > 0) {
        int n = recv(s, p, (int)len, 0);
        if (n <= 0) {
            int err = WSAGetLastError();
            if (n < 0 && (err == WSAEINTR || err == WSAEWOULDBLOCK)) {
                Sleep(1);
                continue;
            }
            fprintf(stderr, "[nt-agent] recv failed: n=%d err=%d\n", n, err);
            fflush(stderr);
            return -1;
        }
        p += n;
        len -= (size_t)n;
    }
    return 0;
}

static int send_msg(uint32_t type, const void *hdr_body, size_t hdr_len,
                    const void *extra, size_t extra_len) {
    if (!InterlockedCompareExchange(&g_connected, 1, 1)) return -1;
    EnterCriticalSection(&g_send_lock);
    SOCKET s = g_sock;
    if (s == INVALID_SOCKET) {
        LeaveCriticalSection(&g_send_lock);
        return -1;
    }
    MsgHeader mh;
    mh.type = type;
    mh.length = (uint32_t)(hdr_len + extra_len);
    int rc = 0;
    if (send_all(s, &mh, sizeof(mh)) < 0) rc = -1;
    if (rc == 0 && hdr_len > 0 && send_all(s, hdr_body, hdr_len) < 0) rc = -1;
    if (rc == 0 && extra_len > 0 && send_all(s, extra, extra_len) < 0) rc = -1;
    if (rc < 0) {
        InterlockedExchange(&g_connected, 0);
    }
    LeaveCriticalSection(&g_send_lock);
    return rc;
}

static uint64_t fnv1a_64_sampled(const uint8_t *data, size_t len) {
    uint64_t h = 14695981039346656037ULL;
    /* Hash 64-bit words for speed (~1-2 GB/s) */
    const uint64_t *p = (const uint64_t *)data;
    size_t n = len / 8;
    for (size_t i = 0; i < n; i++) {
        h ^= p[i];
        h *= 1099511628211ULL;
    }
    for (size_t i = n * 8; i < len; i++) {
        h ^= data[i];
        h *= 1099511628211ULL;
    }
    return h;
}

static int ensure_dib(int w, int h) {
    if (g_dib && g_dib_w >= w && g_dib_h >= h) return 0;
    if (g_dib) { DeleteObject(g_dib); g_dib = NULL; }
    if (!g_mem_dc) {
        HDC scr = GetDC(NULL);
        g_mem_dc = CreateCompatibleDC(scr);
        ReleaseDC(NULL, scr);
    }
    BITMAPINFO bi;
    ZeroMemory(&bi, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h; /* top-down BGRA32 */
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    g_dib = CreateDIBSection(g_mem_dc, &bi, DIB_RGB_COLORS, &g_dib_bits, NULL, 0);
    if (!g_dib) return -1;
    SelectObject(g_mem_dc, g_dib);
    g_dib_w = w;
    g_dib_h = h;
    return 0;
}

static void get_visible_rect(HWND hwnd, RECT *out_vis, RECT *out_full) {
    GetWindowRect(hwnd, out_full);
    if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, out_vis, sizeof(*out_vis)))) {
        *out_vis = *out_full;
    }
    /* Clamp visible rect inside full rect */
    if (out_vis->left < out_full->left) out_vis->left = out_full->left;
    if (out_vis->top < out_full->top) out_vis->top = out_full->top;
    if (out_vis->right > out_full->right) out_vis->right = out_full->right;
    if (out_vis->bottom > out_full->bottom) out_vis->bottom = out_full->bottom;
}

static int is_shell_class(const char *cls) {
    static const char *ignored[] = {
        "Progman", "WorkerW", "Shell_TrayWnd", "Shell_SecondaryTrayWnd",
        "Shell_InputSwitchTopLevelWindow", "Windows.UI.Core.CoreWindow",
        "ApplicationFrameWindow_Hidden", "DummyDWMListenerWindow",
        "EdgeUiInputTopWndClass", "NativeHWNDHost", "MultitaskingViewFrame",
        "ForegroundStaging", "SearchPane", "TaskListThumbnailWnd",
        NULL
    };
    for (int i = 0; ignored[i]; i++) {
        if (_stricmp(cls, ignored[i]) == 0) return 1;
    }
    return 0;
}

static int is_popup_window(HWND hwnd, const char *cls) {
    if (strcmp(cls, "#32768") == 0) return 1; /* standard Win32 menu */
    LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    LONG_PTR exstyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    HWND owner = GetWindow(hwnd, GW_OWNER);
    if (owner && ((style & WS_POPUP) || (exstyle & WS_EX_TOOLWINDOW))) return 1;
    return 0;
}

static int should_track_window(HWND hwnd, int *out_is_popup) {
    if (!IsWindowVisible(hwnd) || IsIconic(hwnd)) return 0;

    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked != 0)
        return 0;

    char cls[128] = {0};
    GetClassNameA(hwnd, cls, sizeof(cls));
    if (is_shell_class(cls)) return 0;

    /* Ignore our own console window if running inside one */
    if (hwnd == GetConsoleWindow()) return 0;

    RECT vis, full;
    get_visible_rect(hwnd, &vis, &full);
    int w = vis.right - vis.left;
    int h = vis.bottom - vis.top;
    if (w < 24 || h < 24) return 0;

    int popup = is_popup_window(hwnd, cls);
    *out_is_popup = popup;

    if (popup) return 1;

    LONG_PTR exstyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (exstyle & WS_EX_TOOLWINDOW) return 0;
    if (exstyle & WS_EX_NOACTIVATE) return 0;

    /* Filter out zero-title ghost windows unless it's a popup */
    WCHAR wtitle[256] = {0};
    int tlen = GetWindowTextW(hwnd, wtitle, 256);
    if (tlen <= 0) return 0;

    return 1;
}

static TrackedWin *find_or_add_win(HWND hwnd) {
    for (int i = 0; i < g_win_count; i++) {
        if (g_wins[i].hwnd == hwnd) return &g_wins[i];
    }
    if (g_win_count >= MAX_TRACKED) return NULL;
    TrackedWin *tw = &g_wins[g_win_count++];
    ZeroMemory(tw, sizeof(*tw));
    tw->hwnd = hwnd;
    return tw;
}

static BOOL CALLBACK enum_windows_cb(HWND hwnd, LPARAM lparam) {
    (void)lparam;
    int popup = 0;
    if (!should_track_window(hwnd, &popup)) return TRUE;

    TrackedWin *tw = find_or_add_win(hwnd);
    if (!tw) return TRUE;
    tw->seen = 1;

    RECT vis, full;
    get_visible_rect(hwnd, &vis, &full);
    int x = vis.left, y = vis.top;
    int w = vis.right - vis.left, h = vis.bottom - vis.top;

    HWND owner = popup ? GetWindow(hwnd, GW_OWNER) : NULL;
    if (popup && !owner) owner = GetForegroundWindow();
    if (owner == hwnd) owner = NULL;

    uint32_t flags = 0;
    if (popup) flags |= WIN_FLAG_POPUP;
    if (GetForegroundWindow() == hwnd) flags |= WIN_FLAG_FOCUSED;

    WCHAR wtitle[256] = {0};
    GetWindowTextW(hwnd, wtitle, 255);
    char utf8_title[256] = {0};
    WideCharToMultiByte(CP_UTF8, 0, wtitle, -1, utf8_title, sizeof(utf8_title) - 1, NULL, NULL);

    int changed = (!tw->sent_info || tw->x != x || tw->y != y || tw->w != w || tw->h != h ||
                   tw->flags != flags || tw->owner != owner || strcmp(tw->title, utf8_title) != 0);

    tw->x = x; tw->y = y; tw->w = w; tw->h = h;
    tw->flags = flags;
    tw->owner = owner;
    strncpy(tw->title, utf8_title, sizeof(tw->title) - 1);

    if (changed) {
        MsgWinInfo info;
        info.hwnd = (uint64_t)(uintptr_t)hwnd;
        info.owner_hwnd = (uint64_t)(uintptr_t)owner;
        info.x = x; info.y = y; info.w = w; info.h = h;
        info.flags = flags;
        info.title_len = (uint32_t)strlen(tw->title);
        if (send_msg(MSG_WIN_INFO, &info, sizeof(info), tw->title, info.title_len) == 0) {
            tw->sent_info = 1;
        }
    }
    return TRUE;
}

typedef UINT (WINAPI *PFN_GetDpiForWindow)(HWND);
typedef HRESULT (WINAPI *PFN_GetDpiForMonitor)(HMONITOR, int, UINT *, UINT *);
static PFN_GetDpiForWindow  g_pfn_GetDpiForWindow = NULL;
static PFN_GetDpiForMonitor g_pfn_GetDpiForMonitor = NULL;

static void get_window_and_monitor_dpi(HWND hwnd, UINT *out_win_dpi, UINT *out_mon_dpi) {
    UINT mdpi = 96, wdpi = 96;
    if (g_pfn_GetDpiForMonitor) {
        HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        UINT dx = 96, dy = 96;
        if (mon && SUCCEEDED(g_pfn_GetDpiForMonitor(mon, 0 /* MDT_EFFECTIVE_DPI */, &dx, &dy)) && dx > 0) {
            mdpi = dx;
        }
    }
    if (g_pfn_GetDpiForWindow) {
        UINT d = g_pfn_GetDpiForWindow(hwnd);
        wdpi = (d > 0) ? d : mdpi;
    } else {
        wdpi = mdpi;
    }
    *out_win_dpi = wdpi;
    *out_mon_dpi = mdpi;
}

static void capture_and_send_window(TrackedWin *tw) {
    RECT vis, full;
    get_visible_rect(tw->hwnd, &vis, &full);
    int fw = full.right - full.left;
    int fh = full.bottom - full.top;
    int vw = vis.right - vis.left;
    int vh = vis.bottom - vis.top;
    if (fw <= 0 || fh <= 0 || vw <= 0 || vh <= 0 || fw > 4096 || fh > 4096) return;

    if (ensure_dib(fw, fh) < 0) return;

    /* Clear target area before PrintWindow */
    int dib_stride = g_dib_w * 4;
    for (int row = 0; row < fh; row++) {
        memset((uint8_t *)g_dib_bits + (size_t)row * dib_stride, 0, (size_t)fw * 4);
    }

    BOOL ok = PrintWindow(tw->hwnd, g_mem_dc, PW_RENDERFULLCONTENT);
    if (!ok) {
        ok = PrintWindow(tw->hwnd, g_mem_dc, 0);
        if (!ok) return;
    }

    size_t out_stride = (size_t)vw * 4;
    size_t out_bytes = out_stride * (size_t)vh;
    if (out_bytes > g_crop_cap) {
        uint8_t *nb = (uint8_t *)realloc(g_crop_buf, out_bytes);
        if (!nb) return;
        g_crop_buf = nb;
        g_crop_cap = out_bytes;
    }

    int ox = vis.left - full.left;
    int oy = vis.top - full.top;

    UINT wdpi = 96, mdpi = 96;
    get_window_and_monitor_dpi(tw->hwnd, &wdpi, &mdpi);

    if (wdpi == mdpi) {
        for (int row = 0; row < vh; row++) {
            const uint8_t *src = (const uint8_t *)g_dib_bits + (size_t)(oy + row) * dib_stride + (size_t)ox * 4;
            memcpy(g_crop_buf + (size_t)row * out_stride, src, out_stride);
        }
    } else {
        /* DPI-virtualized window: PrintWindow rendered at wdpi inside [0..lw, 0..lh],
         * scale the visible sub-rect smoothly to physical (vw, vh) matching DWM bounds */
        int lox = (int)((int64_t)ox * wdpi / mdpi);
        int loy = (int)((int64_t)oy * wdpi / mdpi);
        int lvw = (int)((int64_t)vw * wdpi / mdpi);
        int lvh = (int)((int64_t)vh * wdpi / mdpi);
        if (lvw < 1) lvw = 1;
        if (lvh < 1) lvh = 1;
        if (lox + lvw > fw) lvw = fw - lox;
        if (loy + lvh > fh) lvh = fh - loy;
        if (lvw < 1 || lvh < 1) return;

        for (int y = 0; y < vh; y++) {
            int sy_fp = (int)(((int64_t)y * lvh * 256) / vh);
            int sy0 = loy + (sy_fp >> 8);
            int sy1 = (sy0 + 1 < loy + lvh) ? sy0 + 1 : sy0;
            int fy = sy_fp & 255;
            int ify = 256 - fy;
            const uint8_t *r0 = (const uint8_t *)g_dib_bits + (size_t)sy0 * dib_stride;
            const uint8_t *r1 = (const uint8_t *)g_dib_bits + (size_t)sy1 * dib_stride;
            uint8_t *dst = g_crop_buf + (size_t)y * out_stride;

            for (int x = 0; x < vw; x++) {
                int sx_fp = (int)(((int64_t)x * lvw * 256) / vw);
                int sx0 = lox + (sx_fp >> 8);
                int sx1 = (sx0 + 1 < lox + lvw) ? sx0 + 1 : sx0;
                int fx = sx_fp & 255;
                int ifx = 256 - fx;

                const uint8_t *p00 = r0 + sx0 * 4;
                const uint8_t *p10 = r0 + sx1 * 4;
                const uint8_t *p01 = r1 + sx0 * 4;
                const uint8_t *p11 = r1 + sx1 * 4;

                int w00 = ifx * ify;
                int w10 = fx  * ify;
                int w01 = ifx * fy;
                int w11 = fx  * fy;

                dst[x * 4 + 0] = (uint8_t)((p00[0]*w00 + p10[0]*w10 + p01[0]*w01 + p11[0]*w11) >> 16);
                dst[x * 4 + 1] = (uint8_t)((p00[1]*w00 + p10[1]*w10 + p01[1]*w01 + p11[1]*w11) >> 16);
                dst[x * 4 + 2] = (uint8_t)((p00[2]*w00 + p10[2]*w10 + p01[2]*w01 + p11[2]*w11) >> 16);
                dst[x * 4 + 3] = 255;
            }
        }
    }

    uint64_t h = fnv1a_64_sampled(g_crop_buf, out_bytes);
    if (h == tw->last_hash) return;
    tw->last_hash = h;

    MsgWinFrame frm;
    frm.hwnd = (uint64_t)(uintptr_t)tw->hwnd;
    frm.w = (uint32_t)vw;
    frm.h = (uint32_t)vh;
    frm.stride = (uint32_t)out_stride;
    send_msg(MSG_WIN_FRAME, &frm, sizeof(frm), g_crop_buf, out_bytes);
}

static void force_foreground(HWND hwnd) {
    if (!IsWindow(hwnd)) return;
    HWND fg = GetForegroundWindow();
    if (fg == hwnd) return;
    DWORD fg_tid = fg ? GetWindowThreadProcessId(fg, NULL) : 0;
    DWORD my_tid = GetCurrentThreadId();
    if (fg_tid && fg_tid != my_tid) AttachThreadInput(my_tid, fg_tid, TRUE);
    BringWindowToTop(hwnd);
    SetForegroundWindow(hwnd);
    if (fg_tid && fg_tid != my_tid) AttachThreadInput(my_tid, fg_tid, FALSE);
}

static volatile LONG    g_in_wm_drag = 0;

static int nchittest_to_ewmh_dir(LRESULT hit) {
    switch (hit) {
        case HTTOPLEFT:     return 0;
        case HTTOP:         return 1;
        case HTTOPRIGHT:    return 2;
        case HTRIGHT:       return 3;
        case HTBOTTOMRIGHT: return 4;
        case HTBOTTOM:      return 5;
        case HTBOTTOMLEFT:  return 6;
        case HTLEFT:        return 7;
        case HTCAPTION:     return 8;
        default:            return -1;
    }
}

static void cancel_win_move_and_handoff(HWND hwnd, int restore_pos, int rx, int ry) {
    if (InterlockedExchange(&g_in_wm_drag, 1) != 0) return;

    EnterCriticalSection(&g_drag_lock);
    g_drag_watch_hwnd = NULL;
    g_mouse_btn1_down = 0;
    LeaveCriticalSection(&g_drag_lock);

    /* Cleanly exit Windows modal SC_MOVE / custom drag loop */
    INPUT up;
    ZeroMemory(&up, sizeof(up));
    up.type = INPUT_MOUSE;
    up.mi.dwFlags = MOUSEEVENTF_LEFTUP;
    SendInput(1, &up, sizeof(up));
    PostMessageW(hwnd, WM_CANCELMODE, 0, 0);

    if (restore_pos && IsWindow(hwnd)) {
        SetWindowPos(hwnd, NULL, rx, ry, 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
    }

    MsgWmMoveResize mr = {
        .hwnd = (uint64_t)(uintptr_t)hwnd,
        .direction = 8 /* _NET_WM_MOVERESIZE_MOVE */
    };
    send_msg(MSG_WM_MOVERESIZE, &mr, sizeof(mr), NULL, 0);
}

static void CALLBACK win_event_proc(HWINEVENTHOOK hook, DWORD event, HWND hwnd,
                                    LONG idObject, LONG idChild,
                                    DWORD dwEventThread, DWORD dwmsEventTime) {
    (void)hook; (void)dwEventThread; (void)dwmsEventTime;
    if (!hwnd || idObject != OBJID_WINDOW || idChild != CHILDID_SELF) return;
    if (!InterlockedCompareExchange(&g_connected, 1, 1)) return;
    if (InterlockedCompareExchange(&g_in_wm_drag, 1, 1)) return;

    HWND watch_hwnd = NULL;
    int btn1 = 0, wx = 0, wy = 0, fx = 0, fy = 0, ww = 0, wh = 0;
    EnterCriticalSection(&g_drag_lock);
    watch_hwnd = g_drag_watch_hwnd;
    btn1 = g_mouse_btn1_down;
    wx = g_drag_watch_vis_x; wy = g_drag_watch_vis_y;
    fx = g_drag_watch_full_x; fy = g_drag_watch_full_y;
    ww = g_drag_watch_w; wh = g_drag_watch_h;
    LeaveCriticalSection(&g_drag_lock);

    if (!btn1 || !watch_hwnd) return;
    HWND root = GetAncestor(hwnd, GA_ROOT);
    if (hwnd != watch_hwnd && root != watch_hwnd) return;

    if (event == EVENT_SYSTEM_MOVESIZESTART) {
        printf("[nt-agent] WinEventHook: MOVESIZESTART on hwnd=0x%p -> handoff to Linux WM\n", (void *)watch_hwnd);
        fflush(stdout);
        cancel_win_move_and_handoff(watch_hwnd, 1, fx, fy);
    } else if (event == EVENT_OBJECT_LOCATIONCHANGE) {
        RECT vis, full;
        get_visible_rect(watch_hwnd, &vis, &full);
        int cw = vis.right - vis.left;
        int ch = vis.bottom - vis.top;
        int dx = vis.left - wx;
        int dy = vis.top - wy;
        if (dx < 0) dx = -dx;
        if (dy < 0) dy = -dy;
        /* Pure position change (same size) while left button held -> custom drag loop */
        if (cw == ww && ch == wh && (dx >= 2 || dy >= 2)) {
            printf("[nt-agent] WinEventHook: LOCATIONCHANGE (%d,%d) on hwnd=0x%p -> handoff to Linux WM\n",
                   vis.left - wx, vis.top - wy, (void *)watch_hwnd);
            fflush(stdout);
            cancel_win_move_and_handoff(watch_hwnd, 1, fx, fy);
        }
    }
}

static DWORD WINAPI hook_thread_proc(LPVOID arg) {
    (void)arg;
    HWINEVENTHOOK h1 = SetWinEventHook(
        EVENT_SYSTEM_MOVESIZESTART, EVENT_SYSTEM_MOVESIZESTART,
        NULL, win_event_proc, 0, 0,
        WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    HWINEVENTHOOK h2 = SetWinEventHook(
        EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE,
        NULL, win_event_proc, 0, 0,
        WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);

    printf("[nt-agent] Universal WinEventHooks installed (movesize=%p, location=%p)\n",
           (void *)h1, (void *)h2);
    fflush(stdout);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (h1) UnhookWinEvent(h1);
    if (h2) UnhookWinEvent(h2);
    return 0;
}

static void handle_mouse(const MsgMouse *m) {
    HWND hwnd = (HWND)(uintptr_t)m->hwnd;
    if (!IsWindow(hwnd)) return;

    RECT vis, full;
    get_visible_rect(hwnd, &vis, &full);
    int sx = vis.left + m->x;
    int sy = vis.top + m->y;

    int scr_w = GetSystemMetrics(SM_CXSCREEN);
    int scr_h = GetSystemMetrics(SM_CYSCREEN);
    if (scr_w <= 1 || scr_h <= 1) return;

    if (m->event == MOUSE_EVT_UP && m->button == 1) {
        EnterCriticalSection(&g_drag_lock);
        g_mouse_btn1_down = 0;
        g_drag_watch_hwnd = NULL;
        LeaveCriticalSection(&g_drag_lock);
        if (InterlockedExchange(&g_in_wm_drag, 0)) {
            return;
        }
    }

    if (m->event == MOUSE_EVT_MOVE && InterlockedCompareExchange(&g_in_wm_drag, 1, 1)) {
        return;
    }

    if (m->event == MOUSE_EVT_DOWN) {
        /* KWin consumes ButtonRelease at the end of _NET_WM_MOVERESIZE, so clear stale flag here */
        if (m->button == 1) {
            InterlockedExchange(&g_in_wm_drag, 0);
        }

        /* Avoid stealing focus away from popup menus when clicking inside them */
        char cls[64] = {0};
        GetClassNameA(hwnd, cls, sizeof(cls));
        int is_menu = (strcmp(cls, "#32768") == 0);
        if (!is_menu) {
            force_foreground(hwnd);
        }

        /* Query child window FIRST (so Win11 XAML -/[]/x buttons & tabs return HTCLIENT/HTCLOSE
         * instead of top-level CabinetWClass blindly returning HTCAPTION); fall back to hwnd
         * only when child is hwnd itself or returns HTTRANSPARENT (-1). */
        if (!is_menu && m->button == 1) {
            POINT pt = { sx, sy };
            HWND under = WindowFromPoint(pt);
            LRESULT hit_res = HTNOWHERE;
            DWORD_PTR hit = 0;
            if (under && under != hwnd && GetAncestor(under, GA_ROOT) == hwnd) {
                if (SendMessageTimeoutW(under, WM_NCHITTEST, 0, MAKELPARAM(sx, sy),
                                        SMTO_ABORTIFHUNG, 50, &hit)) {
                    hit_res = (LRESULT)hit;
                }
            }
            if (hit_res == HTNOWHERE || hit_res == HTTRANSPARENT) {
                if (SendMessageTimeoutW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(sx, sy),
                                        SMTO_ABORTIFHUNG, 50, &hit)) {
                    hit_res = (LRESULT)hit;
                }
            }
            int dir = nchittest_to_ewmh_dir(hit_res);
            if (dir >= 0) {
                InterlockedExchange(&g_in_wm_drag, 1);
                MsgWmMoveResize mr = {
                    .hwnd = m->hwnd,
                    .direction = (uint32_t)dir
                };
                send_msg(MSG_WM_MOVERESIZE, &mr, sizeof(mr), NULL, 0);
                return;
            }

            /* Record pre-drag window position so WinEventHook can catch SC_MOVE
             * or manual SetWindowPos drags from ANY framework (XAML, Electron, etc.) */
            EnterCriticalSection(&g_drag_lock);
            g_drag_watch_hwnd = hwnd;
            g_drag_watch_vis_x = vis.left;
            g_drag_watch_vis_y = vis.top;
            g_drag_watch_full_x = full.left;
            g_drag_watch_full_y = full.top;
            g_drag_watch_w = vis.right - vis.left;
            g_drag_watch_h = vis.bottom - vis.top;
            g_mouse_btn1_down = 1;
            LeaveCriticalSection(&g_drag_lock);
        }
    }

    INPUT in;
    ZeroMemory(&in, sizeof(in));
    in.type = INPUT_MOUSE;
    in.mi.dx = (LONG)((sx * 65535LL) / (scr_w - 1));
    in.mi.dy = (LONG)((sy * 65535LL) / (scr_h - 1));
    in.mi.dwFlags = MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_MOVE;

    if (m->event == MOUSE_EVT_DOWN) {
        if (m->button == 1) in.mi.dwFlags |= MOUSEEVENTF_LEFTDOWN;
        else if (m->button == 2) in.mi.dwFlags |= MOUSEEVENTF_MIDDLEDOWN;
        else if (m->button == 3) in.mi.dwFlags |= MOUSEEVENTF_RIGHTDOWN;
    } else if (m->event == MOUSE_EVT_UP) {
        if (m->button == 1) in.mi.dwFlags |= MOUSEEVENTF_LEFTUP;
        else if (m->button == 2) in.mi.dwFlags |= MOUSEEVENTF_MIDDLEUP;
        else if (m->button == 3) in.mi.dwFlags |= MOUSEEVENTF_RIGHTUP;
    } else if (m->event == MOUSE_EVT_WHEEL) {
        in.mi.dwFlags |= MOUSEEVENTF_WHEEL;
        in.mi.mouseData = (DWORD)m->button;
    }

    SendInput(1, &in, sizeof(in));
}

static void handle_key(const MsgKey *k) {
    HWND hwnd = (HWND)(uintptr_t)k->hwnd;
    if (IsWindow(hwnd) && !(k->flags & KEY_FLAG_UP)) {
        force_foreground(hwnd);
    }
    INPUT in;
    ZeroMemory(&in, sizeof(in));
    in.type = INPUT_KEYBOARD;
    in.ki.wScan = k->scancode;
    in.ki.dwFlags = KEYEVENTF_SCANCODE;
    if (k->flags & KEY_FLAG_EXTENDED) in.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
    if (k->flags & KEY_FLAG_UP) in.ki.dwFlags |= KEYEVENTF_KEYUP;
    SendInput(1, &in, sizeof(in));
}

typedef struct {
    DISPLAYCONFIG_DEVICE_INFO_HEADER header;
    INT32 minScaleRel;
    INT32 curScaleRel;
    INT32 maxScaleRel;
} MyDpiScaleGet;

typedef struct {
    DISPLAYCONFIG_DEVICE_INFO_HEADER header;
    INT32 scaleRel;
} MyDpiScaleSet;

static void apply_display_resolution(int want_w, int want_h) {
    if (want_w < 800 || want_h < 600) return;
    if (GetSystemMetrics(SM_CXSCREEN) == want_w && GetSystemMetrics(SM_CYSCREEN) == want_h) return;
    DEVMODEW dm;
    ZeroMemory(&dm, sizeof(dm));
    dm.dmSize = sizeof(dm);
    for (DWORD i = 0; EnumDisplaySettingsW(NULL, i, &dm); i++) {
        if ((int)dm.dmPelsWidth == want_w && (int)dm.dmPelsHeight == want_h && dm.dmBitsPerPel == 32) {
            dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
            if (ChangeDisplaySettingsW(&dm, CDS_UPDATEREGISTRY) == DISP_CHANGE_SUCCESSFUL) {
                printf("[nt-agent] Synced virtual desktop resolution to %dx%d\n", want_w, want_h);
                fflush(stdout);
            }
            return;
        }
    }
}

static void apply_display_dpi(uint32_t target_dpi) {
    if (target_dpi < 72 || target_dpi > 480) return;
    static const int steps[] = { 100, 125, 150, 175, 200, 225, 250, 300, 350, 400, 450, 500 };
    const int nsteps = (int)(sizeof(steps) / sizeof(steps[0]));
    int want_pct = (int)((target_dpi * 100u + 48u) / 96u);

    /* Find closest Windows scale step */
    int target_idx = 0;
    int best_diff = 999999;
    for (int i = 0; i < nsteps; i++) {
        int d = abs(steps[i] - want_pct);
        if (d < best_diff) {
            best_diff = d;
            target_idx = i;
        }
    }

    UINT32 npaths = 0, nmodes = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &npaths, &nmodes) != ERROR_SUCCESS || npaths == 0)
        return;
    DISPLAYCONFIG_PATH_INFO *paths = (DISPLAYCONFIG_PATH_INFO *)calloc(npaths, sizeof(*paths));
    DISPLAYCONFIG_MODE_INFO *modes = (DISPLAYCONFIG_MODE_INFO *)calloc(nmodes, sizeof(*modes));
    if (!paths || !modes) { free(paths); free(modes); return; }

    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &npaths, paths, &nmodes, modes, NULL) == ERROR_SUCCESS) {
        for (UINT32 i = 0; i < npaths; i++) {
            MyDpiScaleGet get_req;
            ZeroMemory(&get_req, sizeof(get_req));
            get_req.header.type = (DISPLAYCONFIG_DEVICE_INFO_TYPE)-3; /* GET_DPI_SCALE */
            get_req.header.size = sizeof(get_req);
            get_req.header.adapterId = paths[i].sourceInfo.adapterId;
            get_req.header.id = paths[i].sourceInfo.id;

            if (DisplayConfigGetDeviceInfo(&get_req.header) == ERROR_SUCCESS) {
                int rec_idx = -get_req.minScaleRel;
                int max_idx = rec_idx + get_req.maxScaleRel;
                int clamped = target_idx;
                if (clamped < 0) clamped = 0;
                if (clamped > max_idx) clamped = max_idx;
                int desired_rel = clamped - rec_idx;
                if (desired_rel != get_req.curScaleRel) {
                    MyDpiScaleSet set_req;
                    ZeroMemory(&set_req, sizeof(set_req));
                    set_req.header.type = (DISPLAYCONFIG_DEVICE_INFO_TYPE)-4; /* SET_DPI_SCALE */
                    set_req.header.size = sizeof(set_req);
                    set_req.header.adapterId = paths[i].sourceInfo.adapterId;
                    set_req.header.id = paths[i].sourceInfo.id;
                    set_req.scaleRel = desired_rel;
                    LONG rc = DisplayConfigSetDeviceInfo(&set_req.header);
                    printf("[nt-agent] Live DPI sync: Linux %u DPI (~%d%%) -> Windows %d%% (rc=%ld)\n",
                           target_dpi, want_pct, steps[clamped], rc);
                    fflush(stdout);
                }
            }
        }
    }
    free(paths);
    free(modes);
}

static void apply_theme_mode(uint32_t dark_mode) {
    DWORD light = dark_mode ? 0u : 1u;
    int changed = 0;

    HKEY hk = NULL;
    if (RegCreateKeyExW(HKEY_CURRENT_USER,
                        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                        0, NULL, 0, KEY_READ | KEY_WRITE, NULL, &hk, NULL) == ERROR_SUCCESS) {
        DWORD cur_app = 99, cur_sys = 99, sz = sizeof(DWORD);
        RegQueryValueExW(hk, L"AppsUseLightTheme", NULL, NULL, (BYTE *)&cur_app, &sz);
        sz = sizeof(DWORD);
        RegQueryValueExW(hk, L"SystemUsesLightTheme", NULL, NULL, (BYTE *)&cur_sys, &sz);

        if (cur_app != light || cur_sys != light) {
            RegSetValueExW(hk, L"AppsUseLightTheme", 0, REG_DWORD, (const BYTE *)&light, sizeof(light));
            RegSetValueExW(hk, L"SystemUsesLightTheme", 0, REG_DWORD, (const BYTE *)&light, sizeof(light));
            changed = 1;
        }
        RegCloseKey(hk);
    }

    /* Also tint classic Win32 title bars with native Windows 11 dark (#202020) in dark mode */
    HKEY dwm = NULL;
    if (RegCreateKeyExW(HKEY_CURRENT_USER,
                        L"Software\\Microsoft\\Windows\\DWM",
                        0, NULL, 0, KEY_READ | KEY_WRITE, NULL, &dwm, NULL) == ERROR_SUCCESS) {
        DWORD want_prev = dark_mode ? 1u : 0u;
        DWORD want_active = 0xFF202020u;   /* Windows 11 native dark #202020 */
        DWORD want_inactive = 0xFF2B2B2Bu; /* Windows 11 dark inactive #2b2b2b */
        DWORD want_coloriz = 0xC4202020u;
        DWORD cur_prev = 99, cur_active = 0, sz = sizeof(DWORD);
        RegQueryValueExW(dwm, L"ColorPrevalence", NULL, NULL, (BYTE *)&cur_prev, &sz);
        sz = sizeof(DWORD);
        RegQueryValueExW(dwm, L"AccentColor", NULL, NULL, (BYTE *)&cur_active, &sz);
        if (cur_prev != want_prev || (dark_mode && cur_active != want_active)) {
            RegSetValueExW(dwm, L"ColorPrevalence", 0, REG_DWORD, (const BYTE *)&want_prev, sizeof(want_prev));
            if (dark_mode) {
                RegSetValueExW(dwm, L"AccentColor", 0, REG_DWORD, (const BYTE *)&want_active, sizeof(want_active));
                RegSetValueExW(dwm, L"AccentColorInactive", 0, REG_DWORD, (const BYTE *)&want_inactive, sizeof(want_inactive));
                RegSetValueExW(dwm, L"ColorizationColor", 0, REG_DWORD, (const BYTE *)&want_coloriz, sizeof(want_coloriz));
                RegSetValueExW(dwm, L"ColorizationAfterglow", 0, REG_DWORD, (const BYTE *)&want_coloriz, sizeof(want_coloriz));
            }
            changed = 1;
        }
        RegCloseKey(dwm);
    }

    if (changed) {
        DWORD_PTR res = 0;
        SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM)L"ImmersiveColorSet",
                            SMTO_ABORTIFHUNG, 500, &res);
        SendMessageTimeoutW(HWND_BROADCAST, WM_DWMCOLORIZATIONCOLORCHANGED,
                            dark_mode ? 0xC4202020u : 0xC40078D7u, 1,
                            SMTO_ABORTIFHUNG, 500, &res);
        printf("[nt-agent] Live theme sync -> %s mode (Win11 #202020 titlebar)\n",
               dark_mode ? "Dark" : "Light");
        fflush(stdout);
    }
}

static void clear_windows_taskbar_workarea(void) {
    HWND tray = FindWindowW(L"Shell_TrayWnd", NULL);
    if (tray) ShowWindow(tray, SW_HIDE);
    RECT wa = { 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
    if (wa.right > 0 && wa.bottom > 0) {
        SystemParametersInfoW(SPI_SETWORKAREA, 0, &wa, SPIF_SENDCHANGE);
    }
}

static void handle_display_config(const MsgDisplayConfig *cfg) {
    apply_display_resolution((int)cfg->width, (int)cfg->height);
    apply_display_dpi(cfg->dpi);
    apply_theme_mode(cfg->dark_mode);
    clear_windows_taskbar_workarea();
}

static void handle_resize(const MsgWinResize *r) {
    HWND hwnd = (HWND)(uintptr_t)r->hwnd;
    if (!IsWindow(hwnd)) return;
    /* Windows ignores SetWindowPos resize while WS_MAXIMIZE is set */
    if (IsZoomed(hwnd)) {
        ShowWindow(hwnd, SW_RESTORE);
    }
    RECT vis, full;
    get_visible_rect(hwnd, &vis, &full);
    /* Preserve invisible DWM frame delta */
    int pad_w = (full.right - full.left) - (vis.right - vis.left);
    int pad_h = (full.bottom - full.top) - (vis.bottom - vis.top);
    if (pad_w < 0) pad_w = 0;
    if (pad_h < 0) pad_h = 0;
    int border_l = vis.left - full.left;
    int border_t = vis.top - full.top;
    int new_w = r->w + pad_w;
    int new_h = r->h + pad_h;
    int new_x = full.left;
    int new_y = full.top;
    int scr_w = GetSystemMetrics(SM_CXSCREEN);
    int scr_h = GetSystemMetrics(SM_CYSCREEN);
    UINT flags = SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS;
    if (new_x + new_w > scr_w) { new_x = -border_l; }
    if (new_y + new_h > scr_h) { new_y = -border_t; }
    if (new_x == full.left && new_y == full.top) flags |= SWP_NOMOVE;
    SetWindowPos(hwnd, NULL, new_x, new_y, new_w, new_h, flags);
}

static DWORD WINAPI recv_thread_proc(LPVOID arg) {
    SOCKET s = (SOCKET)(uintptr_t)arg;
    uint8_t payload[512];
    while (InterlockedCompareExchange(&g_connected, 1, 1)) {
        MsgHeader mh;
        if (recv_all(s, &mh, sizeof(mh)) < 0) break;
        if (mh.length > sizeof(payload)) {
            /* Drain unknown oversized message */
            size_t rem = mh.length;
            while (rem > 0) {
                size_t c = rem > sizeof(payload) ? sizeof(payload) : rem;
                if (recv_all(s, payload, c) < 0) goto done;
                rem -= c;
            }
            continue;
        }
        if (mh.length > 0 && recv_all(s, payload, mh.length) < 0) break;

        switch (mh.type) {
            case MSG_MOUSE:
                if (mh.length >= sizeof(MsgMouse))
                    handle_mouse((const MsgMouse *)payload);
                break;
            case MSG_KEY:
                if (mh.length >= sizeof(MsgKey))
                    handle_key((const MsgKey *)payload);
                break;
            case MSG_WIN_RESIZE:
                if (mh.length >= sizeof(MsgWinResize))
                    handle_resize((const MsgWinResize *)payload);
                break;
            case MSG_WIN_CLOSE:
                if (mh.length >= sizeof(MsgWinClose)) {
                    HWND hw = (HWND)(uintptr_t)((const MsgWinClose *)payload)->hwnd;
                    if (IsWindow(hw)) PostMessageW(hw, WM_CLOSE, 0, 0);
                }
                break;
            case MSG_WIN_FOCUS:
                if (mh.length >= sizeof(MsgWinFocus)) {
                    HWND hw = (HWND)(uintptr_t)((const MsgWinFocus *)payload)->hwnd;
                    force_foreground(hw);
                }
                break;
            case MSG_DISPLAY_CONFIG:
                if (mh.length >= sizeof(MsgDisplayConfig)) {
                    handle_display_config((const MsgDisplayConfig *)payload);
                }
                break;
            default:
                break;
        }
    }
done:
    InterlockedExchange(&g_connected, 0);
    return 0;
}

static SOCKET connect_vsock(int port) {
    DWORD len = 0;
    WSAEnumProtocolsW(NULL, NULL, &len);
    if (len == 0) return INVALID_SOCKET;
    WSAPROTOCOL_INFOW *protos = (WSAPROTOCOL_INFOW *)malloc(len);
    if (!protos) return INVALID_SOCKET;
    int count = WSAEnumProtocolsW(NULL, protos, &len);
    SOCKET s = INVALID_SOCKET;
    for (int i = 0; i < count; i++) {
        if (wcsstr(protos[i].szProtocol, L"Vsock") != NULL &&
            protos[i].iSocketType == SOCK_STREAM) {
            s = WSASocketW(protos[i].iAddressFamily, SOCK_STREAM, protos[i].iProtocol,
                           &protos[i], 0, 0);
            if (s != INVALID_SOCKET) {
                SOCKADDR_VM addr;
                ZeroMemory(&addr, sizeof(addr));
                addr.svm_family = (ADDRESS_FAMILY)protos[i].iAddressFamily;
                addr.svm_cid = VMADDR_CID_HOST;
                addr.svm_port = (UINT)port;
                if (connect(s, (struct sockaddr *)&addr, sizeof(addr)) == 0) {
                    printf("[nt-agent] Connected via vhost-vsock (AF=%d, host CID=2, port=%d)\n",
                           protos[i].iAddressFamily, port);
                    fflush(stdout);
                    break;
                }
                closesocket(s);
                s = INVALID_SOCKET;
            }
        }
    }
    free(protos);
    return s;
}

static SOCKET connect_tcp(const char *host, int port) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return INVALID_SOCKET;
    int one = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof(one));
    struct sockaddr_in addr;
    ZeroMemory(&addr, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((u_short)port);
    if (inet_pton(AF_INET, host, &addr.sin_addr) != 1) {
        closesocket(s);
        return INVALID_SOCKET;
    }
    if (connect(s, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        closesocket(s);
        return INVALID_SOCKET;
    }
    printf("[nt-agent] Connected via TCP (%s:%d)\n", host, port);
    fflush(stdout);
    return s;
}

static void reset_tracked_state(void) {
    g_win_count = 0;
}

int main(int argc, char **argv) {
    /* Enable Per-Monitor V2 DPI awareness so window coords match real pixels */
    typedef BOOL (WINAPI *PFN_SetDpi)(DPI_AWARENESS_CONTEXT);
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    if (u32) {
        PFN_SetDpi fn = (PFN_SetDpi)(void *)GetProcAddress(u32, "SetProcessDpiAwarenessContext");
        if (fn) fn((DPI_AWARENESS_CONTEXT)-4);
        g_pfn_GetDpiForWindow = (PFN_GetDpiForWindow)(void *)GetProcAddress(u32, "GetDpiForWindow");
    }
    HMODULE shcore = LoadLibraryW(L"shcore.dll");
    if (shcore) {
        g_pfn_GetDpiForMonitor = (PFN_GetDpiForMonitor)(void *)GetProcAddress(shcore, "GetDpiForMonitor");
    }

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--tcp") == 0 && i + 1 < argc) {
            strncpy(g_tcp_host, argv[++i], sizeof(g_tcp_host) - 1);
        } else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            g_port = atoi(argv[++i]);
        }
    }

    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        fprintf(stderr, "WSAStartup failed\n");
        return 1;
    }
    InitializeCriticalSection(&g_send_lock);
    InitializeCriticalSection(&g_drag_lock);

    HANDLE ht = CreateThread(NULL, 0, hook_thread_proc, NULL, 0, NULL);
    if (ht) CloseHandle(ht);

    printf("[nt-agent] Starting (mode=%s, port=%d)\n",
           g_tcp_host[0] ? g_tcp_host : "vhost-vsock", g_port);
    fflush(stdout);

    for (;;) {
        SOCKET s = g_tcp_host[0] ? connect_tcp(g_tcp_host, g_port) : connect_vsock(g_port);
        if (s == INVALID_SOCKET) {
            Sleep(1000);
            continue;
        }

        EnterCriticalSection(&g_send_lock);
        g_sock = s;
        InterlockedExchange(&g_connected, 1);
        LeaveCriticalSection(&g_send_lock);

        reset_tracked_state();
        HANDLE rt = CreateThread(NULL, 0, recv_thread_proc, (LPVOID)(uintptr_t)s, 0, NULL);

        while (InterlockedCompareExchange(&g_connected, 1, 1)) {
            for (int i = 0; i < g_win_count; i++) g_wins[i].seen = 0;
            EnumWindows(enum_windows_cb, 0);

            /* Remove closed windows */
            int out = 0;
            for (int i = 0; i < g_win_count; i++) {
                if (!g_wins[i].seen) {
                    MsgWinDestroy d;
                    d.hwnd = (uint64_t)(uintptr_t)g_wins[i].hwnd;
                    send_msg(MSG_WIN_DESTROY, &d, sizeof(d), NULL, 0);
                } else {
                    if (out != i) g_wins[out] = g_wins[i];
                    out++;
                }
            }
            g_win_count = out;

            /* Capture and stream changed frames */
            for (int i = 0; i < g_win_count && InterlockedCompareExchange(&g_connected, 1, 1); i++) {
                capture_and_send_window(&g_wins[i]);
            }

            Sleep(33); /* ~30 FPS cap */
        }

        EnterCriticalSection(&g_send_lock);
        if (g_sock != INVALID_SOCKET) {
            shutdown(g_sock, SD_BOTH);
            closesocket(g_sock);
            g_sock = INVALID_SOCKET;
        }
        LeaveCriticalSection(&g_send_lock);

        if (rt) {
            WaitForSingleObject(rt, 2000);
            CloseHandle(rt);
        }
        printf("[nt-agent] Disconnected, retrying...\n");
        fflush(stdout);
        Sleep(1000);
    }

    return 0;
}
