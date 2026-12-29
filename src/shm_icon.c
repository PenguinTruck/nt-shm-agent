#include "shm_agent_internal.h"
#include <shobjidl.h>
#include <propsys.h>
#include <propkey.h>
#include <shlwapi.h>

/* ==================== Native Windows 11 Taskbar Icon 500ms Sync ==================== */
typedef UINT (WINAPI *PFN_PrivateExtractIconsW)(
    LPCWSTR lpszFile, int nIconIndex, int cxIcon, int cyIcon,
    HICON *phicon, UINT *piconid, UINT nIcons, UINT flags);

typedef LONG (WINAPI *PFN_GetApplicationUserModelId)(
    HANDLE hProcess, UINT32 *applicationUserModelIdLength, PWSTR applicationUserModelId);

static PFN_PrivateExtractIconsW get_private_extract_icons(void) {
    static PFN_PrivateExtractIconsW s_fn = NULL;
    static int s_init = 0;
    if (!s_init) {
        s_init = 1;
        HMODULE u32 = GetModuleHandleW(L"user32.dll");
        if (u32) s_fn = (PFN_PrivateExtractIconsW)(void *)GetProcAddress(u32, "PrivateExtractIconsW");
    }
    return s_fn;
}

static HICON extract_icon_from_file_index(const WCHAR *path, int idx) {
    if (!path || !path[0]) return NULL;
    PFN_PrivateExtractIconsW pfn = get_private_extract_icons();
    HICON hi = NULL;
    if (pfn) {
        UINT id = 0;
        if (pfn(path, idx, (int)NT_ICON_DIM, (int)NT_ICON_DIM, &hi, &id, 1, 0) > 0 && hi) {
            return hi;
        }
    }
    if (ExtractIconExW(path, idx, &hi, NULL, 1) > 0 && hi) {
        return hi;
    }
    if (idx == 0) {
        SHFILEINFOW sfi;
        ZeroMemory(&sfi, sizeof(sfi));
        if (SHGetFileInfoW(path, 0, &sfi, sizeof(sfi), SHGFI_ICON | SHGFI_LARGEICON) && sfi.hIcon) {
            return sfi.hIcon;
        }
    }
    return NULL;
}

static DWORD resolve_real_window_pid(HWND hwnd) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (!pid) return 0;
    /* UWP/WinUI3 ApplicationFrameWindow hosts the real app in a child CoreWindow */
    WCHAR cls[64] = {0};
    if (GetClassNameW(hwnd, cls, 64) > 0 && wcscmp(cls, L"ApplicationFrameWindow") == 0) {
        DWORD cpid = 0;
        EnumChildWindows(hwnd, find_uwp_child_cb, (LPARAM)&cpid);
        if (cpid) pid = cpid;
    }
    return pid;
}

static HICON extract_exe_hicon(HWND hwnd) {
    DWORD pid = resolve_real_window_pid(hwnd);
    if (!pid) return NULL;
    HANDLE hp = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hp) return NULL;
    WCHAR exe_path[MAX_PATH * 2];
    DWORD len = (DWORD)(sizeof(exe_path) / sizeof(exe_path[0]));
    BOOL got = QueryFullProcessImageNameW(hp, 0, exe_path, &len);
    CloseHandle(hp);
    if (!got || !exe_path[0]) return NULL;
    return extract_icon_from_file_index(exe_path, 0);
}

static int normalize_bgra32_to_straight_argb(const uint32_t *src, int npix, uint32_t *out_argb) {
    int has_alpha = 0;
    int any_straight_gt_alpha = 0;
    for (int i = 0; i < npix; i++) {
        uint32_t px = src[i];
        uint32_t a = (px >> 24) & 0xFFu;
        if (a != 0u) {
            has_alpha = 1;
            uint32_t r = (px >> 16) & 0xFFu;
            uint32_t g = (px >>  8) & 0xFFu;
            uint32_t b =  px        & 0xFFu;
            if (r > a || g > a || b > a) any_straight_gt_alpha = 1;
        }
    }
    if (!has_alpha) return 0;

    if (any_straight_gt_alpha) {
        memcpy(out_argb, src, (size_t)npix * sizeof(uint32_t));
        return 1;
    }
    for (int i = 0; i < npix; i++) {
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
    return 1;
}

static int hbitmap_to_argb48(HBITMAP hbmp, uint32_t *out_argb) {
    if (!hbmp) return 0;
    const int dim = (int)NT_ICON_DIM;
    BITMAP bm;
    ZeroMemory(&bm, sizeof(bm));
    if (!GetObjectW(hbmp, sizeof(bm), &bm) || bm.bmWidth <= 0 || bm.bmHeight <= 0) return 0;

    HDC scr = GetDC(NULL);
    HDC dst_dc = CreateCompatibleDC(scr);
    HDC src_dc = CreateCompatibleDC(scr);
    ReleaseDC(NULL, scr);
    if (!dst_dc || !src_dc) {
        if (dst_dc) DeleteDC(dst_dc);
        if (src_dc) DeleteDC(src_dc);
        return 0;
    }

    BITMAPINFO bi;
    ZeroMemory(&bi, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = dim;
    bi.bmiHeader.biHeight = -dim;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    void *bits = NULL;
    HBITMAP dib = CreateDIBSection(dst_dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    int ok = 0;
    if (dib && bits) {
        HGDIOBJ old_dst = SelectObject(dst_dc, dib);
        HGDIOBJ old_src = SelectObject(src_dc, hbmp);
        memset(bits, 0, (size_t)dim * (size_t)dim * 4u);
        if (bm.bmWidth == dim && bm.bmHeight == dim) {
            BitBlt(dst_dc, 0, 0, dim, dim, src_dc, 0, 0, SRCCOPY);
        } else {
            SetStretchBltMode(dst_dc, HALFTONE);
            StretchBlt(dst_dc, 0, 0, dim, dim, src_dc, 0, 0, bm.bmWidth, bm.bmHeight, SRCCOPY);
        }
        GdiFlush();
        ok = normalize_bgra32_to_straight_argb((const uint32_t *)bits, dim * dim, out_argb);
        SelectObject(src_dc, old_src);
        SelectObject(dst_dc, old_dst);
    }
    if (dib) DeleteObject(dib);
    DeleteDC(src_dc);
    DeleteDC(dst_dc);
    return ok;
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
    int has_visible = 0;
    if (ok && normalize_bgra32_to_straight_argb(src, dim * dim, out_argb)) {
        has_visible = 1;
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

/* Official Windows 8/10/11 Shell AppResolver (the exact COM object explorer.exe Taskbar uses
 * to resolve any HWND -> AppUserModelID without hardcoding window class names). */
static const GUID CLSID_StartMenuCacheAndAppResolver_L =
    {0x660b90c8, 0x73a9, 0x4b58, {0x8c, 0xae, 0x35, 0x5b, 0x7f, 0x55, 0x34, 0x1b}};
static const GUID IID_IApplicationResolver2_L =
    {0xde25675a, 0x72de, 0x44b4, {0x93, 0x73, 0x05, 0x17, 0x04, 0x50, 0xc1, 0x40}};

typedef struct IApplicationResolver2_L IApplicationResolver2_L;
typedef struct {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(IApplicationResolver2_L *, REFIID, void **);
    ULONG   (STDMETHODCALLTYPE *AddRef)(IApplicationResolver2_L *);
    ULONG   (STDMETHODCALLTYPE *Release)(IApplicationResolver2_L *);
    HRESULT (STDMETHODCALLTYPE *GetAppIDForShortcut)(IApplicationResolver2_L *, IShellItem *, PWSTR *);
    HRESULT (STDMETHODCALLTYPE *GetAppIDForShortcutObject)(IApplicationResolver2_L *, IShellLinkW *, IShellItem *, PWSTR *);
    HRESULT (STDMETHODCALLTYPE *GetAppIDForWindow)(IApplicationResolver2_L *, HWND, PWSTR *, BOOL *, BOOL *, BOOL *);
} IApplicationResolver2Vtbl_L;
struct IApplicationResolver2_L { const IApplicationResolver2Vtbl_L *lpVtbl; };

/* Tier 1 (Official Windows 10/11 Shell Taskbar API — zero hardcoded class names):
 *   1A. SHGetPropertyStoreForWindow(PKEY_AppUserModel_RelaunchIconResource) -> PrivateExtractIconsW
 *   1B. AppUserModelID from: IPropertyStore(PKEY_AppUserModel_ID) -> IApplicationResolver2::GetAppIDForWindow
 *       -> kernel32!GetApplicationUserModelId(process), resolved via
 *       shell:AppsFolder\<AUMID> -> IShellItemImageFactory::GetImage(48x48) */
static int try_shell_app_model_icon(HWND hwnd, uint32_t *out_argb, char *tier_tag, size_t tag_cap) {
    WCHAR aumid[256] = {0};
    IPropertyStore *ps = NULL;
    if (SUCCEEDED(SHGetPropertyStoreForWindow(hwnd, &IID_IPropertyStore, (void **)&ps)) && ps) {
        PROPVARIANT pv;
        PropVariantInit(&pv);
        if (SUCCEEDED(IPropertyStore_GetValue(ps, &PKEY_AppUserModel_RelaunchIconResource, &pv))) {
            if (pv.vt == VT_LPWSTR && pv.pwszVal && pv.pwszVal[0]) {
                const WCHAR *raw = pv.pwszVal;
                if (raw[0] == L'@') raw++;
                WCHAR expanded[MAX_PATH * 2] = {0};
                if (ExpandEnvironmentStringsW(raw, expanded, MAX_PATH * 2) > 0) {
                    int idx = PathParseIconLocationW(expanded);
                    HICON hi = extract_icon_from_file_index(expanded, idx);
                    if (hi) {
                        int ok = hicon_to_argb48(hi, out_argb);
                        DestroyIcon(hi);
                        if (ok) {
                            PropVariantClear(&pv);
                            IPropertyStore_Release(ps);
                            snprintf(tier_tag, tag_cap, "Tier1A-RelaunchIcon");
                            return 1;
                        }
                    }
                }
            }
            PropVariantClear(&pv);
        }

        PropVariantInit(&pv);
        if (SUCCEEDED(IPropertyStore_GetValue(ps, &PKEY_AppUserModel_ID, &pv))) {
            if (pv.vt == VT_LPWSTR && pv.pwszVal && pv.pwszVal[0]) {
                wcsncpy(aumid, pv.pwszVal, 255);
                aumid[255] = 0;
            }
            PropVariantClear(&pv);
        }
        IPropertyStore_Release(ps);
    }

    /* Windows 10/11 Taskbar's own AppResolver resolves Explorer, Start Menu apps, UWP, PWAs -> AUMID */
    if (!aumid[0]) {
        IApplicationResolver2_L *ar = NULL;
        HRESULT hr_ar = CoCreateInstance(&CLSID_StartMenuCacheAndAppResolver_L, NULL,
                                         CLSCTX_INPROC_SERVER, &IID_IApplicationResolver2_L,
                                         (void **)&ar);
        if (SUCCEEDED(hr_ar) && ar) {
            PWSTR resolved = NULL;
            BOOL pin_prev = FALSE, explicit_id = FALSE, emb_valid = FALSE;
            HRESULT hr_w = ar->lpVtbl->GetAppIDForWindow(ar, hwnd, &resolved, &pin_prev, &explicit_id, &emb_valid);
            if (SUCCEEDED(hr_w) && resolved && resolved[0]) {
                wcsncpy(aumid, resolved, 255);
                aumid[255] = 0;
            }
            if (resolved) CoTaskMemFree(resolved);
            ar->lpVtbl->Release(ar);
        }
    }

    /* Packaged MSIX/UWP processes expose their AUMID via kernel32!GetApplicationUserModelId */
    if (!aumid[0]) {
        static PFN_GetApplicationUserModelId s_fn = NULL;
        static int s_init = 0;
        if (!s_init) {
            s_init = 1;
            HMODULE k32 = GetModuleHandleW(L"kernel32.dll");
            if (k32) s_fn = (PFN_GetApplicationUserModelId)(void *)GetProcAddress(k32, "GetApplicationUserModelId");
        }
        if (s_fn) {
            DWORD pid = resolve_real_window_pid(hwnd);
            if (pid) {
                HANDLE hp = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
                if (hp) {
                    UINT32 alen = 256;
                    if (s_fn(hp, &alen, aumid) != ERROR_SUCCESS) aumid[0] = 0;
                    CloseHandle(hp);
                }
            }
        }
    }

    if (aumid[0]) {
        WCHAR parse_name[320];
        _snwprintf(parse_name, 320, L"shell:AppsFolder\\%ls", aumid);
        parse_name[319] = 0;
        IShellItemImageFactory *fac = NULL;
        if (SUCCEEDED(SHCreateItemFromParsingName(parse_name, NULL, &IID_IShellItemImageFactory, (void **)&fac)) && fac) {
            SIZE sz = { (LONG)NT_ICON_DIM, (LONG)NT_ICON_DIM };
            HBITMAP hbmp = NULL;
            HRESULT hr = IShellItemImageFactory_GetImage(fac, sz, SIIGBF_ICONONLY | SIIGBF_RESIZETOFIT, &hbmp);
            if (FAILED(hr) || !hbmp) {
                hr = IShellItemImageFactory_GetImage(fac, sz, SIIGBF_RESIZETOFIT, &hbmp);
            }
            IShellItemImageFactory_Release(fac);
            if (SUCCEEDED(hr) && hbmp) {
                int ok = hbitmap_to_argb48(hbmp, out_argb);
                DeleteObject(hbmp);
                if (ok) {
                    char aumid_utf8[96] = {0};
                    WideCharToMultiByte(CP_UTF8, 0, aumid, -1, aumid_utf8, sizeof(aumid_utf8) - 1, NULL, NULL);
                    snprintf(tier_tag, tag_cap, "Tier1B-AppsFolder(%s)", aumid_utf8);
                    return 1;
                }
            }
        } else {
            char aumid_utf8[96] = {0};
            WideCharToMultiByte(CP_UTF8, 0, aumid, -1, aumid_utf8, sizeof(aumid_utf8) - 1, NULL, NULL);
            logmsg("[icon] AppsFolder lookup miss hwnd=0x%x aumid=%s", (unsigned)(uintptr_t)hwnd, aumid_utf8);
        }
    }
    return 0;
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

/* Native Windows 11 taskbar fallback chain (zero hardcoded window classes):
 *   Tier 1: Shell AppUserModel (PKEY_AppUserModel_RelaunchIconResource / shell:AppsFolder\<AUMID>)
 *   Tier 2: Live Win32 WM_GETICON (ICON_BIG -> ICON_SMALL2 -> ICON_SMALL; tracks dynamic changes)
 *   Tier 3: Window class icon (GCLP_HICON -> GCLP_HICONSM)
 *   Tier 4: Executable embedded icon (PrivateExtractIconsW 48x48 -> ExtractIconExW -> SHGetFileInfoW) */
void poll_slot_icon(int idx, CaptureSlot *cs) {
    if (!g_icon_tbl || !cs->hwnd) return;
    DWORD now = GetTickCount();
    if (cs->last_icon_poll_ms != 0 && (now - cs->last_icon_poll_ms) < 500) return;
    cs->last_icon_poll_ms = now;

    /* Static AppUserModel / exe icons don't need repeated shell/disk lookups */
    if (cs->icon_is_static_shell && cs->last_icon_hash != 0 && g_icon_tbl->slots[idx].hwnd == cs->hwnd) {
        return;
    }

    HWND hwnd = (HWND)(uintptr_t)cs->hwnd;
    if (!IsWindow(hwnd) || !IsWindowVisible(hwnd)) return;

    uint32_t argb[NT_ICON_MAX_PIXELS];
    char tier_tag[128] = "";
    int got = 0;
    int is_static = 0;
    HICON live_hi = NULL;

    /* Tier 1: Official Windows Shell AppUserModel API (works for Explorer, UWP/MSIX, PWAs, etc.) */
    if (cs->last_icon_hash == 0) {
        if (try_shell_app_model_icon(hwnd, argb, tier_tag, sizeof(tier_tag))) {
            got = 1;
            is_static = 1;
        }
    }

    /* Tier 2 & 3: Live Win32 WM_GETICON -> GCLP_HICON (dynamic per-window icon) */
    if (!got) {
        DWORD_PTR res = 0;
        if (SendMessageTimeoutW(hwnd, WM_GETICON, ICON_BIG, 0, SMTO_ABORTIFHUNG | SMTO_NORMAL, 5, &res) && res) {
            live_hi = (HICON)res;
            snprintf(tier_tag, sizeof(tier_tag), "Tier2-WM_GETICON_BIG");
        } else if (SendMessageTimeoutW(hwnd, WM_GETICON, ICON_SMALL2, 0, SMTO_ABORTIFHUNG | SMTO_NORMAL, 5, &res) && res) {
            live_hi = (HICON)res;
            snprintf(tier_tag, sizeof(tier_tag), "Tier2-WM_GETICON_SMALL2");
        } else if (SendMessageTimeoutW(hwnd, WM_GETICON, ICON_SMALL, 0, SMTO_ABORTIFHUNG | SMTO_NORMAL, 5, &res) && res) {
            live_hi = (HICON)res;
            snprintf(tier_tag, sizeof(tier_tag), "Tier2-WM_GETICON_SMALL");
        } else if ((live_hi = (HICON)(uintptr_t)GetClassLongPtrW(hwnd, GCLP_HICON)) != NULL) {
            snprintf(tier_tag, sizeof(tier_tag), "Tier3-GCLP_HICON");
        } else if ((live_hi = (HICON)(uintptr_t)GetClassLongPtrW(hwnd, GCLP_HICONSM)) != NULL) {
            snprintf(tier_tag, sizeof(tier_tag), "Tier3-GCLP_HICONSM");
        }

        if (live_hi) {
            if (live_hi == cs->last_hicon && cs->last_icon_hash != 0 &&
                g_icon_tbl->slots[idx].hwnd == cs->hwnd) {
                return;
            }
            got = hicon_to_argb48(live_hi, argb);
        }
    }

    /* Tier 4: Executable embedded icon (handles console, games, Vulkan/GL demos, etc.) */
    if (!got) {
        HICON exe_hi = extract_exe_hicon(hwnd);
        if (exe_hi) {
            got = hicon_to_argb48(exe_hi, argb);
            DestroyIcon(exe_hi);
            if (got) {
                is_static = 1;
                snprintf(tier_tag, sizeof(tier_tag), "Tier4-ExeIcon");
            }
        }
    }

    if (!got) return;

    uint32_t h = fnv1a_32(argb, NT_ICON_MAX_PIXELS);
    cs->last_hicon = live_hi;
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
    logmsg("[icon] Synced 48x48 slot=%d hwnd=0x%x hash=0x%08x via=%s",
           idx, cs->hwnd, h, tier_tag);
}
