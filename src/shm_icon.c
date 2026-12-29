#include "shm_agent_internal.h"

/* ==================== Native Windows 11 Taskbar Icon 500ms Sync ==================== */
typedef UINT (WINAPI *PFN_PrivateExtractIconsW)(
    LPCWSTR lpszFile, int nIconIndex, int cxIcon, int cyIcon,
    HICON *phicon, UINT *piconid, UINT nIcons, UINT flags);

static HICON extract_exe_hicon(HWND hwnd) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (!pid) return NULL;

    /* For UWP/WinUI3 ApplicationFrameWindow hosts, resolve the real CoreWindow child PID */
    WCHAR cls[64] = {0};
    if (GetClassNameW(hwnd, cls, 64) > 0 && wcscmp(cls, L"ApplicationFrameWindow") == 0) {
        DWORD cpid = 0;
        EnumChildWindows(hwnd, find_uwp_child_cb, (LPARAM)&cpid);
        if (cpid) pid = cpid;
    }

    HANDLE hp = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hp) return NULL;
    WCHAR exe_path[MAX_PATH * 2];
    DWORD len = (DWORD)(sizeof(exe_path) / sizeof(exe_path[0]));
    BOOL got = QueryFullProcessImageNameW(hp, 0, exe_path, &len);
    CloseHandle(hp);
    if (!got || !exe_path[0]) return NULL;

    /* Prefer razor-sharp 48x48 extraction via PrivateExtractIconsW (user32.dll) */
    static PFN_PrivateExtractIconsW s_pfn_extract = NULL;
    static int s_pfn_init = 0;
    if (!s_pfn_init) {
        s_pfn_init = 1;
        HMODULE u32 = GetModuleHandleW(L"user32.dll");
        if (u32) s_pfn_extract = (PFN_PrivateExtractIconsW)(void *)GetProcAddress(u32, "PrivateExtractIconsW");
    }
    HICON hi = NULL;
    if (s_pfn_extract) {
        UINT id = 0;
        if (s_pfn_extract(exe_path, 0, (int)NT_ICON_DIM, (int)NT_ICON_DIM, &hi, &id, 1, 0) > 0 && hi) {
            return hi;
        }
    }
    if (ExtractIconExW(exe_path, 0, &hi, NULL, 1) > 0 && hi) {
        return hi;
    }
    SHFILEINFOW sfi;
    ZeroMemory(&sfi, sizeof(sfi));
    if (SHGetFileInfoW(exe_path, 0, &sfi, sizeof(sfi), SHGFI_ICON | SHGFI_LARGEICON) && sfi.hIcon) {
        return sfi.hIcon;
    }
    return NULL;
}

/* Native Windows 11 taskbar fallback chain:
 *   Tier 1: Shell host AppUserModel icon (CabinetWClass -> explorer.exe index 0 yellow folder)
 *   Tier 2: Live Win32 WM_GETICON (ICON_BIG -> ICON_SMALL2 -> ICON_SMALL; tracks dynamic changes)
 *   Tier 3: Window class icon (GCLP_HICON -> GCLP_HICONSM)
 *   Tier 4: Executable embedded icon (ExtractIconExW index 0; resolves UWP CoreWindow PID) */
static HICON resolve_native_taskbar_hicon(HWND hwnd, int *out_owned, int *out_static_shell) {
    *out_owned = 0;
    *out_static_shell = 0;

    WCHAR cls[64] = {0};
    if (GetClassNameW(hwnd, cls, 64) > 0 && wcscmp(cls, L"CabinetWClass") == 0) {
        HICON hi = extract_exe_hicon(hwnd);
        if (hi) {
            *out_owned = 1;
            *out_static_shell = 1;
            return hi;
        }
    }

    DWORD_PTR res = 0;
    if (SendMessageTimeoutW(hwnd, WM_GETICON, ICON_BIG, 0, SMTO_ABORTIFHUNG | SMTO_NORMAL, 5, &res) && res)
        return (HICON)res;
    if (SendMessageTimeoutW(hwnd, WM_GETICON, ICON_SMALL2, 0, SMTO_ABORTIFHUNG | SMTO_NORMAL, 5, &res) && res)
        return (HICON)res;
    if (SendMessageTimeoutW(hwnd, WM_GETICON, ICON_SMALL, 0, SMTO_ABORTIFHUNG | SMTO_NORMAL, 5, &res) && res)
        return (HICON)res;

    HICON hi = (HICON)(uintptr_t)GetClassLongPtrW(hwnd, GCLP_HICON);
    if (hi) return hi;
    hi = (HICON)(uintptr_t)GetClassLongPtrW(hwnd, GCLP_HICONSM);
    if (hi) return hi;

    hi = extract_exe_hicon(hwnd);
    if (hi) {
        *out_owned = 1;
        *out_static_shell = 1;
        return hi;
    }
    return NULL;
}

static int hicon_to_argb48(HICON hicon, uint32_t *out_argb) {
    const int dim = (int)NT_ICON_DIM;
    HDC scr = GetDC(NULL);
    HDC dc = CreateCompatibleDC(scr);
    ReleaseDC(NULL, scr);
    if (!dc) return 0;

    BITMAPINFO bi;
    ZeroMemory(&bi, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = dim;
    bi.bmiHeader.biHeight = -dim;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    void *bits = NULL;
    HBITMAP dib = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!dib || !bits) {
        if (dib) DeleteObject(dib);
        DeleteDC(dc);
        return 0;
    }
    HGDIOBJ old = SelectObject(dc, dib);
    memset(bits, 0, (size_t)dim * (size_t)dim * 4u);
    BOOL ok = DrawIconEx(dc, 0, 0, hicon, dim, dim, 0, NULL, DI_NORMAL);
    GdiFlush();

    const uint32_t *src = (const uint32_t *)bits;
    int has_alpha = 0;
    int has_visible = 0;
    for (int i = 0; i < dim * dim; i++) {
        if (src[i] & 0xFF000000u) { has_alpha = 1; has_visible = 1; break; }
    }

    if (ok && has_alpha) {
        /* 32-bit ARGB icon: DrawIconEx blends premultiplied BGRA onto zeroed DIB -> un-premultiply */
        for (int i = 0; i < dim * dim; i++) {
            uint32_t px = src[i];
            uint32_t a = (px >> 24) & 0xFFu;
            if (a == 0u) {
                out_argb[i] = 0u;
            } else if (a == 255u) {
                out_argb[i] = px;
            } else {
                uint32_t r = (((px >> 16) & 0xFFu) * 255u + (a / 2u)) / a;
                uint32_t g = (((px >>  8) & 0xFFu) * 255u + (a / 2u)) / a;
                uint32_t b = (( px        & 0xFFu) * 255u + (a / 2u)) / a;
                if (r > 255u) r = 255u;
                if (g > 255u) g = 255u;
                if (b > 255u) b = 255u;
                out_argb[i] = (a << 24) | (r << 16) | (g << 8) | b;
            }
        }
    } else if (ok) {
        /* Legacy 24-bit color + 1-bit AND-mask icon: copy RGB then read DI_MASK for alpha */
        uint32_t rgb_copy[NT_ICON_MAX_PIXELS];
        memcpy(rgb_copy, src, sizeof(rgb_copy));
        memset(bits, 0xFF, (size_t)dim * (size_t)dim * 4u);
        DrawIconEx(dc, 0, 0, hicon, dim, dim, 0, NULL, DI_MASK);
        GdiFlush();
        for (int i = 0; i < dim * dim; i++) {
            if ((src[i] & 0x00FFFFFFu) == 0u) {
                out_argb[i] = (rgb_copy[i] & 0x00FFFFFFu) | 0xFF000000u;
                has_visible = 1;
            } else {
                out_argb[i] = 0u;
            }
        }
    }

    SelectObject(dc, old);
    DeleteObject(dib);
    DeleteDC(dc);
    return (ok && has_visible) ? 1 : 0;
}

static uint32_t fnv1a_32(const uint32_t *data, size_t count) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < count; i++) {
        uint32_t v = data[i];
        h ^= (v & 0xFFu);         h *= 16777619u;
        h ^= ((v >> 8) & 0xFFu);  h *= 16777619u;
        h ^= ((v >> 16) & 0xFFu); h *= 16777619u;
        h ^= ((v >> 24) & 0xFFu); h *= 16777619u;
    }
    return h ? h : 1u;
}

void poll_slot_icon(int idx, CaptureSlot *cs) {
    if (!g_icon_tbl || !cs->hwnd) return;
    DWORD now = GetTickCount();
    if (cs->last_icon_poll_ms != 0 && (now - cs->last_icon_poll_ms) < 500) return;
    cs->last_icon_poll_ms = now;

    /* Static shell/exe icons (e.g. Explorer yellow folder) don't need repeated disk extraction */
    if (cs->icon_is_static_shell && cs->last_icon_hash != 0 && g_icon_tbl->slots[idx].hwnd == cs->hwnd) {
        return;
    }

    HWND hwnd = (HWND)(uintptr_t)cs->hwnd;
    if (!IsWindow(hwnd) || !IsWindowVisible(hwnd)) return;

    int owned = 0, is_static = 0;
    HICON hi = resolve_native_taskbar_hicon(hwnd, &owned, &is_static);
    if (!hi) return;

    if (!owned && hi == cs->last_hicon && cs->last_icon_hash != 0 &&
        g_icon_tbl->slots[idx].hwnd == cs->hwnd) {
        return;
    }

    uint32_t argb[NT_ICON_MAX_PIXELS];
    int ok = hicon_to_argb48(hi, argb);
    if (owned) DestroyIcon(hi);
    if (!ok) return;

    uint32_t h = fnv1a_32(argb, NT_ICON_MAX_PIXELS);
    cs->last_hicon = owned ? NULL : hi;
    cs->icon_is_static_shell = is_static;
    if (h == cs->last_icon_hash && g_icon_tbl->slots[idx].hwnd == cs->hwnd) {
        return;
    }
    cs->last_icon_hash = h;

    NtShmIconSlot *islot = &g_icon_tbl->slots[idx];
    uint32_t cur_seq = __atomic_load_n(&islot->seq, __ATOMIC_RELAXED);
    if (cur_seq & 1u) cur_seq++;
    __atomic_store_n(&islot->seq, cur_seq + 1u, __ATOMIC_RELEASE);
    islot->hwnd   = cs->hwnd;
    islot->width  = NT_ICON_DIM;
    islot->height = NT_ICON_DIM;
    islot->hash   = h;
    memcpy(islot->pixels, argb, sizeof(argb));
    __atomic_store_n(&islot->seq, cur_seq + 2u, __ATOMIC_RELEASE);
    __atomic_add_fetch(&g_icon_tbl->global_seq, 1u, __ATOMIC_RELEASE);
    logmsg("[icon] Synced 48x48 native taskbar icon slot=%d hwnd=0x%x hash=0x%08x static=%d",
           idx, cs->hwnd, h, is_static);
}
