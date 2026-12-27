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
#include "video_protocol.h"

#ifndef PW_RENDERFULLCONTENT
#define PW_RENDERFULLCONTENT 0x00000002
#endif
#ifndef DWMWA_EXTENDED_FRAME_BOUNDS
#define DWMWA_EXTENDED_FRAME_BOUNDS 9
#endif

#define VMADDR_CID_HOST 2u

typedef struct {
    ADDRESS_FAMILY svm_family;
    USHORT         svm_reserved1;
    UINT           svm_port;
    UINT           svm_cid;
} SOCKADDR_VM;

typedef struct {
    uint32_t hwnd;
    uint64_t last_hash;
    int      last_x;
    int      last_y;
    int      last_w;
    int      last_h;
} TargetSlot;

static CRITICAL_SECTION g_lock;
static TargetSlot       g_targets[NT_VIDEO_MAX_TARGETS];
static int              g_target_count = 0;

static volatile SOCKET  g_sock = INVALID_SOCKET;
static volatile LONG    g_connected = 0;

static HDC      g_mem_dc = NULL;
static HBITMAP  g_dib = NULL;
static void    *g_dib_bits = NULL;
static int      g_dib_w = 0, g_dib_h = 0;
static uint8_t *g_crop_buf = NULL;
static size_t   g_crop_cap = 0;

typedef UINT (WINAPI *PFN_GetDpiForWindow)(HWND);
typedef HRESULT (WINAPI *PFN_GetDpiForMonitor)(HMONITOR, int, UINT *, UINT *);
static PFN_GetDpiForWindow  g_pfn_GetDpiForWindow = NULL;
static PFN_GetDpiForMonitor g_pfn_GetDpiForMonitor = NULL;

static int send_all(SOCKET s, const void *buf, size_t len) {
    const char *p = (const char *)buf;
    int retries = 0;
    while (len > 0) {
        int chunk = (len > 8192) ? 8192 : (int)len;
        int n = send(s, p, chunk, 0);
        if (n <= 0) {
            int err = WSAGetLastError();
            if ((err == WSAEINTR || err == WSAEWOULDBLOCK || err == WSAENOBUFS ||
                 (unsigned int)err == 0xC0000023u) && retries < 2000) {
                retries++;
                Sleep(1);
                continue;
            }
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
            return -1;
        }
        p += n;
        len -= (size_t)n;
    }
    return 0;
}

static uint64_t fnv1a_64_fast(const uint8_t *data, size_t len) {
    uint64_t h = 14695981039346656037ULL;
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
    bi.bmiHeader.biHeight = -h;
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
    if (out_vis->left < out_full->left) out_vis->left = out_full->left;
    if (out_vis->top < out_full->top) out_vis->top = out_full->top;
    if (out_vis->right > out_full->right) out_vis->right = out_full->right;
    if (out_vis->bottom > out_full->bottom) out_vis->bottom = out_full->bottom;
}

static void get_window_and_monitor_dpi(HWND hwnd, UINT *out_win_dpi, UINT *out_mon_dpi) {
    UINT mdpi = 96, wdpi = 96;
    if (g_pfn_GetDpiForMonitor) {
        HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        UINT dx = 96, dy = 96;
        if (mon && SUCCEEDED(g_pfn_GetDpiForMonitor(mon, 0, &dx, &dy)) && dx > 0) mdpi = dx;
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

static DWORD WINAPI recv_thread_proc(LPVOID arg) {
    SOCKET s = (SOCKET)(uintptr_t)arg;
    for (;;) {
        VidHeader hdr;
        if (recv_all(s, &hdr, sizeof(hdr)) < 0) break;
        if (hdr.length > 65536) break;
        uint8_t buf[65536];
        if (hdr.length > 0 && recv_all(s, buf, hdr.length) < 0) break;

        if (hdr.type == VID_CMD_SET_TARGETS && hdr.length >= sizeof(uint32_t)) {
            const VidCmdTargets *cmd = (const VidCmdTargets *)buf;
            uint32_t cnt = cmd->count;
            if (cnt > NT_VIDEO_MAX_TARGETS) cnt = NT_VIDEO_MAX_TARGETS;
            if (hdr.length < sizeof(uint32_t) + cnt * sizeof(uint32_t)) continue;

            EnterCriticalSection(&g_lock);
            TargetSlot next[NT_VIDEO_MAX_TARGETS];
            ZeroMemory(next, sizeof(next));
            for (uint32_t i = 0; i < cnt; i++) {
                uint32_t wid = cmd->hwnds[i];
                next[i].hwnd = wid;
                /* Preserve previous hash if already tracked */
                for (int j = 0; j < g_target_count; j++) {
                    if (g_targets[j].hwnd == wid) {
                        next[i] = g_targets[j];
                        break;
                    }
                }
            }
            memcpy(g_targets, next, sizeof(next));
            g_target_count = (int)cnt;
            LeaveCriticalSection(&g_lock);
        }
    }
    InterlockedExchange(&g_connected, 0);
    return 0;
}

static int capture_and_send_slot(SOCKET s, TargetSlot *slot) {
    HWND hwnd = (HWND)(uintptr_t)slot->hwnd;
    if (!IsWindow(hwnd) || !IsWindowVisible(hwnd) || IsIconic(hwnd)) return 0;

    RECT vis, full;
    get_visible_rect(hwnd, &vis, &full);
    int fw = full.right - full.left;
    int fh = full.bottom - full.top;
    int vw = vis.right - vis.left;
    int vh = vis.bottom - vis.top;
    if (fw <= 0 || fh <= 0 || vw <= 0 || vh <= 0 || fw > 4096 || fh > 4096) return 0;

    if (ensure_dib(fw, fh) < 0) return 0;

    int dib_stride = g_dib_w * 4;
    for (int row = 0; row < fh; row++) {
        memset((uint8_t *)g_dib_bits + (size_t)row * dib_stride, 0, (size_t)fw * 4);
    }

    BOOL ok = PrintWindow(hwnd, g_mem_dc, PW_RENDERFULLCONTENT);
    if (!ok) {
        ok = PrintWindow(hwnd, g_mem_dc, 0);
        if (!ok) return 0;
    }

    size_t out_stride = (size_t)vw * 4;
    size_t out_bytes = out_stride * (size_t)vh;
    if (out_bytes > g_crop_cap) {
        uint8_t *nb = (uint8_t *)realloc(g_crop_buf, out_bytes);
        if (!nb) return 0;
        g_crop_buf = nb;
        g_crop_cap = out_bytes;
    }

    int ox = vis.left - full.left;
    int oy = vis.top - full.top;

    UINT wdpi = 96, mdpi = 96;
    get_window_and_monitor_dpi(hwnd, &wdpi, &mdpi);

    if (wdpi == mdpi) {
        for (int row = 0; row < vh; row++) {
            const uint8_t *src = (const uint8_t *)g_dib_bits + (size_t)(oy + row) * dib_stride + (size_t)ox * 4;
            memcpy(g_crop_buf + (size_t)row * out_stride, src, out_stride);
        }
    } else {
        int lox = (int)((int64_t)ox * wdpi / mdpi);
        int loy = (int)((int64_t)oy * wdpi / mdpi);
        int lvw = (int)((int64_t)vw * wdpi / mdpi);
        int lvh = (int)((int64_t)vh * wdpi / mdpi);
        if (lvw < 1) lvw = 1;
        if (lvh < 1) lvh = 1;
        if (lox + lvw > fw) lvw = fw - lox;
        if (loy + lvh > fh) lvh = fh - loy;
        if (lvw < 1 || lvh < 1) return 0;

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

                int w00 = ifx * ify, w10 = fx * ify, w01 = ifx * fy, w11 = fx * fy;
                dst[x * 4 + 0] = (uint8_t)((p00[0]*w00 + p10[0]*w10 + p01[0]*w01 + p11[0]*w11) >> 16);
                dst[x * 4 + 1] = (uint8_t)((p00[1]*w00 + p10[1]*w10 + p01[1]*w01 + p11[1]*w11) >> 16);
                dst[x * 4 + 2] = (uint8_t)((p00[2]*w00 + p10[2]*w10 + p01[2]*w01 + p11[2]*w11) >> 16);
                dst[x * 4 + 3] = 255;
            }
        }
    }

    uint64_t h = fnv1a_64_fast(g_crop_buf, out_bytes);
    if (h == slot->last_hash && vis.left == slot->last_x && vis.top == slot->last_y &&
        vw == slot->last_w && vh == slot->last_h) {
        return 0; /* Unchanged pixels & position -> 0 bytes sent! */
    }

    VidHeader mh = {
        .type = VID_MSG_FRAME,
        .length = (uint32_t)(sizeof(VidMsgFrame) + out_bytes)
    };
    VidMsgFrame fm = {
        .hwnd = slot->hwnd,
        .x = (int32_t)vis.left,
        .y = (int32_t)vis.top,
        .w = (uint32_t)vw,
        .h = (uint32_t)vh,
        .stride = (uint32_t)out_stride
    };

    if (send_all(s, &mh, sizeof(mh)) < 0 ||
        send_all(s, &fm, sizeof(fm)) < 0 ||
        send_all(s, g_crop_buf, out_bytes) < 0) {
        return -1;
    }
    slot->last_hash = h;
    slot->last_x = vis.left;
    slot->last_y = vis.top;
    slot->last_w = vw;
    slot->last_h = vh;
    return 1;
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

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPSTR lpCmd, int nShow) {
    (void)hInst; (void)hPrev; (void)lpCmd; (void)nShow;

    /* Single instance per RDP session */
    HANDLE hMutex = CreateMutexW(NULL, FALSE, L"Local\\NTVideoAgentMutex");
    if (hMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(hMutex);
        return 0;
    }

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

    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return 1;
    InitializeCriticalSection(&g_lock);

    for (;;) {
        SOCKET s = connect_vsock(NT_VIDEO_VSOCK_PORT);
        if (s == INVALID_SOCKET) {
            Sleep(500);
            continue;
        }

        g_sock = s;
        InterlockedExchange(&g_connected, 1);
        EnterCriticalSection(&g_lock);
        g_target_count = 0;
        LeaveCriticalSection(&g_lock);

        HANDLE rt = CreateThread(NULL, 0, recv_thread_proc, (LPVOID)(uintptr_t)s, 0, NULL);

        while (InterlockedCompareExchange(&g_connected, 1, 1)) {
            TargetSlot snap[NT_VIDEO_MAX_TARGETS];
            int n = 0;
            EnterCriticalSection(&g_lock);
            n = g_target_count;
            if (n > 0) memcpy(snap, g_targets, (size_t)n * sizeof(TargetSlot));
            LeaveCriticalSection(&g_lock);

            if (n == 0) {
                Sleep(50);
                continue;
            }

            int failed = 0;
            for (int i = 0; i < n; i++) {
                int rc = capture_and_send_slot(s, &snap[i]);
                if (rc < 0) { failed = 1; break; }
                if (rc > 0) {
                    EnterCriticalSection(&g_lock);
                    for (int j = 0; j < g_target_count; j++) {
                        if (g_targets[j].hwnd == snap[i].hwnd) {
                            g_targets[j].last_hash = snap[i].last_hash;
                            g_targets[j].last_x = snap[i].last_x;
                            g_targets[j].last_y = snap[i].last_y;
                            g_targets[j].last_w = snap[i].last_w;
                            g_targets[j].last_h = snap[i].last_h;
                            break;
                        }
                    }
                    LeaveCriticalSection(&g_lock);
                }
            }
            if (failed) {
                InterlockedExchange(&g_connected, 0);
                break;
            }
            Sleep(16); /* up to 60 FPS */
        }

        shutdown(s, SD_BOTH);
        closesocket(s);
        g_sock = INVALID_SOCKET;
        if (rt) {
            WaitForSingleObject(rt, 2000);
            CloseHandle(rt);
        }
        Sleep(500);
    }
    return 0;
}
