/* NT-Seamless Unified TSF Text Input Processor (nt-tsf64.dll & nt-tsf32.dll)
 *
 * Pure C COM DLL implementing Windows Text Services Framework (TSF):
 *   - ITfTextInputProcessorEx / ITfTextInputProcessor
 *   - ITfThreadMgrEventSink / ITfTextEditSink / ITfTextLayoutSink / ITfCompositionSink
 *   - ITfDisplayAttributeProvider (inline preedit underline)
 *
 * Bridges Windows apps (Win32, WoW64 32-bit, UWP/WinUI3 AppContainer, Chrome/Electron, Office)
 * to Linux XIM (fcitx5 / IBus / etc.) via nt-shm-agent.exe's Global\NTSeamlessIME shared memory.
 */

#define _WIN32_WINNT 0x0A00
#define COBJMACROS
#define CONST_VTABLE
#define INITGUID
#include <windows.h>
#include <ole2.h>
#include <olectl.h>
#include <msctf.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "shm_video.h"

/* ==================== GUIDs & Missing MinGW TSF Interfaces ==================== */

/* NT-Seamless TSF TIP GUIDs */
DEFINE_GUID(CLSID_NTSeamlessTIP,
    0x9a7c2f10, 0x4e8b, 0x4a31, 0x9d, 0x12, 0x7e, 0x5b, 0x8c, 0x1f, 0x42, 0x01);
DEFINE_GUID(GUID_NTSeamlessProfile,
    0x9a7c2f10, 0x4e8b, 0x4a31, 0x9d, 0x12, 0x7e, 0x5b, 0x8c, 0x1f, 0x42, 0x02);
DEFINE_GUID(GUID_NTSeamlessPreeditAttr,
    0x9a7c2f10, 0x4e8b, 0x4a31, 0x9d, 0x12, 0x7e, 0x5b, 0x8c, 0x1f, 0x42, 0x03);

static const WCHAR kClsidStr[] = L"{9A7C2F10-4E8B-4A31-9D12-7E5B8C1F4201}";
static const WCHAR kTipDesc[]  = L"NT-Seamless Linux IME Bridge";
static const WCHAR kMsgClass[] = L"NTSeamlessTsfMsgWndClass";

/* Standard Windows TSF IIDs & Categories not exposed in older mingw msctf.h */
DEFINE_GUID(IID_ITfTextInputProcessorEx_L,
    0x6e4e2102, 0xf9cd, 0x433d, 0xb4, 0x96, 0x30, 0x3c, 0xe0, 0x3a, 0x65, 0x07);
DEFINE_GUID(IID_ITfTextLayoutSink_L,
    0x2af2d06a, 0xdd5b, 0x4927, 0xa0, 0xb4, 0x54, 0xf1, 0x9c, 0x91, 0xfa, 0xde);
DEFINE_GUID(IID_ITfDisplayAttributeProvider_L,
    0xfee47777, 0x163c, 0x4769, 0x99, 0x6a, 0x6e, 0x9c, 0x50, 0xad, 0x8f, 0x54);

DEFINE_GUID(GUID_TFCAT_TIPCAP_IMMERSIVESUPPORT_L,
    0x13a016df, 0x560b, 0x46cd, 0x94, 0x7a, 0x4c, 0x3a, 0xf1, 0xe0, 0xe3, 0x5d);
DEFINE_GUID(GUID_TFCAT_TIPCAP_SYSTRAYSUPPORT_L,
    0x25504fb4, 0x7bab, 0x4bc1, 0x9c, 0x69, 0xcf, 0x81, 0x89, 0x0f, 0x0e, 0xf5);
DEFINE_GUID(GUID_TFCAT_TIPCAP_UIELEMENTENABLED_L,
    0x49d2f9ce, 0x1f5e, 0x11d7, 0xa6, 0xd3, 0x00, 0x06, 0x5b, 0x84, 0x43, 0x5c);
DEFINE_GUID(GUID_TFCAT_TIPCAP_SECUREMODE_L,
    0x49d2f9cb, 0x1f5e, 0x11d7, 0xa6, 0xd3, 0x00, 0x06, 0x5b, 0x84, 0x43, 0x5c);
DEFINE_GUID(GUID_TFCAT_TIPCAP_COMLESS_L,
    0x364215d9, 0x75bc, 0x11d7, 0xa6, 0xef, 0x00, 0x06, 0x5b, 0x84, 0x43, 0x5c);
DEFINE_GUID(GUID_TFCAT_TIPCAP_INPUTMODECOMPARTMENT_L,
    0xccf05dd7, 0x4a87, 0x11d7, 0xa6, 0xe2, 0x00, 0x06, 0x5b, 0x84, 0x43, 0x5c);

#ifndef TF_TMAE_NOACTIVATETIP
#define TF_TMAE_NOACTIVATETIP 0x00000001
#endif
#ifndef TF_PROFILETYPE_INPUTPROCESSOR
#define TF_PROFILETYPE_INPUTPROCESSOR 0x0001
#endif
#ifndef TF_E_SYNCHRONOUS
#define TF_E_SYNCHRONOUS ((HRESULT)0x80040208L)
#endif
#ifndef TF_INVALID_GUIDATOM
#define TF_INVALID_GUIDATOM ((TfGuidAtom)0)
#endif

typedef enum {
    TF_LC_CREATE_L  = 0,
    TF_LC_CHANGE_L  = 1,
    TF_LC_DESTROY_L = 2
} TfLayoutCode_L;

typedef struct ITfTextInputProcessorEx_L ITfTextInputProcessorEx_L;
typedef struct {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(ITfTextInputProcessorEx_L *This, REFIID riid, void **ppv);
    ULONG   (STDMETHODCALLTYPE *AddRef)(ITfTextInputProcessorEx_L *This);
    ULONG   (STDMETHODCALLTYPE *Release)(ITfTextInputProcessorEx_L *This);
    HRESULT (STDMETHODCALLTYPE *Activate)(ITfTextInputProcessorEx_L *This, ITfThreadMgr *ptim, TfClientId tid);
    HRESULT (STDMETHODCALLTYPE *Deactivate)(ITfTextInputProcessorEx_L *This);
    HRESULT (STDMETHODCALLTYPE *ActivateEx)(ITfTextInputProcessorEx_L *This, ITfThreadMgr *ptim, TfClientId tid, DWORD dwFlags);
} ITfTextInputProcessorEx_LVtbl;
struct ITfTextInputProcessorEx_L { const ITfTextInputProcessorEx_LVtbl *lpVtbl; };

typedef struct ITfTextLayoutSink_L ITfTextLayoutSink_L;
typedef struct {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(ITfTextLayoutSink_L *This, REFIID riid, void **ppv);
    ULONG   (STDMETHODCALLTYPE *AddRef)(ITfTextLayoutSink_L *This);
    ULONG   (STDMETHODCALLTYPE *Release)(ITfTextLayoutSink_L *This);
    HRESULT (STDMETHODCALLTYPE *OnLayoutChange)(ITfTextLayoutSink_L *This, ITfContext *pic, TfLayoutCode_L lcode, ITfContextView *pView);
} ITfTextLayoutSink_LVtbl;
struct ITfTextLayoutSink_L { const ITfTextLayoutSink_LVtbl *lpVtbl; };

typedef struct ITfDisplayAttributeProvider_L ITfDisplayAttributeProvider_L;
typedef struct {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(ITfDisplayAttributeProvider_L *This, REFIID riid, void **ppv);
    ULONG   (STDMETHODCALLTYPE *AddRef)(ITfDisplayAttributeProvider_L *This);
    ULONG   (STDMETHODCALLTYPE *Release)(ITfDisplayAttributeProvider_L *This);
    HRESULT (STDMETHODCALLTYPE *EnumDisplayAttributeInfo)(ITfDisplayAttributeProvider_L *This, IEnumTfDisplayAttributeInfo **ppEnum);
    HRESULT (STDMETHODCALLTYPE *GetDisplayAttributeInfo)(ITfDisplayAttributeProvider_L *This, REFGUID guid, ITfDisplayAttributeInfo **ppInfo);
} ITfDisplayAttributeProvider_LVtbl;
struct ITfDisplayAttributeProvider_L { const ITfDisplayAttributeProvider_LVtbl *lpVtbl; };

/* ==================== Global Module State ==================== */

static HINSTANCE g_hInst = NULL;
static volatile LONG g_dll_refs = 0;

static void dll_addref(void)  { InterlockedIncrement(&g_dll_refs); }
static void dll_release(void) { InterlockedDecrement(&g_dll_refs); }

/* ==================== Shared Memory IPC to nt-shm-agent ==================== */

typedef struct {
    HANDLE         hFile;
    HANDLE         hMap;
    NtLocalImeShm *shm;
} LocalImeLink;

static void local_ime_close(LocalImeLink *lk) {
    if (lk->shm)   { UnmapViewOfFile(lk->shm); lk->shm = NULL; }
    if (lk->hMap)  { CloseHandle(lk->hMap);    lk->hMap = NULL; }
    if (lk->hFile != NULL && lk->hFile != INVALID_HANDLE_VALUE) {
        CloseHandle(lk->hFile);
        lk->hFile = NULL;
    }
}

static NtLocalImeShm *local_ime_ensure(LocalImeLink *lk) {
    if (lk->shm) {
        if (lk->shm->magic == NT_LOCAL_IME_MAGIC && lk->shm->version == NT_LOCAL_IME_VERSION) {
            return lk->shm;
        }
        local_ime_close(lk);
    }

    /* Fast path: Global\NTSeamlessIME (works for desktop + AppContainer with Low-IL/AC ACL) */
    HANDLE hm = OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, NT_LOCAL_IME_MAP_NAME);
    if (!hm) {
        /* Fallback path: file-backed mapping on C:\nt-seamless\ime.shm (works even under strict LPAC) */
        HANDLE hf = CreateFileW(NT_LOCAL_IME_FILE_PATH, GENERIC_READ | GENERIC_WRITE,
                                FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                                OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hf != INVALID_HANDLE_VALUE) {
            hm = CreateFileMappingW(hf, NULL, PAGE_READWRITE, 0, sizeof(NtLocalImeShm), NULL);
            if (hm) {
                lk->hFile = hf;
            } else {
                CloseHandle(hf);
            }
        }
    }
    if (!hm) return NULL;

    NtLocalImeShm *view = (NtLocalImeShm *)MapViewOfFile(hm, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(NtLocalImeShm));
    if (!view) {
        CloseHandle(hm);
        if (lk->hFile) { CloseHandle(lk->hFile); lk->hFile = NULL; }
        return NULL;
    }
    if (view->magic != NT_LOCAL_IME_MAGIC || view->version != NT_LOCAL_IME_VERSION) {
        UnmapViewOfFile(view);
        CloseHandle(hm);
        if (lk->hFile) { CloseHandle(lk->hFile); lk->hFile = NULL; }
        return NULL;
    }
    lk->hMap = hm;
    lk->shm = view;
    return view;
}

/* ==================== Display Attribute Info (Preedit Underline) ==================== */

typedef struct {
    ITfDisplayAttributeInfo iface;
    volatile LONG           refs;
    TF_DISPLAYATTRIBUTE     attr;
} NtDispAttrInfo;

static HRESULT STDMETHODCALLTYPE dai_qi(ITfDisplayAttributeInfo *This, REFIID riid, void **ppv) {
    if (!ppv) return E_INVALIDARG;
    *ppv = NULL;
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_ITfDisplayAttributeInfo)) {
        *ppv = This;
        This->lpVtbl->AddRef(This);
        return S_OK;
    }
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE dai_addref(ITfDisplayAttributeInfo *This) {
    NtDispAttrInfo *self = (NtDispAttrInfo *)This;
    return (ULONG)InterlockedIncrement(&self->refs);
}

static ULONG STDMETHODCALLTYPE dai_release(ITfDisplayAttributeInfo *This) {
    NtDispAttrInfo *self = (NtDispAttrInfo *)This;
    ULONG r = (ULONG)InterlockedDecrement(&self->refs);
    if (r == 0) {
        HeapFree(GetProcessHeap(), 0, self);
        dll_release();
    }
    return r;
}

static HRESULT STDMETHODCALLTYPE dai_get_guid(ITfDisplayAttributeInfo *This, GUID *pguid) {
    (void)This;
    if (!pguid) return E_INVALIDARG;
    *pguid = GUID_NTSeamlessPreeditAttr;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE dai_get_desc(ITfDisplayAttributeInfo *This, BSTR *pbstr) {
    (void)This;
    if (!pbstr) return E_INVALIDARG;
    *pbstr = SysAllocString(L"NT-Seamless Preedit Underline");
    return *pbstr ? S_OK : E_OUTOFMEMORY;
}

static HRESULT STDMETHODCALLTYPE dai_get_attr(ITfDisplayAttributeInfo *This, TF_DISPLAYATTRIBUTE *pda) {
    NtDispAttrInfo *self = (NtDispAttrInfo *)This;
    if (!pda) return E_INVALIDARG;
    *pda = self->attr;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE dai_set_attr(ITfDisplayAttributeInfo *This, const TF_DISPLAYATTRIBUTE *pda) {
    NtDispAttrInfo *self = (NtDispAttrInfo *)This;
    if (!pda) return E_INVALIDARG;
    self->attr = *pda;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE dai_reset(ITfDisplayAttributeInfo *This) {
    NtDispAttrInfo *self = (NtDispAttrInfo *)This;
    ZeroMemory(&self->attr, sizeof(self->attr));
    self->attr.crText.type = TF_CT_NONE;
    self->attr.crBk.type   = TF_CT_NONE;
    self->attr.lsStyle     = TF_LS_DOT;
    self->attr.fBoldLine   = FALSE;
    self->attr.crLine.type = TF_CT_NONE;
    self->attr.bAttr       = TF_ATTR_INPUT;
    return S_OK;
}

static const ITfDisplayAttributeInfoVtbl g_dai_vtbl = {
    dai_qi, dai_addref, dai_release,
    dai_get_guid, dai_get_desc, dai_get_attr, dai_set_attr, dai_reset
};

static ITfDisplayAttributeInfo *create_preedit_attr_info(void) {
    NtDispAttrInfo *obj = (NtDispAttrInfo *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*obj));
    if (!obj) return NULL;
    obj->iface.lpVtbl = &g_dai_vtbl;
    obj->refs = 1;
    dai_reset(&obj->iface);
    dll_addref();
    return &obj->iface;
}

typedef struct {
    IEnumTfDisplayAttributeInfo iface;
    volatile LONG               refs;
    int                         index;
} NtDispAttrEnum;

static HRESULT STDMETHODCALLTYPE dae_qi(IEnumTfDisplayAttributeInfo *This, REFIID riid, void **ppv) {
    if (!ppv) return E_INVALIDARG;
    *ppv = NULL;
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IEnumTfDisplayAttributeInfo)) {
        *ppv = This;
        This->lpVtbl->AddRef(This);
        return S_OK;
    }
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE dae_addref(IEnumTfDisplayAttributeInfo *This) {
    return (ULONG)InterlockedIncrement(&((NtDispAttrEnum *)This)->refs);
}

static ULONG STDMETHODCALLTYPE dae_release(IEnumTfDisplayAttributeInfo *This) {
    NtDispAttrEnum *self = (NtDispAttrEnum *)This;
    ULONG r = (ULONG)InterlockedDecrement(&self->refs);
    if (r == 0) {
        HeapFree(GetProcessHeap(), 0, self);
        dll_release();
    }
    return r;
}

static const IEnumTfDisplayAttributeInfoVtbl g_dae_vtbl;

static HRESULT STDMETHODCALLTYPE dae_clone(IEnumTfDisplayAttributeInfo *This, IEnumTfDisplayAttributeInfo **ppEnum) {
    if (!ppEnum) return E_INVALIDARG;
    NtDispAttrEnum *src = (NtDispAttrEnum *)This;
    NtDispAttrEnum *dst = (NtDispAttrEnum *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*dst));
    if (!dst) { *ppEnum = NULL; return E_OUTOFMEMORY; }
    dst->iface.lpVtbl = &g_dae_vtbl;
    dst->refs = 1;
    dst->index = src->index;
    dll_addref();
    *ppEnum = &dst->iface;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE dae_next(IEnumTfDisplayAttributeInfo *This, ULONG ulCount,
                                          ITfDisplayAttributeInfo **rgInfo, ULONG *pcFetched) {
    NtDispAttrEnum *self = (NtDispAttrEnum *)This;
    ULONG fetched = 0;
    if (!rgInfo) return E_INVALIDARG;
    while (fetched < ulCount && self->index == 0) {
        rgInfo[fetched] = create_preedit_attr_info();
        if (!rgInfo[fetched]) return E_OUTOFMEMORY;
        fetched++;
        self->index++;
    }
    if (pcFetched) *pcFetched = fetched;
    return (fetched == ulCount) ? S_OK : S_FALSE;
}

static HRESULT STDMETHODCALLTYPE dae_reset(IEnumTfDisplayAttributeInfo *This) {
    ((NtDispAttrEnum *)This)->index = 0;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE dae_skip(IEnumTfDisplayAttributeInfo *This, ULONG ulCount) {
    NtDispAttrEnum *self = (NtDispAttrEnum *)This;
    if (ulCount == 0) return S_OK;
    if (self->index == 0) { self->index = 1; return ulCount == 1 ? S_OK : S_FALSE; }
    return S_FALSE;
}

static const IEnumTfDisplayAttributeInfoVtbl g_dae_vtbl = {
    dae_qi, dae_addref, dae_release, dae_clone, dae_next, dae_reset, dae_skip
};

/* ==================== Main TSF Text Input Processor Object ==================== */

typedef struct {
    ITfTextInputProcessorEx_L     tip_ex;
    ITfThreadMgrEventSink         tm_sink;
    ITfTextEditSink               edit_sink;
    ITfTextLayoutSink_L           layout_sink;
    ITfCompositionSink            comp_sink;
    ITfDisplayAttributeProvider_L disp_prov;

    volatile LONG                 refs;
    ITfThreadMgr                 *tm;
    TfClientId                    client_id;
    DWORD                         tm_sink_cookie;

    ITfContext                   *ctx;
    DWORD                         edit_sink_cookie;
    DWORD                         layout_sink_cookie;
    ITfComposition               *comp;
    TfGuidAtom                    preedit_atom;

    HWND                          msg_hwnd;
    LocalImeLink                  ipc;
    int                           in_edit_session;
} NtTsfTip;

#define TIP_FROM(iface_ptr, member) \
    ((NtTsfTip *)((uint8_t *)(iface_ptr) - offsetof(NtTsfTip, member)))

static void publish_caret_rect(NtTsfTip *tip, ITfContext *ctx, TfEditCookie ec, ITfRange *range_opt) {
    NtLocalImeShm *shm = local_ime_ensure(&tip->ipc);
    if (!shm || !ctx) return;

    ITfContextView *view = NULL;
    if (FAILED(ctx->lpVtbl->GetActiveView(ctx, &view)) || !view) return;

    HWND hwnd = NULL;
    view->lpVtbl->GetWnd(view, &hwnd);
    if (!hwnd) hwnd = GetFocus();
    HWND top = hwnd ? GetAncestor(hwnd, GA_ROOT) : NULL;

    ITfRange *r = range_opt;
    if (r) {
        r->lpVtbl->AddRef(r);
    } else {
        TF_SELECTION sel;
        ULONG fetched = 0;
        ZeroMemory(&sel, sizeof(sel));
        if (SUCCEEDED(ctx->lpVtbl->GetSelection(ctx, ec, TF_DEFAULT_SELECTION, 1, &sel, &fetched)) &&
            fetched > 0 && sel.range) {
            r = sel.range;
        }
    }

    RECT rc;
    ZeroMemory(&rc, sizeof(rc));
    WINBOOL clipped = FALSE;
    int valid = 0;

    /* 1. Prefer real OS-drawn Win32 caret (exact blinking '|' bar in Edit/RichEdit/Paint/Explorer/Notepad).
     *    Custom-caret apps (Chrome/Electron/WinUI3/Office) have gti.hwndCaret == NULL and use GetTextExt below. */
    GUITHREADINFO gti;
    ZeroMemory(&gti, sizeof(gti));
    gti.cbSize = sizeof(gti);
    if (GetGUIThreadInfo(GetCurrentThreadId(), &gti) && gti.hwndCaret &&
        gti.rcCaret.bottom > gti.rcCaret.top) {
        POINT tl = { gti.rcCaret.left, gti.rcCaret.top };
        POINT br = { gti.rcCaret.right, gti.rcCaret.bottom };
        if (ClientToScreen(gti.hwndCaret, &tl) && ClientToScreen(gti.hwndCaret, &br)) {
            rc.left = tl.x;
            rc.top = tl.y;
            rc.right = (br.x > tl.x) ? br.x : (tl.x + 2);
            rc.bottom = (br.y > tl.y) ? br.y : (tl.y + 20);
            valid = 1;
        }
    }

    /* 2. For modern custom-caret apps (WinUI3/UWP/Chrome/Edge/Electron/Office): use TSF GetTextExt() */
    if (!valid && r) {
        if (SUCCEEDED(view->lpVtbl->GetTextExt(view, ec, r, &rc, &clipped)) && !clipped) {
            RECT wr;
            ZeroMemory(&wr, sizeof(wr));
            if (top) GetWindowRect(top, &wr);
            int is_zero = (rc.left == 0 && rc.top == 0 && rc.right == 0 && rc.bottom == 0);
            int is_br_sentinel = (top && wr.right > wr.left && wr.bottom > wr.top &&
                                  rc.left >= wr.right - 2 && rc.top >= wr.bottom - 2);
            if (!is_zero && !is_br_sentinel) {
                valid = 1;
            }
        }
    }
    if (r) r->lpVtbl->Release(r);

    view->lpVtbl->Release(view);

    shm->active_pid  = GetCurrentProcessId();
    shm->active_tid  = GetCurrentThreadId();
    shm->msg_hwnd    = (uint64_t)(uintptr_t)tip->msg_hwnd;
    shm->focus_hwnd  = (uint32_t)(uintptr_t)(top ? top : hwnd);
    shm->tsf_active  = 1u;
    if (valid) {
        shm->caret_x     = rc.left;
        shm->caret_y     = rc.top;
        shm->caret_w     = rc.right - rc.left;
        shm->caret_h     = (rc.bottom - rc.top > 0) ? (rc.bottom - rc.top) : 20;
        shm->caret_valid = 1u;
    } else {
        shm->caret_valid = 0u;
    }
    InterlockedIncrement((volatile LONG *)&shm->caret_seq);
}

static void apply_preedit_attr(NtTsfTip *tip, ITfContext *ctx, TfEditCookie ec, ITfRange *range, int clear_only) {
    if (!ctx || !range) return;
    ITfProperty *prop = NULL;
    if (FAILED(ctx->lpVtbl->GetProperty(ctx, &GUID_PROP_ATTRIBUTE, &prop)) || !prop) return;
    if (clear_only || tip->preedit_atom == TF_INVALID_GUIDATOM) {
        prop->lpVtbl->Clear(prop, ec, range);
    } else {
        VARIANT var;
        VariantInit(&var);
        var.vt = VT_I4;
        var.lVal = (LONG)tip->preedit_atom;
        prop->lpVtbl->SetValue(prop, ec, range, &var);
    }
    prop->lpVtbl->Release(prop);
}

/* ==================== Edit Session Object ==================== */

enum {
    ES_OP_QUERY_CARET = 1,
    ES_OP_IME_CMD     = 2
};

typedef struct {
    ITfEditSession iface;
    volatile LONG  refs;
    NtTsfTip      *tip;
    ITfContext    *ctx;
    int            op;
    NtShmImeCmd    cmd;
} NtEditSession;

static HRESULT STDMETHODCALLTYPE es_qi(ITfEditSession *This, REFIID riid, void **ppv) {
    if (!ppv) return E_INVALIDARG;
    *ppv = NULL;
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_ITfEditSession)) {
        *ppv = This;
        This->lpVtbl->AddRef(This);
        return S_OK;
    }
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE es_addref(ITfEditSession *This) {
    return (ULONG)InterlockedIncrement(&((NtEditSession *)This)->refs);
}

static ULONG STDMETHODCALLTYPE es_release(ITfEditSession *This) {
    NtEditSession *self = (NtEditSession *)This;
    ULONG r = (ULONG)InterlockedDecrement(&self->refs);
    if (r == 0) {
        if (self->ctx) self->ctx->lpVtbl->Release(self->ctx);
        if (self->tip) self->tip->tip_ex.lpVtbl->Release(&self->tip->tip_ex);
        HeapFree(GetProcessHeap(), 0, self);
    }
    return r;
}

static HRESULT STDMETHODCALLTYPE es_do_edit(ITfEditSession *This, TfEditCookie ec) {
    NtEditSession *es = (NtEditSession *)This;
    NtTsfTip *tip = es->tip;
    ITfContext *ctx = es->ctx;
    if (!tip || !ctx) return S_OK;

    if (es->op == ES_OP_QUERY_CARET) {
        ITfRange *r = NULL;
        if (tip->comp) tip->comp->lpVtbl->GetRange(tip->comp, &r);
        publish_caret_rect(tip, ctx, ec, r);
        if (r) r->lpVtbl->Release(r);
        return S_OK;
    }

    tip->in_edit_session = 1;
    NtLocalImeShm *shm = local_ime_ensure(&tip->ipc);
    const NtShmImeCmd *c = &es->cmd;
    LONG len = (LONG)(c->len <= NT_IME_MAX_CHARS ? c->len : NT_IME_MAX_CHARS);
    LONG caret = (LONG)(c->caret <= (uint32_t)len ? c->caret : (uint32_t)len);
    int handled = 0;

    if (c->kind == NT_IME_CMD_CANCEL) {
        if (tip->comp) {
            ITfRange *r = NULL;
            if (SUCCEEDED(tip->comp->lpVtbl->GetRange(tip->comp, &r)) && r) {
                apply_preedit_attr(tip, ctx, ec, r, 1);
                r->lpVtbl->SetText(r, ec, 0, L"", 0);
                r->lpVtbl->Collapse(r, ec, TF_ANCHOR_END);
                TF_SELECTION sel;
                sel.range = r;
                sel.style.ase = TF_AE_NONE;
                sel.style.fInterimChar = FALSE;
                ctx->lpVtbl->SetSelection(ctx, ec, 1, &sel);
                r->lpVtbl->Release(r);
            }
            tip->comp->lpVtbl->EndComposition(tip->comp, ec);
            tip->comp->lpVtbl->Release(tip->comp);
            tip->comp = NULL;
        }
        publish_caret_rect(tip, ctx, ec, NULL);
        handled = 1;
    } else if (c->kind == NT_IME_CMD_PREEDIT) {
        if (len == 0) {
            /* Empty preedit -> clear & end composition */
            if (tip->comp) {
                ITfRange *r = NULL;
                if (SUCCEEDED(tip->comp->lpVtbl->GetRange(tip->comp, &r)) && r) {
                    apply_preedit_attr(tip, ctx, ec, r, 1);
                    r->lpVtbl->SetText(r, ec, 0, L"", 0);
                    r->lpVtbl->Release(r);
                }
                tip->comp->lpVtbl->EndComposition(tip->comp, ec);
                tip->comp->lpVtbl->Release(tip->comp);
                tip->comp = NULL;
            }
            publish_caret_rect(tip, ctx, ec, NULL);
            handled = 1;
        } else {
            ITfRange *comp_range = NULL;
            if (!tip->comp) {
                ITfInsertAtSelection *ias = NULL;
                ITfContextComposition *cc = NULL;
                if (SUCCEEDED(ctx->lpVtbl->QueryInterface(ctx, &IID_ITfInsertAtSelection, (void **)&ias)) && ias &&
                    SUCCEEDED(ctx->lpVtbl->QueryInterface(ctx, &IID_ITfContextComposition, (void **)&cc)) && cc) {
                    ITfRange *ins = NULL;
                    if (SUCCEEDED(ias->lpVtbl->InsertTextAtSelection(ias, ec, TF_IAS_QUERYONLY, NULL, 0, &ins)) && ins) {
                        if (SUCCEEDED(cc->lpVtbl->StartComposition(cc, ec, ins, &tip->comp_sink, &tip->comp)) && tip->comp) {
                            tip->comp->lpVtbl->GetRange(tip->comp, &comp_range);
                        }
                        ins->lpVtbl->Release(ins);
                    }
                }
                if (cc)  cc->lpVtbl->Release(cc);
                if (ias) ias->lpVtbl->Release(ias);
            } else {
                tip->comp->lpVtbl->GetRange(tip->comp, &comp_range);
            }

            if (comp_range) {
                if (SUCCEEDED(comp_range->lpVtbl->SetText(comp_range, ec, 0, (const WCHAR *)c->text, len))) {
                    apply_preedit_attr(tip, ctx, ec, comp_range, 0);
                    ITfRange *caret_r = NULL;
                    if (SUCCEEDED(comp_range->lpVtbl->Clone(comp_range, &caret_r)) && caret_r) {
                        caret_r->lpVtbl->Collapse(caret_r, ec, TF_ANCHOR_START);
                        if (caret > 0) {
                            LONG shifted = 0;
                            caret_r->lpVtbl->ShiftStart(caret_r, ec, caret, &shifted, NULL);
                            caret_r->lpVtbl->Collapse(caret_r, ec, TF_ANCHOR_START);
                        }
                        TF_SELECTION sel;
                        sel.range = caret_r;
                        sel.style.ase = TF_AE_NONE;
                        sel.style.fInterimChar = FALSE;
                        ctx->lpVtbl->SetSelection(ctx, ec, 1, &sel);
                        publish_caret_rect(tip, ctx, ec, comp_range);
                        caret_r->lpVtbl->Release(caret_r);
                    } else {
                        publish_caret_rect(tip, ctx, ec, comp_range);
                    }
                    handled = 1;
                }
                comp_range->lpVtbl->Release(comp_range);
            }
        }
    } else if (c->kind == NT_IME_CMD_COMMIT) {
        if (tip->comp) {
            ITfRange *r = NULL;
            if (SUCCEEDED(tip->comp->lpVtbl->GetRange(tip->comp, &r)) && r) {
                apply_preedit_attr(tip, ctx, ec, r, 1);
                if (SUCCEEDED(r->lpVtbl->SetText(r, ec, 0, (const WCHAR *)c->text, len))) {
                    r->lpVtbl->Collapse(r, ec, TF_ANCHOR_END);
                    TF_SELECTION sel;
                    sel.range = r;
                    sel.style.ase = TF_AE_NONE;
                    sel.style.fInterimChar = FALSE;
                    ctx->lpVtbl->SetSelection(ctx, ec, 1, &sel);
                    handled = 1;
                }
                r->lpVtbl->Release(r);
            }
            tip->comp->lpVtbl->EndComposition(tip->comp, ec);
            tip->comp->lpVtbl->Release(tip->comp);
            tip->comp = NULL;
        } else if (len > 0) {
            ITfInsertAtSelection *ias = NULL;
            if (SUCCEEDED(ctx->lpVtbl->QueryInterface(ctx, &IID_ITfInsertAtSelection, (void **)&ias)) && ias) {
                ITfRange *ins = NULL;
                if (SUCCEEDED(ias->lpVtbl->InsertTextAtSelection(ias, ec, 0, (const WCHAR *)c->text, len, &ins))) {
                    if (ins) {
                        ins->lpVtbl->Collapse(ins, ec, TF_ANCHOR_END);
                        TF_SELECTION sel;
                        sel.range = ins;
                        sel.style.ase = TF_AE_NONE;
                        sel.style.fInterimChar = FALSE;
                        ctx->lpVtbl->SetSelection(ctx, ec, 1, &sel);
                        ins->lpVtbl->Release(ins);
                    }
                    handled = 1;
                }
                ias->lpVtbl->Release(ias);
            }
        } else {
            handled = 1;
        }
        publish_caret_rect(tip, ctx, ec, NULL);
    }

    if (handled && shm && c->seq != 0) {
        InterlockedExchange((volatile LONG *)&shm->tsf_ack_seq, (LONG)c->seq);
    }
    tip->in_edit_session = 0;
    return S_OK;
}

static const ITfEditSessionVtbl g_es_vtbl = {
    es_qi, es_addref, es_release, es_do_edit
};

static void request_edit(NtTsfTip *tip, int op, const NtShmImeCmd *cmd_opt) {
    if (!tip || !tip->ctx) return;
    NtEditSession *es = (NtEditSession *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*es));
    if (!es) return;
    es->iface.lpVtbl = &g_es_vtbl;
    es->refs = 1;
    es->tip = tip;
    tip->tip_ex.lpVtbl->AddRef(&tip->tip_ex);
    es->ctx = tip->ctx;
    es->ctx->lpVtbl->AddRef(es->ctx);
    es->op = op;
    if (cmd_opt) es->cmd = *cmd_opt;

    DWORD flags = (op == ES_OP_QUERY_CARET)
        ? (TF_ES_ASYNCDONTCARE | TF_ES_READ)
        : (TF_ES_SYNC | TF_ES_READWRITE);
    HRESULT hrSession = E_FAIL;
    HRESULT hr = tip->ctx->lpVtbl->RequestEditSession(tip->ctx, tip->client_id, &es->iface, flags, &hrSession);
    if ((hr == TF_E_SYNCHRONOUS || hrSession == TF_E_SYNCHRONOUS) && op == ES_OP_IME_CMD) {
        tip->ctx->lpVtbl->RequestEditSession(tip->ctx, tip->client_id, &es->iface,
                                             TF_ES_ASYNC | TF_ES_READWRITE, &hrSession);
    }
    es->iface.lpVtbl->Release(&es->iface);
}

/* ==================== Context Sink Management ==================== */

static void detach_context(NtTsfTip *tip) {
    if (tip->comp) {
        tip->comp->lpVtbl->Release(tip->comp);
        tip->comp = NULL;
    }
    if (tip->ctx) {
        ITfSource *src = NULL;
        if (SUCCEEDED(tip->ctx->lpVtbl->QueryInterface(tip->ctx, &IID_ITfSource, (void **)&src)) && src) {
            if (tip->edit_sink_cookie != TF_INVALID_COOKIE) {
                src->lpVtbl->UnadviseSink(src, tip->edit_sink_cookie);
            }
            if (tip->layout_sink_cookie != TF_INVALID_COOKIE) {
                src->lpVtbl->UnadviseSink(src, tip->layout_sink_cookie);
            }
            src->lpVtbl->Release(src);
        }
        tip->edit_sink_cookie = TF_INVALID_COOKIE;
        tip->layout_sink_cookie = TF_INVALID_COOKIE;
        tip->ctx->lpVtbl->Release(tip->ctx);
        tip->ctx = NULL;
    }
}

static void attach_doc_mgr(NtTsfTip *tip, ITfDocumentMgr *pdim) {
    detach_context(tip);
    NtLocalImeShm *shm = local_ime_ensure(&tip->ipc);

    if (!pdim) {
        if (shm && shm->active_pid == GetCurrentProcessId() && shm->active_tid == GetCurrentThreadId()) {
            shm->tsf_active = 0u;
            shm->caret_valid = 0u;
            InterlockedIncrement((volatile LONG *)&shm->caret_seq);
        }
        return;
    }

    ITfContext *ctx = NULL;
    if (SUCCEEDED(pdim->lpVtbl->GetTop(pdim, &ctx)) && ctx) {
        tip->ctx = ctx; /* takes ownership of ref */
        ITfSource *src = NULL;
        if (SUCCEEDED(ctx->lpVtbl->QueryInterface(ctx, &IID_ITfSource, (void **)&src)) && src) {
            src->lpVtbl->AdviseSink(src, &IID_ITfTextEditSink, (IUnknown *)&tip->edit_sink, &tip->edit_sink_cookie);
            src->lpVtbl->AdviseSink(src, &IID_ITfTextLayoutSink_L, (IUnknown *)&tip->layout_sink, &tip->layout_sink_cookie);
            src->lpVtbl->Release(src);
        }
        if (shm) {
            shm->active_pid = GetCurrentProcessId();
            shm->active_tid = GetCurrentThreadId();
            shm->msg_hwnd   = (uint64_t)(uintptr_t)tip->msg_hwnd;
            shm->tsf_active = 1u;
            InterlockedIncrement((volatile LONG *)&shm->caret_seq);
        }
        request_edit(tip, ES_OP_QUERY_CARET, NULL);
    } else if (shm && shm->active_pid == GetCurrentProcessId() && shm->active_tid == GetCurrentThreadId()) {
        shm->tsf_active = 0u;
        shm->caret_valid = 0u;
        InterlockedIncrement((volatile LONG *)&shm->caret_seq);
    }
}

/* ==================== Hidden UI-Thread Message Window ==================== */

static LRESULT CALLBACK msg_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        CREATESTRUCTW *cs = (CREATESTRUCTW *)lp;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
        return TRUE;
    }
    NtTsfTip *tip = (NtTsfTip *)(uintptr_t)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (msg == WM_NT_IME_CMD && tip) {
        NtLocalImeShm *shm = local_ime_ensure(&tip->ipc);
        if (shm && tip->ctx) {
            for (int n = 0; n < (int)NT_IME_RING_SZ; n++) {
                uint32_t r = shm->cmd_read_idx;
                uint32_t w = shm->cmd_write_idx;
                if (r == w) break;
                NtShmImeCmd cmd = shm->cmd_ring[r & (NT_IME_RING_SZ - 1u)];
                InterlockedExchange((volatile LONG *)&shm->cmd_read_idx, (LONG)(r + 1u));
                request_edit(tip, ES_OP_IME_CMD, &cmd);
            }
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static HWND create_msg_window(NtTsfTip *tip) {
    WNDCLASSEXW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = msg_wnd_proc;
    wc.hInstance = g_hInst;
    wc.lpszClassName = kMsgClass;
    RegisterClassExW(&wc);
    return CreateWindowExW(0, kMsgClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, g_hInst, tip);
}

/* ==================== NtTsfTip Unified IUnknown ==================== */

static HRESULT tip_qi_common(NtTsfTip *tip, REFIID riid, void **ppv) {
    if (!ppv) return E_INVALIDARG;
    *ppv = NULL;
    if (IsEqualIID(riid, &IID_IUnknown) ||
        IsEqualIID(riid, &IID_ITfTextInputProcessor) ||
        IsEqualIID(riid, &IID_ITfTextInputProcessorEx_L)) {
        *ppv = &tip->tip_ex;
    } else if (IsEqualIID(riid, &IID_ITfThreadMgrEventSink)) {
        *ppv = &tip->tm_sink;
    } else if (IsEqualIID(riid, &IID_ITfTextEditSink)) {
        *ppv = &tip->edit_sink;
    } else if (IsEqualIID(riid, &IID_ITfTextLayoutSink_L)) {
        *ppv = &tip->layout_sink;
    } else if (IsEqualIID(riid, &IID_ITfCompositionSink)) {
        *ppv = &tip->comp_sink;
    } else if (IsEqualIID(riid, &IID_ITfDisplayAttributeProvider_L)) {
        *ppv = &tip->disp_prov;
    } else {
        return E_NOINTERFACE;
    }
    InterlockedIncrement(&tip->refs);
    return S_OK;
}

static ULONG tip_addref_common(NtTsfTip *tip) {
    return (ULONG)InterlockedIncrement(&tip->refs);
}

static ULONG tip_release_common(NtTsfTip *tip) {
    ULONG r = (ULONG)InterlockedDecrement(&tip->refs);
    if (r == 0) {
        detach_context(tip);
        if (tip->msg_hwnd) { DestroyWindow(tip->msg_hwnd); tip->msg_hwnd = NULL; }
        local_ime_close(&tip->ipc);
        HeapFree(GetProcessHeap(), 0, tip);
        dll_release();
    }
    return r;
}

/* --- ITfTextInputProcessorEx --- */
static HRESULT STDMETHODCALLTYPE tip_qi(ITfTextInputProcessorEx_L *T, REFIID r, void **p) {
    return tip_qi_common(TIP_FROM(T, tip_ex), r, p);
}
static ULONG STDMETHODCALLTYPE tip_addref(ITfTextInputProcessorEx_L *T) {
    return tip_addref_common(TIP_FROM(T, tip_ex));
}
static ULONG STDMETHODCALLTYPE tip_release(ITfTextInputProcessorEx_L *T) {
    return tip_release_common(TIP_FROM(T, tip_ex));
}

static HRESULT STDMETHODCALLTYPE tip_activate_ex(ITfTextInputProcessorEx_L *T, ITfThreadMgr *ptim,
                                                 TfClientId tid, DWORD dwFlags) {
    (void)dwFlags;
    NtTsfTip *tip = TIP_FROM(T, tip_ex);
    if (!ptim) return E_INVALIDARG;

    tip->tm = ptim;
    tip->tm->lpVtbl->AddRef(tip->tm);
    tip->client_id = tid;
    tip->tm_sink_cookie = TF_INVALID_COOKIE;
    tip->edit_sink_cookie = TF_INVALID_COOKIE;
    tip->layout_sink_cookie = TF_INVALID_COOKIE;
    tip->preedit_atom = TF_INVALID_GUIDATOM;

    ITfCategoryMgr *cat = NULL;
    if (SUCCEEDED(CoCreateInstance(&CLSID_TF_CategoryMgr, NULL, CLSCTX_INPROC_SERVER,
                                   &IID_ITfCategoryMgr, (void **)&cat)) && cat) {
        cat->lpVtbl->RegisterGUID(cat, &GUID_NTSeamlessPreeditAttr, &tip->preedit_atom);
        cat->lpVtbl->Release(cat);
    }

    tip->msg_hwnd = create_msg_window(tip);
    local_ime_ensure(&tip->ipc);

    ITfSource *src = NULL;
    if (SUCCEEDED(tip->tm->lpVtbl->QueryInterface(tip->tm, &IID_ITfSource, (void **)&src)) && src) {
        src->lpVtbl->AdviseSink(src, &IID_ITfThreadMgrEventSink, (IUnknown *)&tip->tm_sink, &tip->tm_sink_cookie);
        src->lpVtbl->Release(src);
    }

    ITfDocumentMgr *pdim = NULL;
    if (SUCCEEDED(tip->tm->lpVtbl->GetFocus(tip->tm, &pdim)) && pdim) {
        attach_doc_mgr(tip, pdim);
        pdim->lpVtbl->Release(pdim);
    }
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE tip_activate(ITfTextInputProcessorEx_L *T, ITfThreadMgr *ptim, TfClientId tid) {
    return tip_activate_ex(T, ptim, tid, 0);
}

static HRESULT STDMETHODCALLTYPE tip_deactivate(ITfTextInputProcessorEx_L *T) {
    NtTsfTip *tip = TIP_FROM(T, tip_ex);
    detach_context(tip);

    NtLocalImeShm *shm = tip->ipc.shm;
    if (shm && shm->active_pid == GetCurrentProcessId() && shm->active_tid == GetCurrentThreadId()) {
        shm->tsf_active = 0u;
        shm->caret_valid = 0u;
        shm->msg_hwnd = 0;
        InterlockedIncrement((volatile LONG *)&shm->caret_seq);
    }

    if (tip->tm) {
        if (tip->tm_sink_cookie != TF_INVALID_COOKIE) {
            ITfSource *src = NULL;
            if (SUCCEEDED(tip->tm->lpVtbl->QueryInterface(tip->tm, &IID_ITfSource, (void **)&src)) && src) {
                src->lpVtbl->UnadviseSink(src, tip->tm_sink_cookie);
                src->lpVtbl->Release(src);
            }
            tip->tm_sink_cookie = TF_INVALID_COOKIE;
        }
        tip->tm->lpVtbl->Release(tip->tm);
        tip->tm = NULL;
    }

    if (tip->msg_hwnd) {
        DestroyWindow(tip->msg_hwnd);
        tip->msg_hwnd = NULL;
    }
    local_ime_close(&tip->ipc);
    return S_OK;
}

static const ITfTextInputProcessorEx_LVtbl g_tip_ex_vtbl = {
    tip_qi, tip_addref, tip_release, tip_activate, tip_deactivate, tip_activate_ex
};

/* --- ITfThreadMgrEventSink --- */
static HRESULT STDMETHODCALLTYPE tms_qi(ITfThreadMgrEventSink *T, REFIID r, void **p) {
    return tip_qi_common(TIP_FROM(T, tm_sink), r, p);
}
static ULONG STDMETHODCALLTYPE tms_addref(ITfThreadMgrEventSink *T) {
    return tip_addref_common(TIP_FROM(T, tm_sink));
}
static ULONG STDMETHODCALLTYPE tms_release(ITfThreadMgrEventSink *T) {
    return tip_release_common(TIP_FROM(T, tm_sink));
}
static HRESULT STDMETHODCALLTYPE tms_on_init(ITfThreadMgrEventSink *T, ITfDocumentMgr *pdim) {
    (void)T; (void)pdim; return S_OK;
}
static HRESULT STDMETHODCALLTYPE tms_on_uninit(ITfThreadMgrEventSink *T, ITfDocumentMgr *pdim) {
    (void)T; (void)pdim; return S_OK;
}
static HRESULT STDMETHODCALLTYPE tms_on_set_focus(ITfThreadMgrEventSink *T, ITfDocumentMgr *pdimFocus,
                                                  ITfDocumentMgr *pdimPrev) {
    (void)pdimPrev;
    attach_doc_mgr(TIP_FROM(T, tm_sink), pdimFocus);
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE tms_on_push_ctx(ITfThreadMgrEventSink *T, ITfContext *pic) {
    (void)pic;
    NtTsfTip *tip = TIP_FROM(T, tm_sink);
    if (tip->tm) {
        ITfDocumentMgr *pdim = NULL;
        if (SUCCEEDED(tip->tm->lpVtbl->GetFocus(tip->tm, &pdim)) && pdim) {
            attach_doc_mgr(tip, pdim);
            pdim->lpVtbl->Release(pdim);
        }
    }
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE tms_on_pop_ctx(ITfThreadMgrEventSink *T, ITfContext *pic) {
    return tms_on_push_ctx(T, pic);
}
static const ITfThreadMgrEventSinkVtbl g_tm_sink_vtbl = {
    tms_qi, tms_addref, tms_release,
    tms_on_init, tms_on_uninit, tms_on_set_focus, tms_on_push_ctx, tms_on_pop_ctx
};

/* --- ITfTextEditSink --- */
static HRESULT STDMETHODCALLTYPE tes_qi(ITfTextEditSink *T, REFIID r, void **p) {
    return tip_qi_common(TIP_FROM(T, edit_sink), r, p);
}
static ULONG STDMETHODCALLTYPE tes_addref(ITfTextEditSink *T) {
    return tip_addref_common(TIP_FROM(T, edit_sink));
}
static ULONG STDMETHODCALLTYPE tes_release(ITfTextEditSink *T) {
    return tip_release_common(TIP_FROM(T, edit_sink));
}
static HRESULT STDMETHODCALLTYPE tes_on_end_edit(ITfTextEditSink *T, ITfContext *pic,
                                                 TfEditCookie ecReadOnly, ITfEditRecord *pRec) {
    (void)pRec;
    NtTsfTip *tip = TIP_FROM(T, edit_sink);
    if (!tip->in_edit_session && pic) {
        publish_caret_rect(tip, pic, ecReadOnly, NULL);
    }
    return S_OK;
}
static const ITfTextEditSinkVtbl g_edit_sink_vtbl = {
    tes_qi, tes_addref, tes_release, tes_on_end_edit
};

/* --- ITfTextLayoutSink --- */
static HRESULT STDMETHODCALLTYPE tls_qi(ITfTextLayoutSink_L *T, REFIID r, void **p) {
    return tip_qi_common(TIP_FROM(T, layout_sink), r, p);
}
static ULONG STDMETHODCALLTYPE tls_addref(ITfTextLayoutSink_L *T) {
    return tip_addref_common(TIP_FROM(T, layout_sink));
}
static ULONG STDMETHODCALLTYPE tls_release(ITfTextLayoutSink_L *T) {
    return tip_release_common(TIP_FROM(T, layout_sink));
}
static HRESULT STDMETHODCALLTYPE tls_on_layout(ITfTextLayoutSink_L *T, ITfContext *pic,
                                               TfLayoutCode_L lcode, ITfContextView *pView) {
    (void)pView;
    NtTsfTip *tip = TIP_FROM(T, layout_sink);
    if (lcode == TF_LC_CHANGE_L && pic && pic == tip->ctx && !tip->in_edit_session) {
        request_edit(tip, ES_OP_QUERY_CARET, NULL);
    }
    return S_OK;
}
static const ITfTextLayoutSink_LVtbl g_layout_sink_vtbl = {
    tls_qi, tls_addref, tls_release, tls_on_layout
};

/* --- ITfCompositionSink --- */
static HRESULT STDMETHODCALLTYPE cs_qi(ITfCompositionSink *T, REFIID r, void **p) {
    return tip_qi_common(TIP_FROM(T, comp_sink), r, p);
}
static ULONG STDMETHODCALLTYPE cs_addref(ITfCompositionSink *T) {
    return tip_addref_common(TIP_FROM(T, comp_sink));
}
static ULONG STDMETHODCALLTYPE cs_release(ITfCompositionSink *T) {
    return tip_release_common(TIP_FROM(T, comp_sink));
}
static HRESULT STDMETHODCALLTYPE cs_on_terminated(ITfCompositionSink *T, TfEditCookie ecWrite,
                                                  ITfComposition *pComp) {
    NtTsfTip *tip = TIP_FROM(T, comp_sink);
    if (pComp) {
        ITfRange *r = NULL;
        if (tip->ctx && SUCCEEDED(pComp->lpVtbl->GetRange(pComp, &r)) && r) {
            apply_preedit_attr(tip, tip->ctx, ecWrite, r, 1);
            r->lpVtbl->Release(r);
        }
    }
    if (tip->comp == pComp && tip->comp) {
        tip->comp->lpVtbl->Release(tip->comp);
        tip->comp = NULL;
    }
    return S_OK;
}
static const ITfCompositionSinkVtbl g_comp_sink_vtbl = {
    cs_qi, cs_addref, cs_release, cs_on_terminated
};

/* --- ITfDisplayAttributeProvider --- */
static HRESULT STDMETHODCALLTYPE dap_qi(ITfDisplayAttributeProvider_L *T, REFIID r, void **p) {
    return tip_qi_common(TIP_FROM(T, disp_prov), r, p);
}
static ULONG STDMETHODCALLTYPE dap_addref(ITfDisplayAttributeProvider_L *T) {
    return tip_addref_common(TIP_FROM(T, disp_prov));
}
static ULONG STDMETHODCALLTYPE dap_release(ITfDisplayAttributeProvider_L *T) {
    return tip_release_common(TIP_FROM(T, disp_prov));
}
static HRESULT STDMETHODCALLTYPE dap_enum(ITfDisplayAttributeProvider_L *T, IEnumTfDisplayAttributeInfo **ppEnum) {
    (void)T;
    if (!ppEnum) return E_INVALIDARG;
    NtDispAttrEnum *e = (NtDispAttrEnum *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*e));
    if (!e) { *ppEnum = NULL; return E_OUTOFMEMORY; }
    e->iface.lpVtbl = &g_dae_vtbl;
    e->refs = 1;
    e->index = 0;
    dll_addref();
    *ppEnum = &e->iface;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE dap_get(ITfDisplayAttributeProvider_L *T, REFGUID guid,
                                         ITfDisplayAttributeInfo **ppInfo) {
    (void)T;
    if (!ppInfo) return E_INVALIDARG;
    *ppInfo = NULL;
    if (IsEqualGUID(guid, &GUID_NTSeamlessPreeditAttr)) {
        *ppInfo = create_preedit_attr_info();
        return *ppInfo ? S_OK : E_OUTOFMEMORY;
    }
    return E_INVALIDARG;
}
static const ITfDisplayAttributeProvider_LVtbl g_disp_prov_vtbl = {
    dap_qi, dap_addref, dap_release, dap_enum, dap_get
};

/* ==================== COM Class Factory ==================== */

static HRESULT STDMETHODCALLTYPE cf_qi(IClassFactory *This, REFIID riid, void **ppv) {
    if (!ppv) return E_INVALIDARG;
    *ppv = NULL;
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IClassFactory)) {
        *ppv = This;
        dll_addref();
        return S_OK;
    }
    return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE cf_addref(IClassFactory *This) {
    (void)This;
    dll_addref();
    return 2;
}
static ULONG STDMETHODCALLTYPE cf_release(IClassFactory *This) {
    (void)This;
    dll_release();
    return 1;
}
static HRESULT STDMETHODCALLTYPE cf_create(IClassFactory *This, IUnknown *pOuter, REFIID riid, void **ppv) {
    (void)This;
    if (!ppv) return E_INVALIDARG;
    *ppv = NULL;
    if (pOuter) return CLASS_E_NOAGGREGATION;

    NtTsfTip *tip = (NtTsfTip *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*tip));
    if (!tip) return E_OUTOFMEMORY;

    tip->tip_ex.lpVtbl      = &g_tip_ex_vtbl;
    tip->tm_sink.lpVtbl     = &g_tm_sink_vtbl;
    tip->edit_sink.lpVtbl   = &g_edit_sink_vtbl;
    tip->layout_sink.lpVtbl = &g_layout_sink_vtbl;
    tip->comp_sink.lpVtbl   = &g_comp_sink_vtbl;
    tip->disp_prov.lpVtbl   = &g_disp_prov_vtbl;
    tip->refs               = 1;
    tip->tm_sink_cookie     = TF_INVALID_COOKIE;
    tip->edit_sink_cookie   = TF_INVALID_COOKIE;
    tip->layout_sink_cookie = TF_INVALID_COOKIE;
    tip->preedit_atom       = TF_INVALID_GUIDATOM;
    dll_addref();

    HRESULT hr = tip_qi_common(tip, riid, ppv);
    tip_release_common(tip);
    return hr;
}
static HRESULT STDMETHODCALLTYPE cf_lock(IClassFactory *This, BOOL fLock) {
    (void)This;
    if (fLock) dll_addref(); else dll_release();
    return S_OK;
}
static const IClassFactoryVtbl g_cf_vtbl = {
    cf_qi, cf_addref, cf_release, cf_create, cf_lock
};
static IClassFactory g_class_factory = { &g_cf_vtbl };

/* ==================== DLL Exports & Registration ==================== */

BOOL WINAPI DllMain(HINSTANCE hInst, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        g_hInst = hInst;
        DisableThreadLibraryCalls(hInst);
    }
    return TRUE;
}

STDAPI DllCanUnloadNow(void) {
    return (g_dll_refs == 0) ? S_OK : S_FALSE;
}

STDAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, void **ppv) {
    if (!ppv) return E_INVALIDARG;
    *ppv = NULL;
    if (!IsEqualCLSID(rclsid, &CLSID_NTSeamlessTIP)) return CLASS_E_CLASSNOTAVAILABLE;
    return cf_qi(&g_class_factory, riid, ppv);
}

static HRESULT register_com_server(void) {
    WCHAR mod_path[MAX_PATH];
    if (!GetModuleFileNameW(g_hInst, mod_path, MAX_PATH)) return E_FAIL;

    WCHAR key_path[256];
    lstrcpyW(key_path, L"CLSID\\");
    lstrcatW(key_path, kClsidStr);

    HKEY hk = NULL;
    if (RegCreateKeyExW(HKEY_CLASSES_ROOT, key_path, 0, NULL, 0, KEY_WRITE, NULL, &hk, NULL) != ERROR_SUCCESS) {
        return E_ACCESSDENIED;
    }
    RegSetValueExW(hk, NULL, 0, REG_SZ, (const BYTE *)kTipDesc, (DWORD)((lstrlenW(kTipDesc) + 1) * sizeof(WCHAR)));

    HKEY hk_inproc = NULL;
    if (RegCreateKeyExW(hk, L"InprocServer32", 0, NULL, 0, KEY_WRITE, NULL, &hk_inproc, NULL) == ERROR_SUCCESS) {
        RegSetValueExW(hk_inproc, NULL, 0, REG_SZ, (const BYTE *)mod_path, (DWORD)((lstrlenW(mod_path) + 1) * sizeof(WCHAR)));
        const WCHAR tm[] = L"Apartment";
        RegSetValueExW(hk_inproc, L"ThreadingModel", 0, REG_SZ, (const BYTE *)tm, sizeof(tm));
        RegCloseKey(hk_inproc);
    }
    RegCloseKey(hk);
    return S_OK;
}

static const GUID *kCategories[] = {
    &GUID_TFCAT_TIP_KEYBOARD,
    &GUID_TFCAT_DISPLAYATTRIBUTEPROVIDER,
    &GUID_TFCAT_TIPCAP_IMMERSIVESUPPORT_L,
    &GUID_TFCAT_TIPCAP_SYSTRAYSUPPORT_L,
    &GUID_TFCAT_TIPCAP_UIELEMENTENABLED_L,
    &GUID_TFCAT_TIPCAP_SECUREMODE_L,
    &GUID_TFCAT_TIPCAP_COMLESS_L,
    &GUID_TFCAT_TIPCAP_INPUTMODECOMPARTMENT_L,
};

STDAPI DllRegisterServer(void) {
    HRESULT hr = register_com_server();
    if (FAILED(hr)) return hr;

    HRESULT hrCo = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    /* Register TSF language profile under en-US (0x0409) */
    ITfInputProcessorProfileMgr *pm = NULL;
    hr = CoCreateInstance(&CLSID_TF_InputProcessorProfiles, NULL, CLSCTX_INPROC_SERVER,
                          &IID_ITfInputProcessorProfileMgr, (void **)&pm);
    if (SUCCEEDED(hr) && pm) {
        hr = pm->lpVtbl->RegisterProfile(
            pm,
            &CLSID_NTSeamlessTIP,
            0x0409, /* en-US */
            &GUID_NTSeamlessProfile,
            kTipDesc, (ULONG)lstrlenW(kTipDesc),
            NULL, 0, 0,
            (HKL)(uintptr_t)0x04090409,
            0,
            TRUE,
            0);
        pm->lpVtbl->Release(pm);
    }

    /* Register required Win11 Desktop + UWP/WinUI3 Immersive TSF categories */
    ITfCategoryMgr *cat = NULL;
    if (SUCCEEDED(CoCreateInstance(&CLSID_TF_CategoryMgr, NULL, CLSCTX_INPROC_SERVER,
                                   &IID_ITfCategoryMgr, (void **)&cat)) && cat) {
        for (size_t i = 0; i < sizeof(kCategories) / sizeof(kCategories[0]); i++) {
            cat->lpVtbl->RegisterCategory(cat, &CLSID_NTSeamlessTIP, kCategories[i], &CLSID_NTSeamlessTIP);
        }
        cat->lpVtbl->Release(cat);
    }

    if (SUCCEEDED(hrCo)) CoUninitialize();
    return hr;
}

STDAPI DllUnregisterServer(void) {
    HRESULT hrCo = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    ITfCategoryMgr *cat = NULL;
    if (SUCCEEDED(CoCreateInstance(&CLSID_TF_CategoryMgr, NULL, CLSCTX_INPROC_SERVER,
                                   &IID_ITfCategoryMgr, (void **)&cat)) && cat) {
        for (size_t i = 0; i < sizeof(kCategories) / sizeof(kCategories[0]); i++) {
            cat->lpVtbl->UnregisterCategory(cat, &CLSID_NTSeamlessTIP, kCategories[i], &CLSID_NTSeamlessTIP);
        }
        cat->lpVtbl->Release(cat);
    }

    ITfInputProcessorProfileMgr *pm = NULL;
    if (SUCCEEDED(CoCreateInstance(&CLSID_TF_InputProcessorProfiles, NULL, CLSCTX_INPROC_SERVER,
                                   &IID_ITfInputProcessorProfileMgr, (void **)&pm)) && pm) {
        pm->lpVtbl->UnregisterProfile(pm, &CLSID_NTSeamlessTIP, 0x0409, &GUID_NTSeamlessProfile, 0);
        pm->lpVtbl->Release(pm);
    }

    if (SUCCEEDED(hrCo)) CoUninitialize();

    WCHAR key_path[256];
    lstrcpyW(key_path, L"CLSID\\");
    lstrcatW(key_path, kClsidStr);
    RegDeleteTreeW(HKEY_CLASSES_ROOT, key_path);
    return S_OK;
}
