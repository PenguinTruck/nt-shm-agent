#include "shm_agent_internal.h"

/* ==================== Live Cursor Sync (Wine winex11.drv-compatible) ==================== */
static HCURSOR g_std_hcur[NT_CUR_STD_COUNT];

void init_std_cursors(void) {
    g_std_hcur[NT_CUR_ARROW]    = LoadCursorA(NULL, IDC_ARROW);
    g_std_hcur[NT_CUR_IBEAM]    = LoadCursorA(NULL, IDC_IBEAM);
    g_std_hcur[NT_CUR_WAIT]     = LoadCursorA(NULL, IDC_WAIT);
    g_std_hcur[NT_CUR_CROSS]    = LoadCursorA(NULL, IDC_CROSS);
    g_std_hcur[NT_CUR_UPARROW]  = LoadCursorA(NULL, IDC_UPARROW);
    g_std_hcur[NT_CUR_SIZENWSE] = LoadCursorA(NULL, IDC_SIZENWSE);
    g_std_hcur[NT_CUR_SIZENESW] = LoadCursorA(NULL, IDC_SIZENESW);
    g_std_hcur[NT_CUR_SIZEWE]   = LoadCursorA(NULL, IDC_SIZEWE);
    g_std_hcur[NT_CUR_SIZENS]   = LoadCursorA(NULL, IDC_SIZENS);
    g_std_hcur[NT_CUR_SIZEALL]  = LoadCursorA(NULL, IDC_SIZEALL);
    g_std_hcur[NT_CUR_NO]       = LoadCursorA(NULL, IDC_NO);
    g_std_hcur[NT_CUR_HAND]     = LoadCursorA(NULL, IDC_HAND);
    g_std_hcur[NT_CUR_APPSTART] = LoadCursorA(NULL, IDC_APPSTARTING);
    g_std_hcur[NT_CUR_HELP]     = LoadCursorA(NULL, IDC_HELP);
}

static uint32_t match_std_cursor(HCURSOR hc) {
    if (!hc) return NT_CUR_HIDDEN;
    for (uint32_t i = 1; i < NT_CUR_STD_COUNT; i++) {
        if (g_std_hcur[i] && g_std_hcur[i] == hc) return i;
    }
    return NT_CUR_CUSTOM;
}

static int extract_custom_cursor_argb(HCURSOR hc, uint32_t *out_px,
                                      uint32_t *out_w, uint32_t *out_h,
                                      uint32_t *out_hx, uint32_t *out_hy) {
    ICONINFO ii;
    ZeroMemory(&ii, sizeof(ii));
    if (!GetIconInfo(hc, &ii)) return -1;

    int ok = -1;
    HDC scr = GetDC(NULL);
    if (!scr) goto cleanup;

    BITMAP bm;
    ZeroMemory(&bm, sizeof(bm));
    int w = 0, h = 0, is_mono = 0;
    if (ii.hbmColor) {
        if (!GetObject(ii.hbmColor, sizeof(bm), &bm)) goto cleanup;
        w = bm.bmWidth;
        h = bm.bmHeight;
    } else if (ii.hbmMask) {
        if (!GetObject(ii.hbmMask, sizeof(bm), &bm)) goto cleanup;
        w = bm.bmWidth;
        h = bm.bmHeight / 2;
        is_mono = 1;
    }
    if (w <= 0 || h <= 0 || w > 256 || h > 256) goto cleanup;

    uint32_t tmp_px[256 * 256];
    uint8_t  mask_buf[256 * 256]; /* plenty for 1-bit mask up to 256x512 */
    int mask_h = is_mono ? (h * 2) : h;
    int mask_stride = ((w + 31) / 32) * 4;

    struct {
        BITMAPINFOHEADER bmiHeader;
        RGBQUAD          bmiColors[2];
    } bmi_mask;
    ZeroMemory(&bmi_mask, sizeof(bmi_mask));
    bmi_mask.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi_mask.bmiHeader.biWidth = w;
    bmi_mask.bmiHeader.biHeight = -mask_h;
    bmi_mask.bmiHeader.biPlanes = 1;
    bmi_mask.bmiHeader.biBitCount = 1;
    bmi_mask.bmiHeader.biCompression = BI_RGB;

    int have_mask = 0;
    if (ii.hbmMask && (size_t)mask_stride * (size_t)mask_h <= sizeof(mask_buf)) {
        if (GetDIBits(scr, ii.hbmMask, 0, (UINT)mask_h, mask_buf, (BITMAPINFO *)&bmi_mask, DIB_RGB_COLORS) > 0) {
            have_mask = 1;
        }
    }

    if (!is_mono) {
        BITMAPINFO bi;
        ZeroMemory(&bi, sizeof(bi));
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = w;
        bi.bmiHeader.biHeight = -h;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        if (GetDIBits(scr, ii.hbmColor, 0, (UINT)h, tmp_px, &bi, DIB_RGB_COLORS) <= 0) goto cleanup;

        int has_alpha = 0;
        for (int i = 0; i < w * h; i++) {
            if (tmp_px[i] & 0xFF000000u) { has_alpha = 1; break; }
        }
        if (has_alpha) {
            /* Premultiply ARGB32 for Xcursor */
            for (int i = 0; i < w * h; i++) {
                uint32_t p = tmp_px[i];
                uint32_t a = p >> 24;
                if (a == 0) { tmp_px[i] = 0; }
                else if (a < 255) {
                    uint32_t r = (((p >> 16) & 0xFF) * a + 127) / 255;
                    uint32_t g = (((p >>  8) & 0xFF) * a + 127) / 255;
                    uint32_t b = (( p        & 0xFF) * a + 127) / 255;
                    tmp_px[i] = (a << 24) | (r << 16) | (g << 8) | b;
                }
            }
        } else if (have_mask) {
            for (int y = 0; y < h; y++) {
                const uint8_t *mrow = mask_buf + y * mask_stride;
                for (int x = 0; x < w; x++) {
                    int mbit = (mrow[x >> 3] >> (7 - (x & 7))) & 1;
                    uint32_t rgb = tmp_px[y * w + x] & 0x00FFFFFFu;
                    if (mbit == 0) tmp_px[y * w + x] = 0xFF000000u | rgb;
                    else tmp_px[y * w + x] = (rgb == 0) ? 0u : (0xFF000000u | rgb);
                }
            }
        } else {
            for (int i = 0; i < w * h; i++) tmp_px[i] |= 0xFF000000u;
        }
    } else {
        if (!have_mask) goto cleanup;
        int has_invert = 0, has_solid = 0;
        for (int y = 0; y < h; y++) {
            const uint8_t *arow = mask_buf + y * mask_stride;
            const uint8_t *xrow = mask_buf + (y + h) * mask_stride;
            for (int x = 0; x < w; x++) {
                int a = (arow[x >> 3] >> (7 - (x & 7))) & 1;
                int b = (xrow[x >> 3] >> (7 - (x & 7))) & 1;
                if (a == 0 && b == 0) { tmp_px[y * w + x] = 0xFF000000u; has_solid = 1; }
                else if (a == 0 && b == 1) { tmp_px[y * w + x] = 0xFFFFFFFFu; has_solid = 1; }
                else if (a == 1 && b == 0) { tmp_px[y * w + x] = 0x00000000u; }
                else { tmp_px[y * w + x] = 0xFF000001u; has_invert = 1; } /* XOR sentinel */
            }
        }
        /* Give XOR-only cursors (like Paint's crosshair) a crisp white 1px halo so they show on both light & dark */
        if (has_invert) {
            if (!has_solid) {
                for (int y = 0; y < h; y++) {
                    for (int x = 0; x < w; x++) {
                        if (tmp_px[y * w + x] != 0) continue;
                        int adj = 0;
                        if (x > 0 && tmp_px[y * w + x - 1] == 0xFF000001u) adj = 1;
                        if (x + 1 < w && tmp_px[y * w + x + 1] == 0xFF000001u) adj = 1;
                        if (y > 0 && tmp_px[(y - 1) * w + x] == 0xFF000001u) adj = 1;
                        if (y + 1 < h && tmp_px[(y + 1) * w + x] == 0xFF000001u) adj = 1;
                        if (adj) tmp_px[y * w + x] = 0xFFFFFFFFu;
                    }
                }
            }
            for (int i = 0; i < w * h; i++) {
                if (tmp_px[i] == 0xFF000001u) tmp_px[i] = 0xFF000000u;
            }
        }
    }

    /* Downsample via nearest if larger than NT_CUR_MAX_DIM (64x64) */
    uint32_t dw = (uint32_t)w, dh = (uint32_t)h;
    uint32_t hx = ii.xHotspot, hy = ii.yHotspot;
    if (dw > NT_CUR_MAX_DIM || dh > NT_CUR_MAX_DIM) {
        uint32_t scale_n = (dw > dh) ? dw : dh;
        dw = (dw * NT_CUR_MAX_DIM) / scale_n; if (dw < 1) dw = 1;
        dh = (dh * NT_CUR_MAX_DIM) / scale_n; if (dh < 1) dh = 1;
        hx = (hx * dw) / (uint32_t)w;
        hy = (hy * dh) / (uint32_t)h;
        for (uint32_t y = 0; y < dh; y++) {
            int sy = (int)((y * (uint32_t)h) / dh);
            for (uint32_t x = 0; x < dw; x++) {
                int sx = (int)((x * (uint32_t)w) / dw);
                out_px[y * dw + x] = tmp_px[sy * w + sx];
            }
        }
    } else {
        memcpy(out_px, tmp_px, (size_t)dw * (size_t)dh * sizeof(uint32_t));
    }
    if (hx >= dw) hx = dw - 1;
    if (hy >= dh) hy = dh - 1;
    *out_w = dw; *out_h = dh; *out_hx = hx; *out_hy = hy;
    ok = 0;

cleanup:
    if (scr) ReleaseDC(NULL, scr);
    if (ii.hbmColor) DeleteObject(ii.hbmColor);
    if (ii.hbmMask)  DeleteObject(ii.hbmMask);
    return ok;
}

void poll_cursor_sync(void) {
    static DWORD    s_last_ms = 0;
    static int      s_last_vis = -1;
    static HCURSOR  s_last_hc = (HCURSOR)(uintptr_t)0x1;
    static uint32_t s_last_lock = 0xFFFFFFFFu;
    if (!g_hdr) return;

    DWORD now = GetTickCount();
    if (now - s_last_ms < 10) return;
    s_last_ms = now;

    CURSORINFO ci;
    ZeroMemory(&ci, sizeof(ci));
    ci.cbSize = sizeof(ci);
    if (!GetCursorInfo(&ci)) return;

    int vis = (ci.flags & CURSOR_SHOWING) ? 1 : 0;

    /* Detect 3D game pointer capture (ClipCursor confinement OR hidden cursor on foreground window) */
    uint32_t lock_hwnd = 0;
    HWND fg = GetForegroundWindow();
    if (fg) {
        HWND root = GetAncestor(fg, GA_ROOT);
        if (!root) root = fg;
        RECT clip;
        int clipped = 0;
        if (GetClipCursor(&clip)) {
            int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
            int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
            if (vw > 0 && vh > 0 &&
                ((clip.right - clip.left) < vw - 16 || (clip.bottom - clip.top) < vh - 16)) {
                clipped = 1;
            }
        }
        if (clipped || !vis) {
            lock_hwnd = (uint32_t)(uintptr_t)root;
        }
    }

    if (vis == s_last_vis && ci.hCursor == s_last_hc && lock_hwnd == s_last_lock) return;
    s_last_vis  = vis;
    s_last_hc   = ci.hCursor;
    s_last_lock = lock_hwnd;

    uint32_t kind = vis ? match_std_cursor(ci.hCursor) : NT_CUR_HIDDEN;
    uint32_t cw = 0, ch = 0, hx = 0, hy = 0;
    uint32_t px_buf[NT_CUR_MAX_DIM * NT_CUR_MAX_DIM];

    if (kind == NT_CUR_CUSTOM) {
        if (extract_custom_cursor_argb(ci.hCursor, px_buf, &cw, &ch, &hx, &hy) < 0) {
            kind = NT_CUR_ARROW;
        }
    }

    NtShmCursor *cur = &g_hdr->cursor;
    uint32_t seq = __atomic_load_n(&cur->seq, __ATOMIC_RELAXED);
    if (seq & 1u) seq++;
    __atomic_store_n(&cur->seq, seq + 1u, __ATOMIC_RELEASE);

    cur->kind      = kind;
    cur->handle_id = (uint32_t)(uintptr_t)ci.hCursor;
    cur->width     = cw;
    cur->height    = ch;
    cur->hot_x     = hx;
    cur->hot_y     = hy;
    cur->lock_hwnd = lock_hwnd;
    if (kind == NT_CUR_CUSTOM && cw > 0 && ch > 0) {
        memcpy(cur->pixels, px_buf, (size_t)cw * (size_t)ch * sizeof(uint32_t));
    }

    __atomic_store_n(&cur->seq, seq + 2u, __ATOMIC_RELEASE);
}
