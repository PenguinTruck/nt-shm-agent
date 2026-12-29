#include "shm_agent_internal.h"

/* ==================== Minimal Pure-C WinRT WGC COM Vtables ==================== */
typedef struct {
    INT32 Width;
    INT32 Height;
} WgcSizeInt32;

static const INT32 WGC_FMT_B8G8R8A8 = 87;

static const GUID IID_IGraphicsCaptureItemInterop_L =
    {0x3628e81b, 0x3cac, 0x4c60, {0xb7, 0xf4, 0x23, 0xce, 0x0e, 0x0c, 0x33, 0x56}};
static const GUID IID_IGraphicsCaptureItem_L =
    {0x79c3f95b, 0x31f7, 0x4ec2, {0xa4, 0x64, 0x63, 0x2e, 0xf5, 0xd3, 0x07, 0x60}};
static const GUID IID_IDirect3D11CaptureFramePoolStatics2_L =
    {0x589b103f, 0x6bbc, 0x5df5, {0xa9, 0x91, 0x02, 0xe2, 0x8b, 0x3b, 0x66, 0xd5}};
static const GUID IID_IDirect3DDxgiInterfaceAccess_L =
    {0xa9b3d012, 0x3df2, 0x4ee3, {0xb8, 0xd1, 0x86, 0x95, 0xf4, 0x57, 0xd3, 0xc1}};
static const GUID IID_IGraphicsCaptureSession2_L =
    {0x2c39ae40, 0x7d2e, 0x5044, {0x80, 0x4e, 0x8b, 0x67, 0x99, 0xd4, 0xcf, 0x9e}};
static const GUID IID_IGraphicsCaptureSession3_L =
    {0xf2cdd966, 0x22ae, 0x5ea1, {0x95, 0x96, 0x3a, 0x28, 0x93, 0x44, 0xc3, 0xbe}};
static const GUID IID_IClosable_L =
    {0x30d5a829, 0x7fa4, 0x4026, {0x83, 0xbb, 0xd7, 0x5b, 0xae, 0x4e, 0xa9, 0x9e}};
static const GUID IID_ID3D11Texture2D_L =
    {0x6f15aaf2, 0xd208, 0x4e89, {0x9a, 0xb4, 0x48, 0x95, 0x35, 0xd3, 0x4f, 0x9c}};
static const GUID IID_IDXGIDevice_L =
    {0x54ec77fa, 0x1377, 0x44e6, {0x8c, 0x32, 0x88, 0xfd, 0x5f, 0x44, 0xc8, 0x4c}};

#define IUNKNOWN_METHODS(T) \
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(T *This, REFIID riid, void **ppv); \
    ULONG   (STDMETHODCALLTYPE *AddRef)(T *This); \
    ULONG   (STDMETHODCALLTYPE *Release)(T *This);

#define IINSPECTABLE_METHODS(T) \
    IUNKNOWN_METHODS(T) \
    HRESULT (STDMETHODCALLTYPE *GetIids)(T *This, ULONG *iidCount, IID **iids); \
    HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(T *This, HSTRING *className); \
    HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(T *This, TrustLevel *trustLevel);

typedef struct IClosable_L IClosable_L;
typedef struct {
    IINSPECTABLE_METHODS(IClosable_L)
    HRESULT (STDMETHODCALLTYPE *Close)(IClosable_L *This);
} IClosable_LVtbl;
struct IClosable_L { const IClosable_LVtbl *lpVtbl; };

typedef struct IDxgiAccess_L IDxgiAccess_L;
typedef struct {
    IUNKNOWN_METHODS(IDxgiAccess_L)
    HRESULT (STDMETHODCALLTYPE *GetInterface)(IDxgiAccess_L *This, REFIID iid, void **p);
} IDxgiAccess_LVtbl;
struct IDxgiAccess_L { const IDxgiAccess_LVtbl *lpVtbl; };

typedef struct IItemInterop_L IItemInterop_L;
typedef struct {
    IUNKNOWN_METHODS(IItemInterop_L)
    HRESULT (STDMETHODCALLTYPE *CreateForWindow)(IItemInterop_L *This, HWND window, REFIID riid, void **result);
    HRESULT (STDMETHODCALLTYPE *CreateForMonitor)(IItemInterop_L *This, HMONITOR mon, REFIID riid, void **result);
} IItemInterop_LVtbl;
struct IItemInterop_L { const IItemInterop_LVtbl *lpVtbl; };

typedef struct {
    IINSPECTABLE_METHODS(ICaptureItem_L)
    HRESULT (STDMETHODCALLTYPE *get_DisplayName)(ICaptureItem_L *This, HSTRING *value);
    HRESULT (STDMETHODCALLTYPE *get_Size)(ICaptureItem_L *This, WgcSizeInt32 *value);
    HRESULT (STDMETHODCALLTYPE *add_Closed)(ICaptureItem_L *This, void *handler, void *token);
    HRESULT (STDMETHODCALLTYPE *remove_Closed)(ICaptureItem_L *This, UINT64 token);
} ICaptureItem_LVtbl;
struct ICaptureItem_L { const ICaptureItem_LVtbl *lpVtbl; };

typedef struct ICaptureFrame_L ICaptureFrame_L;
typedef struct {
    IINSPECTABLE_METHODS(ICaptureFrame_L)
    HRESULT (STDMETHODCALLTYPE *get_Surface)(ICaptureFrame_L *This, IInspectable **value);
    HRESULT (STDMETHODCALLTYPE *get_SystemRelativeTime)(ICaptureFrame_L *This, INT64 *value);
    HRESULT (STDMETHODCALLTYPE *get_ContentSize)(ICaptureFrame_L *This, WgcSizeInt32 *value);
} ICaptureFrame_LVtbl;
struct ICaptureFrame_L { const ICaptureFrame_LVtbl *lpVtbl; };

typedef struct {
    IINSPECTABLE_METHODS(ICaptureSession_L)
    HRESULT (STDMETHODCALLTYPE *StartCapture)(ICaptureSession_L *This);
} ICaptureSession_LVtbl;
struct ICaptureSession_L { const ICaptureSession_LVtbl *lpVtbl; };

typedef struct ICaptureSession2_L ICaptureSession2_L;
typedef struct {
    IINSPECTABLE_METHODS(ICaptureSession2_L)
    HRESULT (STDMETHODCALLTYPE *get_IsCursorCaptureEnabled)(ICaptureSession2_L *This, boolean *value);
    HRESULT (STDMETHODCALLTYPE *put_IsCursorCaptureEnabled)(ICaptureSession2_L *This, boolean value);
} ICaptureSession2_LVtbl;
struct ICaptureSession2_L { const ICaptureSession2_LVtbl *lpVtbl; };

typedef struct ICaptureSession3_L ICaptureSession3_L;
typedef struct {
    IINSPECTABLE_METHODS(ICaptureSession3_L)
    HRESULT (STDMETHODCALLTYPE *get_IsBorderRequired)(ICaptureSession3_L *This, boolean *value);
    HRESULT (STDMETHODCALLTYPE *put_IsBorderRequired)(ICaptureSession3_L *This, boolean value);
} ICaptureSession3_LVtbl;
struct ICaptureSession3_L { const ICaptureSession3_LVtbl *lpVtbl; };

typedef struct {
    IINSPECTABLE_METHODS(IFramePool_L)
    HRESULT (STDMETHODCALLTYPE *Recreate)(IFramePool_L *This, IInspectable *device, INT32 pixelFormat, INT32 numBufs, WgcSizeInt32 size);
    HRESULT (STDMETHODCALLTYPE *TryGetNextFrame)(IFramePool_L *This, ICaptureFrame_L **result);
    HRESULT (STDMETHODCALLTYPE *add_FrameArrived)(IFramePool_L *This, void *handler, void *token);
    HRESULT (STDMETHODCALLTYPE *remove_FrameArrived)(IFramePool_L *This, UINT64 token);
    HRESULT (STDMETHODCALLTYPE *CreateCaptureSession)(IFramePool_L *This, ICaptureItem_L *item, ICaptureSession_L **result);
    HRESULT (STDMETHODCALLTYPE *get_DispatcherQueue)(IFramePool_L *This, IInspectable **value);
} IFramePool_LVtbl;
struct IFramePool_L { const IFramePool_LVtbl *lpVtbl; };

typedef struct IFramePoolStatics2_L IFramePoolStatics2_L;
typedef struct {
    IINSPECTABLE_METHODS(IFramePoolStatics2_L)
    HRESULT (STDMETHODCALLTYPE *CreateFreeThreaded)(
        IFramePoolStatics2_L *This, IInspectable *device, INT32 pixelFormat,
        INT32 numBufs, WgcSizeInt32 size, IFramePool_L **result);
} IFramePoolStatics2_LVtbl;
struct IFramePoolStatics2_L { const IFramePoolStatics2_LVtbl *lpVtbl; };

typedef HRESULT (WINAPI *PFN_CreateD3D11DeviceFromDXGI)(IDXGIDevice *, IInspectable **);


static ID3D11Device        *g_d3d_dev = NULL;
static ID3D11DeviceContext *g_d3d_ctx = NULL;
static IInspectable        *g_winrt_dev = NULL;
static IItemInterop_L      *g_item_interop = NULL;
static IFramePoolStatics2_L *g_pool_statics = NULL;
int g_wgc_ready = 0;

/* Reusable GDI PrintWindow fallback buffers */
static HDC      g_mem_dc = NULL;
static HBITMAP  g_dib = NULL;
static void    *g_dib_bits = NULL;
static int      g_dib_w = 0, g_dib_h = 0;

static void close_winrt_obj(void *raw) {
    if (!raw) return;
    IUnknown *obj = (IUnknown *)raw;
    IClosable_L *cl = NULL;
    if (SUCCEEDED(obj->lpVtbl->QueryInterface(obj, &IID_IClosable_L, (void **)&cl)) && cl) {
        cl->lpVtbl->Close(cl);
        cl->lpVtbl->Release(cl);
    }
    obj->lpVtbl->Release(obj);
}

void release_slot_wgc(CaptureSlot *cs) {
    if (cs->session) { close_winrt_obj(cs->session); cs->session = NULL; }
    if (cs->pool)    { close_winrt_obj(cs->pool);    cs->pool = NULL; }
    if (cs->item)    { cs->item->lpVtbl->Release(cs->item); cs->item = NULL; }
    if (cs->staging) { ID3D11Texture2D_Release(cs->staging); cs->staging = NULL; }
    cs->stage_w = cs->stage_h = cs->pool_w = cs->pool_h = 0;
    cs->use_wgc = 0;
}

int init_wgc(void) {
    HRESULT hr = RoInitialize(RO_INIT_MULTITHREADED);
    if (FAILED(hr) && hr != RPC_E_CHANGED_MODE) {
        logmsg("[wgc] RoInitialize failed hr=0x%08lx", (unsigned long)hr);
        return -1;
    }

    D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0;
    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                           NULL, 0, D3D11_SDK_VERSION, &g_d3d_dev, &fl, &g_d3d_ctx);
    if (FAILED(hr)) {
        hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                               NULL, 0, D3D11_SDK_VERSION, &g_d3d_dev, &fl, &g_d3d_ctx);
        if (FAILED(hr)) {
            logmsg("[wgc] D3D11CreateDevice failed hr=0x%08lx", (unsigned long)hr);
            return -1;
        }
        logmsg("[wgc] D3D11 WARP device created (fl=0x%x)", (unsigned)fl);
    } else {
        logmsg("[wgc] D3D11 Hardware device created (fl=0x%x)", (unsigned)fl);
    }

    IDXGIDevice *dxgi_dev = NULL;
    hr = ID3D11Device_QueryInterface(g_d3d_dev, &IID_IDXGIDevice_L, (void **)&dxgi_dev);
    if (FAILED(hr) || !dxgi_dev) return -1;

    HMODULE hD3D11 = GetModuleHandleW(L"d3d11.dll");
    PFN_CreateD3D11DeviceFromDXGI pfnCreate =
        (PFN_CreateD3D11DeviceFromDXGI)(void *)GetProcAddress(hD3D11, "CreateDirect3D11DeviceFromDXGIDevice");
    if (!pfnCreate) { IDXGIDevice_Release(dxgi_dev); return -1; }

    hr = pfnCreate(dxgi_dev, &g_winrt_dev);
    IDXGIDevice_Release(dxgi_dev);
    if (FAILED(hr) || !g_winrt_dev) {
        logmsg("[wgc] CreateDirect3D11DeviceFromDXGIDevice failed hr=0x%08lx", (unsigned long)hr);
        return -1;
    }

    HSTRING hs_item = NULL, hs_pool = NULL;
    const wchar_t *cn_item = L"Windows.Graphics.Capture.GraphicsCaptureItem";
    const wchar_t *cn_pool = L"Windows.Graphics.Capture.Direct3D11CaptureFramePool";
    WindowsCreateString(cn_item, (UINT32)wcslen(cn_item), &hs_item);
    WindowsCreateString(cn_pool, (UINT32)wcslen(cn_pool), &hs_pool);

    hr = RoGetActivationFactory(hs_item, &IID_IGraphicsCaptureItemInterop_L, (void **)&g_item_interop);
    if (SUCCEEDED(hr)) {
        hr = RoGetActivationFactory(hs_pool, &IID_IDirect3D11CaptureFramePoolStatics2_L, (void **)&g_pool_statics);
    }
    WindowsDeleteString(hs_item);
    WindowsDeleteString(hs_pool);

    if (FAILED(hr) || !g_item_interop || !g_pool_statics) {
        logmsg("[wgc] RoGetActivationFactory failed hr=0x%08lx (PrintWindow+SHM fallback)", (unsigned long)hr);
        return -1;
    }
    g_wgc_ready = 1;
    logmsg("[wgc] WGC initialized cleanly!");
    return 0;
}

int start_wgc_for_slot(CaptureSlot *cs) {
    if (!g_wgc_ready || cs->wgc_failed) return -1;
    HWND hwnd = (HWND)(uintptr_t)cs->hwnd;
    if (!IsWindow(hwnd) || !IsWindowVisible(hwnd) || IsIconic(hwnd)) return -1;

    HRESULT hr = g_item_interop->lpVtbl->CreateForWindow(
        g_item_interop, hwnd, &IID_IGraphicsCaptureItem_L, (void **)&cs->item);
    if (FAILED(hr) || !cs->item) {
        logmsg("[wgc] CreateForWindow(0x%x) failed hr=0x%08lx -> PrintWindow fallback", cs->hwnd, (unsigned long)hr);
        cs->wgc_failed = 1;
        return -1;
    }

    WgcSizeInt32 sz = {0, 0};
    cs->item->lpVtbl->get_Size(cs->item, &sz);
    if (sz.Width <= 0 || sz.Height <= 0) {
        release_slot_wgc(cs);
        return -1;
    }

    /* Grow-only FramePool capacity: for resizable top-level windows, allocate at least
     * full monitor size once so live resize NEVER triggers FramePool::Recreate() +
     * double-vblank stall (+40ms) or D3D11 staging texture churn! */
    WgcSizeInt32 pool_sz = sz;
    if (GetWindowLongW(hwnd, GWL_STYLE) & WS_THICKFRAME) {
        MONITORINFO mi;
        mi.cbSize = sizeof(mi);
        HMONITOR hm = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        if (GetMonitorInfoW(hm, &mi)) {
            int mw = mi.rcMonitor.right - mi.rcMonitor.left;
            int mh = mi.rcMonitor.bottom - mi.rcMonitor.top;
            if (mw > pool_sz.Width)  pool_sz.Width  = mw;
            if (mh > pool_sz.Height) pool_sz.Height = mh;
        }
    }

    hr = g_pool_statics->lpVtbl->CreateFreeThreaded(
        g_pool_statics, g_winrt_dev, WGC_FMT_B8G8R8A8, 2, pool_sz, &cs->pool);
    if (FAILED(hr) || !cs->pool) {
        logmsg("[wgc] CreateFreeThreaded(0x%x) failed hr=0x%08lx", cs->hwnd, (unsigned long)hr);
        release_slot_wgc(cs);
        cs->wgc_failed = 1;
        return -1;
    }
    cs->pool_w = pool_sz.Width;
    cs->pool_h = pool_sz.Height;

    hr = cs->pool->lpVtbl->CreateCaptureSession(cs->pool, cs->item, &cs->session);
    if (FAILED(hr) || !cs->session) {
        logmsg("[wgc] CreateCaptureSession(0x%x) failed hr=0x%08lx", cs->hwnd, (unsigned long)hr);
        release_slot_wgc(cs);
        cs->wgc_failed = 1;
        return -1;
    }

    ICaptureSession2_L *s2 = NULL;
    if (SUCCEEDED(cs->session->lpVtbl->QueryInterface(cs->session, &IID_IGraphicsCaptureSession2_L, (void **)&s2)) && s2) {
        s2->lpVtbl->put_IsCursorCaptureEnabled(s2, 0);
        s2->lpVtbl->Release(s2);
    }
    ICaptureSession3_L *s3 = NULL;
    if (SUCCEEDED(cs->session->lpVtbl->QueryInterface(cs->session, &IID_IGraphicsCaptureSession3_L, (void **)&s3)) && s3) {
        s3->lpVtbl->put_IsBorderRequired(s3, 0);
        s3->lpVtbl->Release(s3);
    }

    hr = cs->session->lpVtbl->StartCapture(cs->session);
    if (FAILED(hr)) {
        logmsg("[wgc] StartCapture(0x%x) failed hr=0x%08lx", cs->hwnd, (unsigned long)hr);
        release_slot_wgc(cs);
        cs->wgc_failed = 1;
        return -1;
    }

    RECT vis, full;
    get_visible_rect(hwnd, &vis, &full);
    cs->use_wgc    = 1;
    cs->wgc_ml     = vis.left - full.left;
    cs->wgc_mt     = vis.top - full.top;
    cs->wgc_mr     = full.right - vis.right;
    cs->wgc_mb     = full.bottom - vis.bottom;
    cs->wgc_zoomed = IsZoomed(hwnd) ? 1 : 0;
    g_hdr->capture_mode = 2;
    logmsg("[wgc] Started WGC capture for hwnd=0x%x (%dx%d zoomed=%d inset=%d,%d,%d,%d)",
           cs->hwnd, sz.Width, sz.Height, cs->wgc_zoomed,
           cs->wgc_ml, cs->wgc_mt, cs->wgc_mr, cs->wgc_mb);
    return 0;
}

static BOOL CALLBACK nudge_owned_dwm_cb(HWND h, LPARAM lp) {
    HWND owner = (HWND)(uintptr_t)lp;
    if (h == owner || !IsWindowVisible(h) || IsIconic(h)) return TRUE;
    if (GetWindow(h, GW_OWNER) != owner) return TRUE;
    RECT rc;
    if (!GetWindowRect(h, &rc)) return TRUE;
    /* Force Windows 11 DWM (dwmcore.dll) to recompute the owned CWindowNode's owner-relative
     * visual offset after top/left-edge resize where the owner moved while the owned window
     * stayed at the same screen coordinate (otherwise DWM keeps the stale offset even across
     * WGC session recreation!). SWP_NOSIZE avoids re-triggering resize_dirty. */
    SetWindowPos(h, NULL, rc.left + 1, rc.top + 1, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
    SetWindowPos(h, NULL, rc.left, rc.top, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
    return TRUE;
}

void poll_wgc_slot(int idx, CaptureSlot *cs) {
    HWND hwnd = (HWND)(uintptr_t)cs->hwnd;
    if (!IsWindow(hwnd) || !IsWindowVisible(hwnd) || IsIconic(hwnd)) return;

    RECT vis, full;
    get_visible_rect(hwnd, &vis, &full);
    int vw = vis.right - vis.left;
    int vh = vis.bottom - vis.top;
    int ml = vis.left - full.left;
    int mt = vis.top - full.top;
    int mr = full.right - vis.right;
    int mb = full.bottom - vis.bottom;
    int zoomed = IsZoomed(hwnd) ? 1 : 0;

    /* Windows DWM binds a GraphicsCaptureItem's frame-inset and owned-window visual offsets at
     * CreateForWindow() time.
     * 1) Whenever maximize state changes (once DWM inset settles) or a valid DWM inset change
     *    persists across 5 stable ticks (per-monitor DPI switch, fullscreen/borderless toggle),
     *    recreate the WGC session. Strict is_valid_dwm_inset() + debounce prevents spurious
     *    mid-drag/mid-resize recreates from 1ms GetWindowRect vs DWMWA_EXTENDED_FRAME_BOUNDS races.
     * 2) After ANY resize settles (~180ms unchanged, no in-flight SWP, mouse released), flush
     *    deferred Win32 child layout and rebind the WGC session ONCE so Windows 11 DWM recomputes
     *    exact 0px relative offsets for owned layered/popup child visuals (fixes top/left-edge
     *    resize clipping across all Win32/DWM apps without mid-drag stutter). */
    int inset_changed = (ml != cs->wgc_ml || mt != cs->wgc_mt || mr != cs->wgc_mr || mb != cs->wgc_mb);
    int inset_valid   = is_valid_dwm_inset(ml, mt, mr, mb);
    int do_recreate   = 0;
    if (zoomed != cs->wgc_zoomed) {
        if (inset_valid || ++cs->zoom_wait_ticks >= 15) {
            do_recreate = 1;
        }
    } else {
        cs->zoom_wait_ticks = 0;
        if (inset_changed && inset_valid &&
            cs->pending_gen <= cs->applied_gen && !cs->swp_in_flight) {
            if (++cs->inset_chg_ticks >= 5) {
                do_recreate = 1;
            }
        } else {
            cs->inset_chg_ticks = 0;
        }
    }
    if (do_recreate) {
        cs->zoom_wait_ticks = 0;
        cs->inset_chg_ticks = 0;
        cs->resize_dirty    = 0;
        dtelem("WGC_RECREATE hwnd=0x%x zoomed=%d->%d inset=(%d,%d,%d,%d)->(%d,%d,%d,%d) vis=(%ld,%ld %dx%d)",
               cs->hwnd, cs->wgc_zoomed, zoomed,
               cs->wgc_ml, cs->wgc_mt, cs->wgc_mr, cs->wgc_mb,
               ml, mt, mr, mb,
               vis.left, vis.top, vw, vh);
        release_slot_wgc(cs);
        start_wgc_for_slot(cs);
        return;
    }

    if (cs->resize_dirty &&
        cs->last_w > 0 && cs->last_w == vw && cs->last_h == vh &&
        cs->pending_gen <= cs->applied_gen && !cs->swp_in_flight &&
        (GetAsyncKeyState(VK_LBUTTON) & 0x8000) == 0 &&
        (GetTickCount() - cs->last_resize_ms) >= 180) {
        cs->resize_dirty    = 0;
        cs->inset_chg_ticks = 0;
        RedrawWindow(hwnd, NULL, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN);
        EnumWindows(nudge_owned_dwm_cb, (LPARAM)(uintptr_t)hwnd);
        dtelem("WGC_POST_RESIZE_REBIND hwnd=0x%x vis=(%ld,%ld %dx%d) inset=(%d,%d,%d,%d)",
               cs->hwnd, vis.left, vis.top, vw, vh, ml, mt, mr, mb);
        release_slot_wgc(cs);
        start_wgc_for_slot(cs);
        return;
    }

    ICaptureFrame_L *latest = NULL;
    for (;;) {
        ICaptureFrame_L *f = NULL;
        HRESULT hr = cs->pool->lpVtbl->TryGetNextFrame(cs->pool, &f);
        if (FAILED(hr) || !f) break;
        if (latest) close_winrt_obj(latest);
        latest = f;
    }

    if (!latest) {
        if (cs->last_w > 0) {
            NtShmSlot *slot = &g_hdr->slots[idx];
            uint32_t new_app_gen = evaluate_applied_gen(cs, hwnd, vis.left, vis.top, vw, vh, 0);
            uint32_t new_wstate = IsZoomed(hwnd) ? NT_SHM_STATE_MAXIMIZED : NT_SHM_STATE_NORMAL;
            int pos_chg = (cs->last_x != vis.left || cs->last_y != vis.top);
            int meta_chg = (slot->applied_gen != new_app_gen || slot->win_state != new_wstate);
            if (pos_chg || meta_chg) {
                uint32_t s = __atomic_load_n(&slot->seq, __ATOMIC_RELAXED);
                if (s & 1u) s++;
                __atomic_store_n(&slot->seq, s + 1u, __ATOMIC_RELEASE);
                slot->win_x       = vis.left;
                slot->win_y       = vis.top;
                slot->applied_gen = new_app_gen;
                slot->win_state   = new_wstate;
                slot->dirty_w     = 0;
                slot->dirty_h     = 0;
                __atomic_store_n(&slot->seq, s + 2u, __ATOMIC_RELEASE);
                __atomic_add_fetch(&g_hdr->global_frame_seq, 1u, __ATOMIC_RELEASE);
                if (pos_chg) {
                    if (cs->resize_dirty) {
                        cs->last_resize_ms = GetTickCount();
                    }
                    dtelem("WIN_RECT_CHG hwnd=0x%x vis=(%ld,%ld %dx%d) full=(%ld,%ld %ldx%ld) zoomed=%d iconic=%d (pos-only)",
                           cs->hwnd, vis.left, vis.top, vw, vh, full.left, full.top,
                           full.right - full.left, full.bottom - full.top,
                           IsZoomed(hwnd) ? 1 : 0, IsIconic(hwnd) ? 1 : 0);
                }
                cs->last_x = vis.left;
                cs->last_y = vis.top;
            }
        }
        return;
    }

    WgcSizeInt32 csz = {0, 0};
    latest->lpVtbl->get_ContentSize(latest, &csz);
    /* Grow-only FramePool: only recreate if window genuinely exceeds current pool capacity */
    if (csz.Width > cs->pool_w || csz.Height > cs->pool_h) {
        WgcSizeInt32 grow = {
            csz.Width  > cs->pool_w ? ((csz.Width  + 255) & ~255) : cs->pool_w,
            csz.Height > cs->pool_h ? ((csz.Height + 255) & ~255) : cs->pool_h
        };
        cs->pool->lpVtbl->Recreate(cs->pool, g_winrt_dev, WGC_FMT_B8G8R8A8, 2, grow);
        cs->pool_w = grow.Width;
        cs->pool_h = grow.Height;
    }

    IInspectable *surf = NULL;
    if (SUCCEEDED(latest->lpVtbl->get_Surface(latest, &surf)) && surf) {
        IDxgiAccess_L *acc = NULL;
        if (SUCCEEDED(surf->lpVtbl->QueryInterface(surf, &IID_IDirect3DDxgiInterfaceAccess_L, (void **)&acc)) && acc) {
            ID3D11Texture2D *tex = NULL;
            if (SUCCEEDED(acc->lpVtbl->GetInterface(acc, &IID_ID3D11Texture2D_L, (void **)&tex)) && tex) {
                D3D11_TEXTURE2D_DESC desc;
                ID3D11Texture2D_GetDesc(tex, &desc);

                if (!cs->staging || cs->stage_w < (int)desc.Width || cs->stage_h < (int)desc.Height) {
                    if (cs->staging) { ID3D11Texture2D_Release(cs->staging); cs->staging = NULL; }
                    D3D11_TEXTURE2D_DESC sd = desc;
                    sd.Usage = D3D11_USAGE_STAGING;
                    sd.BindFlags = 0;
                    sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
                    sd.MiscFlags = 0;
                    if (SUCCEEDED(ID3D11Device_CreateTexture2D(g_d3d_dev, &sd, NULL, &cs->staging))) {
                        cs->stage_w = (int)desc.Width;
                        cs->stage_h = (int)desc.Height;
                    }
                }

                if (cs->staging) {
                    int cw = csz.Width > 0 ? csz.Width : (int)desc.Width;
                    int ch = csz.Height > 0 ? csz.Height : (int)desc.Height;
                    if (cw > (int)desc.Width) cw = (int)desc.Width;
                    if (ch > (int)desc.Height) ch = (int)desc.Height;
                    D3D11_BOX sbox = { 0, 0, 0, (UINT)cw, (UINT)ch, 1 };
                    ID3D11DeviceContext_CopySubresourceRegion(
                        g_d3d_ctx, (ID3D11Resource *)cs->staging, 0, 0, 0, 0,
                        (ID3D11Resource *)tex, 0, &sbox);
                    D3D11_MAPPED_SUBRESOURCE mapped;
                    if (SUCCEEDED(ID3D11DeviceContext_Map(g_d3d_ctx, (ID3D11Resource *)cs->staging, 0, D3D11_MAP_READ, 0, &mapped))) {
                        int fw = full.right - full.left;
                        int fh = full.bottom - full.top;

                        int ox = 0, oy = 0, out_w = cw, out_h = ch;
                        if (vw > 0 && vh > 0 && cw >= vw && ch >= vh && abs(cw - fw) <= 4 && abs(ch - fh) <= 4) {
                            ox = vis.left - full.left;
                            oy = vis.top - full.top;
                            if (ox < 0) ox = 0;
                            if (oy < 0) oy = 0;
                            if (ox + vw <= cw) out_w = vw;
                            if (oy + vh <= ch) out_h = vh;
                        }
                        const uint8_t *base = (const uint8_t *)mapped.pData +
                                              (size_t)oy * (size_t)mapped.RowPitch + (size_t)ox * 4;

                        if (cs->last_w != out_w || cs->last_h != out_h || cs->last_w == 0) {
                            int ax0 = out_w, ax1 = -1, ay0 = out_h, ay1 = -1;
                            int midx = out_w / 2, midy = out_h / 2;
                            for (int x = 0; x < out_w; x++) {
                                if (base[(size_t)midy * mapped.RowPitch + (size_t)x * 4 + 3]) {
                                    if (x < ax0) ax0 = x;
                                    ax1 = x;
                                }
                            }
                            for (int y = 0; y < out_h; y++) {
                                if (base[(size_t)y * mapped.RowPitch + (size_t)midx * 4 + 3]) {
                                    if (y < ay0) ay0 = y;
                                    ay1 = y;
                                }
                            }
                            dtelem("WGC_GEOM hwnd=0x%x zoomed=%d inset=(%d,%d,%d,%d) csz=(%dx%d) out=(%dx%d) alphaX=[%d..%d] alphaY=[%d..%d]",
                                   cs->hwnd, zoomed, ml, mt, mr, mb, csz.Width, csz.Height, out_w, out_h,
                                   ax0, ax1, ay0, ay1);
                        }

                        publish_frame_to_shm(idx, cs, base, (int)mapped.RowPitch,
                                             out_w, out_h, vis.left, vis.top);
                        ID3D11DeviceContext_Unmap(g_d3d_ctx, (ID3D11Resource *)cs->staging, 0);
                    }
                }
                ID3D11Texture2D_Release(tex);
            }
            acc->lpVtbl->Release(acc);
        }
        surf->lpVtbl->Release(surf);
    }
    close_winrt_obj(latest);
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
    g_dib_w = w; g_dib_h = h;
    return 0;
}

void poll_gdi_slot(int idx, CaptureSlot *cs) {
    DWORD now = GetTickCount();
    if (now - cs->last_gdi_ms < 16) return;
    cs->last_gdi_ms = now;

    HWND hwnd = (HWND)(uintptr_t)cs->hwnd;
    if (!IsWindow(hwnd) || !IsWindowVisible(hwnd) || IsIconic(hwnd)) return;

    RECT vis, full;
    get_visible_rect(hwnd, &vis, &full);
    int fw = full.right - full.left;
    int fh = full.bottom - full.top;
    int vw = vis.right - vis.left;
    int vh = vis.bottom - vis.top;
    if (fw <= 0 || fh <= 0 || vw <= 0 || vh <= 0 || fw > 8192 || fh > 8192) return;

    if (ensure_dib(fw, fh) < 0) return;
    int dib_stride = g_dib_w * 4;
    if (!PrintWindow(hwnd, g_mem_dc, PW_RENDERFULLCONTENT)) {
        if (!PrintWindow(hwnd, g_mem_dc, 0)) return;
    }

    int ox = vis.left - full.left;
    int oy = vis.top - full.top;
    const uint8_t *base = (const uint8_t *)g_dib_bits + (size_t)oy * (size_t)dib_stride + (size_t)ox * 4;
    publish_frame_to_shm(idx, cs, base, dib_stride, vw, vh, vis.left, vis.top);
}
