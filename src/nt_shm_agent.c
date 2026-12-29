#define _WIN32_WINNT 0x0A00
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <setupapi.h>
#include <winioctl.h>
#include <dwmapi.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <inspectable.h>
#include <roapi.h>
#include <winstring.h>
#include <mmsystem.h>
#include <sddl.h>
#include <msctf.h>
#include <tlhelp32.h>
#include <shellapi.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include "shm_video.h"
#include "nt_audio_win.h"

#ifndef PW_RENDERFULLCONTENT
#define PW_RENDERFULLCONTENT 0x00000002
#endif
#ifndef DWMWA_EXTENDED_FRAME_BOUNDS
#define DWMWA_EXTENDED_FRAME_BOUNDS 9
#endif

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

typedef struct ICaptureItem_L ICaptureItem_L;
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

typedef struct ICaptureSession_L ICaptureSession_L;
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

typedef struct IFramePool_L IFramePool_L;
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

static void logmsg(const char *fmt, ...) {
    if (!g_log) return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(g_log, fmt, ap);
    fprintf(g_log, "\n");
    fflush(g_log);
    va_end(ap);
}

static void dtelem(const char *fmt, ...) {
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
static uint8_t       *g_shm_base = NULL;
static NtShmHeader   *g_hdr = NULL;
static NtShmIconTable *g_icon_tbl = NULL;

/* Windows-local IPC shared memory to nt-tsf64.dll / nt-tsf32.dll */
static HANDLE         g_local_ime_file = INVALID_HANDLE_VALUE;
static HANDLE         g_local_ime_map  = NULL;
static NtLocalImeShm *g_local_ime      = NULL;

static ID3D11Device        *g_d3d_dev = NULL;
static ID3D11DeviceContext *g_d3d_ctx = NULL;
static IInspectable        *g_winrt_dev = NULL;
static IItemInterop_L      *g_item_interop = NULL;
static IFramePoolStatics2_L *g_pool_statics = NULL;
static int g_wgc_ready = 0;

/* Reusable GDI PrintWindow fallback buffers */
static HDC      g_mem_dc = NULL;
static HBITMAP  g_dib = NULL;
static void    *g_dib_bits = NULL;
static int      g_dib_w = 0, g_dib_h = 0;

typedef struct {
    uint32_t          hwnd;
    int               use_wgc;
    int               wgc_failed;
    ICaptureItem_L   *item;
    IFramePool_L     *pool;
    ICaptureSession_L *session;
    ID3D11Texture2D  *staging;
    int               stage_w, stage_h;
    int               pool_w, pool_h;
    int               last_w, last_h;
    int               last_x, last_y;
    DWORD             last_gdi_ms;
    /* Single-Master atomic geometry sync */
    uint32_t          pending_gen;
    uint32_t          applied_gen;
    int32_t           target_x, target_y, target_w, target_h;
    uint32_t          target_flags;
    int               swp_issued;   /* 0=none, 1=ShowWindowAsync sent, 2=SetWindowPos sent */
    int               swp_frames;   /* new frames captured since SetWindowPos (app-override guard) */
    int               stable_ticks; /* frames/ticks at steady rect (MINMAXINFO clamp guard) */
    int               norm_ml, norm_mt, norm_mr, norm_mb;
    int               has_norm_margins;
    int               wgc_ml, wgc_mt, wgc_mr, wgc_mb; /* DWM insets when WGC session was created */
    int               wgc_zoomed;                     /* IsZoomed() when WGC session was created */
    /* Dynamic IVSHMEM video pool allocation (supports multi-monitor / 4K+ windows > 10 MB) */
    uint32_t          shm_off;
    uint32_t          shm_cap;
    /* In-flight async resize coalescing (prevents SWP_ASYNCWINDOWPOS FIFO backlog) */
    int               swp_in_flight;
    int               pre_swp_vw, pre_swp_vh;
    int               sent_vw, sent_vh;
    DWORD             sent_swp_ms;
    /* Debounced DWM inset tracking & post-resize WGC visual-tree rebind */
    int               inset_chg_ticks;
    int               zoom_wait_ticks;
    int               resize_dirty;
    DWORD             last_resize_ms;
    /* Native Windows 11 taskbar icon 500ms sync state */
    HICON             last_hicon;
    uint32_t          last_icon_hash;
    DWORD             last_icon_poll_ms;
    int               icon_is_static_shell;
} CaptureSlot;

static CaptureSlot g_slots[NT_SHM_MAX_SLOTS];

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

static void release_slot_wgc(CaptureSlot *cs) {
    if (cs->session) { close_winrt_obj(cs->session); cs->session = NULL; }
    if (cs->pool)    { close_winrt_obj(cs->pool);    cs->pool = NULL; }
    if (cs->item)    { cs->item->lpVtbl->Release(cs->item); cs->item = NULL; }
    if (cs->staging) { ID3D11Texture2D_Release(cs->staging); cs->staging = NULL; }
    cs->stage_w = cs->stage_h = cs->pool_w = cs->pool_h = 0;
    cs->use_wgc = 0;
}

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
    if (same_abi) {
        g_hdr->whitelist.allowed_count = 0;
        g_hdr->whitelist.blocked_count = 0;
    } else {
        memset((void *)&g_hdr->whitelist, 0, sizeof(g_hdr->whitelist));
    }
    memset((void *)&g_hdr->cursor, 0, sizeof(g_hdr->cursor));
    g_hdr->last_down_seq = 0;
    g_hdr->last_down_hwnd = 0;
    g_hdr->last_down_ht = 0;
    g_hdr->agent_pid = GetCurrentProcessId();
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

static int init_local_ime_ipc(void) {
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

static void activate_nt_tsf_profile(void) {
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

static BOOL CALLBACK find_uwp_child_cb(HWND ch, LPARAM lp) {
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

static void refresh_whitelist_verdicts(void) {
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
    if (eseq == s_last_eseq && qseq == s_last_qseq && tseq == s_last_tseq && (now - s_last_ms < 100)) return;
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

static void poll_ime_bridge(void) {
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

/* ==================== Live Cursor Sync (Wine winex11.drv-compatible) ==================== */
static HCURSOR g_std_hcur[NT_CUR_STD_COUNT];

static void init_std_cursors(void) {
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

static void poll_cursor_sync(void) {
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

static int is_already_top_normal_win(HWND target) {
    for (HWND h = GetWindow(target, GW_HWNDPREV); h != NULL; h = GetWindow(h, GW_HWNDPREV)) {
        if (!IsWindowVisible(h) || IsIconic(h)) continue;
        if (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TOPMOST) continue;
        RECT rc;
        if (!GetWindowRect(h, &rc) || (rc.right - rc.left) <= 1 || (rc.bottom - rc.top) <= 1) continue;
        /* Ignore windows owned by target (its own popups/dialogs stay above it) */
        if (GetWindow(h, GW_OWNER) == target) continue;
        return 0;
    }
    return 1;
}

static LRESULT CALLBACK park_wnd_proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    return DefWindowProcW(h, msg, w, l);
}

static HWND create_cursor_park_window(void) {
    WNDCLASSW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = park_wnd_proc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"NTSeamlessCursorPark";
    RegisterClassW(&wc);
    /* 1x1 topmost non-activating layered window with alpha=1/255: visually invisible,
     * yet catches Win32 mouse hit-testing so background Windows apps receive WM_MOUSELEAVE! */
    HWND h = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED,
        wc.lpszClassName, L"", WS_POPUP,
        0, 0, 1, 1, NULL, NULL, wc.hInstance, NULL);
    if (h) {
        SetLayeredWindowAttributes(h, 0, 1, LWA_ALPHA);
    }
    return h;
}

static DWORD WINAPI input_thread_proc(LPVOID arg) {
    (void)arg;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    /* Lazily created ONLY if client explicitly uses --cursor-park window (zero TOPMOST/LAYERED
     * overlay footprint in monitor or none modes for strict anti-cheat hygiene). */
    HWND park_hwnd = NULL;
    int cursor_parked = 0;

    uint32_t sendinput_moves = 0;
    DWORD last_stat_ms = GetTickCount();

    for (;;) {
        MSG pmsg;
        while (PeekMessageW(&pmsg, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&pmsg);
            DispatchMessageW(&pmsg);
        }
        poll_ime_bridge();
        poll_cursor_sync();

        uint32_t ridx = __atomic_load_n(&g_hdr->input_read_idx, __ATOMIC_RELAXED);
        uint32_t widx = __atomic_load_n(&g_hdr->input_write_idx, __ATOMIC_ACQUIRE);
        if (ridx == widx) {
            DWORD now = GetTickCount();
            if (sendinput_moves > 0 && (now - last_stat_ms >= 2000)) {
                logmsg("[input] last 2s: SendInput=%u", sendinput_moves);
                sendinput_moves = 0;
                last_stat_ms = now;
            }
            Sleep(1);
            continue;
        }

        int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
        int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
        int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
        int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
        if (vw <= 0) vw = 1920;
        if (vh <= 0) vh = 1080;

        while (ridx != widx) {
            NtShmMouseEvt ev = g_hdr->input_ring[ridx & (NT_SHM_INPUT_RING_SZ - 1u)];
            ridx++;
            __atomic_store_n(&g_hdr->input_read_idx, ridx, __ATOMIC_RELEASE);

            if (ev.kind == NT_SHM_MOUSE_PARK) {
                if (ev.data != 0) {
                    if (!park_hwnd) park_hwnd = create_cursor_park_window();
                    if (park_hwnd) {
                        POINT pt = { 0, 0 };
                        GetCursorPos(&pt);
                        SetWindowPos(park_hwnd, HWND_TOPMOST, pt.x, pt.y, 1, 1,
                                     SWP_NOACTIVATE | SWP_SHOWWINDOW);
                        cursor_parked = 1;
                        /* Trigger immediate Win32 hit-test refresh -> WM_MOUSELEAVE on Win apps */
                        INPUT z;
                        ZeroMemory(&z, sizeof(z));
                        z.type = INPUT_MOUSE;
                        z.mi.dwFlags = MOUSEEVENTF_MOVE;
                        SendInput(1, &z, sizeof(INPUT));
                    }
                } else if (cursor_parked) {
                    if (park_hwnd) ShowWindow(park_hwnd, SW_HIDE);
                    cursor_parked = 0;
                }
                continue;
            }

            if (ev.kind == NT_SHM_MOUSE_RAISE) {
                HWND target = (HWND)(uintptr_t)(uint32_t)ev.x;
                if (target && IsWindow(target) && IsWindowVisible(target) && !IsIconic(target)) {
                    if (!is_already_top_normal_win(target)) {
                        SetWindowPos(target, HWND_TOP, 0, 0, 0, 0,
                                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                    }
                    if (ev.data != 0 && GetForegroundWindow() != target) {
                        SetForegroundWindow(target);
                    }
                }
                continue;
            }

            /* Auto-unpark cursor before any real mouse input so park_hwnd never swallows events */
            if (cursor_parked && ev.kind != NT_SHM_MOUSE_UP_NOMOVE) {
                if (park_hwnd) ShowWindow(park_hwnd, SW_HIDE);
                cursor_parked = 0;
            }

            if (ev.kind == NT_SHM_MOUSE_DOWN) {
                HWND fg_b = GetForegroundWindow();
                POINT wpt = { ev.x, ev.y };
                HWND hunder = WindowFromPoint(wpt);
                HWND htop = hunder ? GetAncestor(hunder, GA_ROOT) : fg_b;
                if (!htop) htop = fg_b;
                DWORD_PTR ht = 0;
                if (htop && SendMessageTimeoutW(htop, WM_NCHITTEST, 0,
                        MAKELPARAM(ev.x, ev.y), SMTO_ABORTIFHUNG, 15, &ht)) {
                    /* Publish instant WM_NCHITTEST result to Linux (<0.5ms!) for direct drag handoff */
                    g_hdr->last_down_hwnd = (uint32_t)(uintptr_t)htop;
                    g_hdr->last_down_ht   = (int32_t)ht;
                    g_hdr->last_down_x    = ev.x;
                    g_hdr->last_down_y    = ev.y;
                    __atomic_add_fetch(&g_hdr->last_down_seq, 1u, __ATOMIC_RELEASE);
                }
            }

            INPUT in;
            ZeroMemory(&in, sizeof(in));
            in.type = INPUT_MOUSE;
            if (ev.kind == NT_SHM_MOUSE_REL_MOVE) {
                /* Pure relative delta -> fires Win32 WM_INPUT Raw Input & 3D mouselook! */
                in.mi.dx = (LONG)ev.x;
                in.mi.dy = (LONG)ev.y;
                in.mi.dwFlags = MOUSEEVENTF_MOVE;
            } else if (ev.kind == NT_SHM_MOUSE_UP_NOMOVE) {
                /* Release mouse button WITHOUT moving cursor so xxxMoveSize exits at 0 delta! */
                if (ev.data == 1) in.mi.dwFlags = MOUSEEVENTF_LEFTUP;
                else if (ev.data == 2) in.mi.dwFlags = MOUSEEVENTF_MIDDLEUP;
                else if (ev.data == 3) in.mi.dwFlags = MOUSEEVENTF_RIGHTUP;
                else continue;
            } else {
                if (ev.x != INT32_MIN) {
                    in.mi.dx = (LONG)(((int64_t)(ev.x - vx) * 65536 + (vw / 2)) / vw);
                    in.mi.dy = (LONG)(((int64_t)(ev.y - vy) * 65536 + (vh / 2)) / vh);
                    in.mi.dwFlags = MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK | MOUSEEVENTF_MOVE;
                }

                if (ev.kind == NT_SHM_MOUSE_DOWN) {
                    if (ev.data == 1) in.mi.dwFlags |= MOUSEEVENTF_LEFTDOWN;
                    else if (ev.data == 2) in.mi.dwFlags |= MOUSEEVENTF_MIDDLEDOWN;
                    else if (ev.data == 3) in.mi.dwFlags |= MOUSEEVENTF_RIGHTDOWN;
                } else if (ev.kind == NT_SHM_MOUSE_UP) {
                    if (ev.data == 1) in.mi.dwFlags |= MOUSEEVENTF_LEFTUP;
                    else if (ev.data == 2) in.mi.dwFlags |= MOUSEEVENTF_MIDDLEUP;
                    else if (ev.data == 3) in.mi.dwFlags |= MOUSEEVENTF_RIGHTUP;
                } else if (ev.kind == NT_SHM_MOUSE_WHEEL) {
                    in.mi.dwFlags |= MOUSEEVENTF_WHEEL;
                    in.mi.mouseData = (DWORD)(INT32)ev.data;
                }
            }
            SendInput(1, &in, sizeof(INPUT));
            if (ev.kind == NT_SHM_MOUSE_MOVE) sendinput_moves++;
        }
    }
    return 0;
}

static int init_wgc(void) {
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

/* Validate DWM extended frame insets against 1ms GetWindowRect vs DWMWA_EXTENDED_FRAME_BOUNDS
 * races during live async move/resize (where full.bottom leads vis.bottom by delta-Y, creating
 * bogus margins like (9,0,9,10), (9,0,9,0), or (0,0,0,52)).
 * Standard Win10/11 DWM frames are (0,0,0,0) borderless, (B,0,B,B) normal, or (B,B,B,B) maximized. */
static int is_valid_dwm_inset(int ml, int mt, int mr, int mb) {
    if (ml != mr || ml < 0 || ml > 32 || mt < 0 || mt > 32 || mb < 0 || mb > 32)
        return 0;
    if (ml == 0)
        return (mt == 0 && mb == 0);
    return (mb == ml && (mt == 0 || mt == ml));
}

static void apply_desired_geom_for_slot(CaptureSlot *cs) {
    HWND hwnd = (HWND)(uintptr_t)cs->hwnd;
    if (!IsWindow(hwnd) || !IsWindowVisible(hwnd) || IsIconic(hwnd)) return;

    /* Find Linux's desired geometry entry for this HWND */
    NtShmDesiredGeom *dg = NULL;
    for (uint32_t i = 0; i < NT_SHM_MAX_SLOTS; i++) {
        if (__atomic_load_n(&g_hdr->desired[i].hwnd, __ATOMIC_ACQUIRE) == cs->hwnd) {
            dg = &g_hdr->desired[i];
            break;
        }
    }
    if (dg) {
        uint32_t gen = __atomic_load_n(&dg->gen, __ATOMIC_ACQUIRE);
        if (gen != 0 && gen != cs->pending_gen) {
            if (gen < cs->applied_gen) cs->applied_gen = 0;
            cs->target_x     = dg->x;
            cs->target_y     = dg->y;
            cs->target_w     = dg->w;
            cs->target_h     = dg->h;
            cs->target_flags = dg->flags;
            cs->pending_gen  = gen;
            cs->swp_issued   = 0;
            cs->stable_ticks = 0;
            if (cs->resize_dirty) {
                cs->last_resize_ms = GetTickCount();
            }
            dtelem("WIN_DESIRED_GEN hwnd=0x%x gen=%u target=(%d,%d %dx%d) max=%u",
                   cs->hwnd, gen, cs->target_x, cs->target_y, cs->target_w, cs->target_h,
                   (cs->target_flags & NT_SHM_STATE_MAXIMIZED) ? 1u : 0u);
        }
    }

    RECT raw_vis, full;
    GetWindowRect(hwnd, &full);
    if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &raw_vis, sizeof(raw_vis)))) {
        raw_vis = full;
    }
    int cur_fw = full.right - full.left;
    int cur_fh = full.bottom - full.top;
    if (cs->swp_in_flight) {
        DWORD now_ms = GetTickCount();
        int frame_reached = (abs(cs->last_w - cs->sent_vw) <= 4 && abs(cs->last_h - cs->sent_vh) <= 4);
        int frame_changed = (cs->last_w != cs->pre_swp_vw || cs->last_h != cs->pre_swp_vh);
        if (frame_reached || frame_changed || (now_ms - cs->sent_swp_ms) >= 120) {
            cs->swp_in_flight = 0;
        }
    }

    int zoomed = IsZoomed(hwnd) ? 1 : 0;
    if (!zoomed) {
        /* Guard against 1-frame SWP_ASYNCWINDOWPOS / drag race where GetWindowRect leads
         * DWMWA_EXTENDED_FRAME_BOUNDS, producing asymmetric or vertical-lagged bogus margins! */
        int rml = raw_vis.left - full.left;
        int rmt = raw_vis.top - full.top;
        int rmr = full.right - raw_vis.right;
        int rmb = full.bottom - raw_vis.bottom;
        if (is_valid_dwm_inset(rml, rmt, rmr, rmb)) {
            cs->norm_ml = rml;
            cs->norm_mt = rmt;
            cs->norm_mr = rmr;
            cs->norm_mb = rmb;
            cs->has_norm_margins = 1;
        }
    }

    if (cs->pending_gen <= cs->applied_gen) return;

    int want_max = (cs->target_flags & NT_SHM_STATE_MAXIMIZED) ? 1 : 0;
    if (want_max) {
        if (!zoomed && cs->swp_issued == 0) {
            /* If target maximize is on another monitor, move window onto that monitor first */
            POINT tpt = { cs->target_x + cs->target_w / 2, cs->target_y + cs->target_h / 2 };
            HMONITOR hm_cur = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
            HMONITOR hm_tgt = MonitorFromPoint(tpt, MONITOR_DEFAULTTONEAREST);
            if (hm_cur != hm_tgt) {
                SetWindowPos(hwnd, NULL, cs->target_x + 40, cs->target_y + 40, 0, 0,
                             SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
            }
            ShowWindowAsync(hwnd, SW_MAXIMIZE);
            cs->swp_issued = 1;
            cs->swp_in_flight = 0;
            dtelem("WIN_APPLY_MAX hwnd=0x%x gen=%u", cs->hwnd, cs->pending_gen);
        }
    } else {
        if (zoomed) {
            if (cs->swp_issued == 0) {
                ShowWindowAsync(hwnd, SW_RESTORE);
                cs->swp_issued = 1;
                cs->swp_in_flight = 0;
                dtelem("WIN_APPLY_RESTORE hwnd=0x%x gen=%u", cs->hwnd, cs->pending_gen);
            }
        } else if (cs->swp_issued != 2) {
            int ml = cs->has_norm_margins ? cs->norm_ml : 0;
            int mt = cs->has_norm_margins ? cs->norm_mt : 0;
            int mr = cs->has_norm_margins ? cs->norm_mr : 0;
            int mb = cs->has_norm_margins ? cs->norm_mb : 0;
            int fx = cs->target_x - ml;
            int fy = cs->target_y - mt;
            int fw = cs->target_w + ml + mr;
            int fh = cs->target_h + mt + mb;
            UINT swp_flags = SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS;
            int is_resize = (fw != cur_fw || fh != cur_fh);
            if (!is_resize) {
                /* Pure translation: never trigger spurious WM_SIZE / Vulkan swapchain recreate! */
                swp_flags |= SWP_NOSIZE;
            }
            if (cs->swp_in_flight) {
                /* Coalesce rapid resize requests while previous SWP_ASYNCWINDOWPOS is still in flight
                 * so slow-repainting apps NEVER accumulate a multi-second FIFO backlog! */
                return;
            }
            SetWindowPos(hwnd, NULL, fx, fy, fw, fh, swp_flags);
            cs->swp_issued = 2;
            cs->swp_frames = 0;
            cs->stable_ticks = 0;
            if (is_resize) {
                cs->swp_in_flight = 1;
                cs->pre_swp_vw = cs->last_w;
                cs->pre_swp_vh = cs->last_h;
                cs->sent_vw = cs->target_w;
                cs->sent_vh = cs->target_h;
                cs->sent_swp_ms = GetTickCount();
                cs->resize_dirty = 1;
                cs->last_resize_ms = cs->sent_swp_ms;
            }
            dtelem("WIN_APPLY_SWP hwnd=0x%x gen=%u vis=(%d,%d %dx%d) full=(%d,%d %dx%d) m=(%d,%d,%d,%d)",
                   cs->hwnd, cs->pending_gen, cs->target_x, cs->target_y, cs->target_w, cs->target_h,
                   fx, fy, fw, fh, ml, mt, mr, mb);
        }
    }
}

static uint32_t evaluate_applied_gen(CaptureSlot *cs, HWND hwnd, int win_x, int win_y, int vw, int vh, int has_new_frame) {
    if (cs->pending_gen <= cs->applied_gen) return cs->applied_gen;
    int zoomed = IsZoomed(hwnd) ? 1 : 0;
    int want_max = (cs->target_flags & NT_SHM_STATE_MAXIMIZED) ? 1 : 0;
    if (zoomed != want_max) return cs->applied_gen;

    if (want_max) {
        int size_ok = (abs(vw - cs->target_w) <= 8 && abs(vh - cs->target_h) <= 8);
        if ((size_ok && has_new_frame) || (size_ok && cs->last_w == vw && cs->last_h == vh) ||
            (cs->swp_issued && has_new_frame && ++cs->stable_ticks >= 3)) {
            cs->applied_gen = cs->pending_gen;
            dtelem("WIN_COMMIT_GEN hwnd=0x%x gen=%u (MAX) actual=(%d,%d %dx%d)",
                   cs->hwnd, cs->applied_gen, win_x, win_y, vw, vh);
        }
    } else if (cs->swp_issued == 2) {
        int pos_ok  = (abs(win_x - cs->target_x) <= 2 && abs(win_y - cs->target_y) <= 2);
        int size_ok = (abs(vw - cs->target_w) <= 4 && abs(vh - cs->target_h) <= 4);
        int frame_ok = (has_new_frame || (cs->last_w == vw && cs->last_h == vh));
        if (pos_ok && size_ok && frame_ok) {
            cs->applied_gen = cs->pending_gen;
            dtelem("WIN_COMMIT_GEN hwnd=0x%x gen=%u (EXACT) actual=(%d,%d %dx%d)",
                   cs->hwnd, cs->applied_gen, win_x, win_y, vw, vh);
        } else if (pos_ok && win_x == cs->last_x && win_y == cs->last_y &&
                   vw == cs->last_w && vh == cs->last_h && ++cs->stable_ticks >= 20) {
            /* Clamped by app's WM_GETMINMAXINFO — commit so Linux doesn't stall */
            cs->applied_gen = cs->pending_gen;
            dtelem("WIN_COMMIT_GEN hwnd=0x%x gen=%u (CLAMPED) actual=(%d,%d %dx%d) target=(%d,%d %dx%d)",
                   cs->hwnd, cs->applied_gen, win_x, win_y, vw, vh,
                   cs->target_x, cs->target_y, cs->target_w, cs->target_h);
        } else if (has_new_frame && ++cs->swp_frames >= 4) {
            /* App programmatically moved/resized itself away right after SetWindowPos — never deadlock! */
            cs->applied_gen = cs->pending_gen;
            dtelem("WIN_COMMIT_GEN hwnd=0x%x gen=%u (OVERRIDDEN) actual=(%d,%d %dx%d) target=(%d,%d %dx%d)",
                   cs->hwnd, cs->applied_gen, win_x, win_y, vw, vh,
                   cs->target_x, cs->target_y, cs->target_w, cs->target_h);
        }
    }
    return cs->applied_gen;
}

#define NT_SHM_VIDEO_POOL_START  NT_SHM_HEADER_BYTES
#define NT_SHM_VIDEO_POOL_END    (122u * 1024u * 1024u) /* NT_AUDIO_SHM_OFFSET (121.9 MB video pool) */
#define NT_SHM_ALLOC_ALIGN       (256u * 1024u)         /* 256 KB granularity */

/* Exact O(N^2) first-fit interval allocator across the 121.9 MB IVSHMEM video pool.
 * Removes the legacy 10 MB per-window hard ceiling so 2K/4K and multi-monitor spanning
 * windows (e.g. 3489x978 = 13.6 MB, 3840x2160 = 33.2 MB) blit seamlessly over IVSHMEM. */
static int shm_pool_alloc(size_t need_bytes, int skip_idx, uint32_t *out_off, uint32_t *out_cap) {
    size_t cap_headroom = need_bytes + (need_bytes / 4u);
    if (cap_headroom < 2u * 1024u * 1024u) cap_headroom = 2u * 1024u * 1024u;
    cap_headroom = (cap_headroom + NT_SHM_ALLOC_ALIGN - 1u) & ~(size_t)(NT_SHM_ALLOC_ALIGN - 1u);
    size_t cap_exact = (need_bytes + NT_SHM_ALLOC_ALIGN - 1u) & ~(size_t)(NT_SHM_ALLOC_ALIGN - 1u);

    uint32_t starts[NT_SHM_MAX_SLOTS], ends[NT_SHM_MAX_SLOTS];
    int n = 0;
    for (int i = 0; i < (int)NT_SHM_MAX_SLOTS; i++) {
        if (i == skip_idx) continue;
        if (g_slots[i].shm_cap > 0) {
            starts[n] = g_slots[i].shm_off;
            ends[n]   = g_slots[i].shm_off + g_slots[i].shm_cap;
            n++;
        }
    }
    for (int i = 1; i < n; i++) {
        uint32_t ks = starts[i], ke = ends[i];
        int j = i - 1;
        while (j >= 0 && starts[j] > ks) {
            starts[j + 1] = starts[j];
            ends[j + 1]   = ends[j];
            j--;
        }
        starts[j + 1] = ks;
        ends[j + 1]   = ke;
    }

    for (int pass = 0; pass < 2; pass++) {
        size_t try_cap = (pass == 0) ? cap_headroom : cap_exact;
        if (try_cap == 0 || try_cap > (size_t)(NT_SHM_VIDEO_POOL_END - NT_SHM_VIDEO_POOL_START))
            continue;
        uint32_t cur = NT_SHM_VIDEO_POOL_START;
        for (int i = 0; i < n; i++) {
            if (starts[i] >= cur && (size_t)(starts[i] - cur) >= try_cap) {
                *out_off = cur;
                *out_cap = (uint32_t)try_cap;
                return 0;
            }
            if (ends[i] > cur) cur = ends[i];
        }
        if (NT_SHM_VIDEO_POOL_END >= cur && (size_t)(NT_SHM_VIDEO_POOL_END - cur) >= try_cap) {
            *out_off = cur;
            *out_cap = (uint32_t)try_cap;
            return 0;
        }
    }
    return -1;
}

static void publish_frame_to_shm(int slot_idx, CaptureSlot *cs,
                                 const uint8_t *src, int src_stride,
                                 int vw, int vh, int win_x, int win_y) {
    if (vw <= 0 || vh <= 0) return;
    size_t row_bytes = (size_t)vw * 4u;
    size_t need_bytes = row_bytes * (size_t)vh;
    if (need_bytes == 0 || need_bytes > (size_t)(NT_SHM_VIDEO_POOL_END - NT_SHM_VIDEO_POOL_START))
        return;

    NtShmSlot *slot = &g_hdr->slots[slot_idx];
    int buf_moved = 0;
    uint32_t new_off = cs->shm_off;
    uint32_t new_cap = cs->shm_cap;
    int need_grow = (need_bytes > (size_t)cs->shm_cap || cs->shm_off < NT_SHM_VIDEO_POOL_START);
    int want_shrink = (!need_grow && cs->shm_cap > 12u * 1024u * 1024u &&
                       need_bytes * 3u < (size_t)cs->shm_cap &&
                       cs->pending_gen <= cs->applied_gen && !cs->swp_in_flight);
    if (need_grow || want_shrink) {
        if (shm_pool_alloc(need_bytes, -1, &new_off, &new_cap) < 0) {
            if (want_shrink) {
                new_off = cs->shm_off;
                new_cap = cs->shm_cap;
            } else if (shm_pool_alloc(need_bytes, slot_idx, &new_off, &new_cap) < 0) {
                logmsg("[shm] Pool OOM slot %d hwnd=0x%x (%dx%d = %.1f MB)",
                       slot_idx, cs->hwnd, vw, vh, (double)need_bytes / (1024.0 * 1024.0));
                return;
            }
        }
        if (new_off != cs->shm_off || new_cap != cs->shm_cap) {
            buf_moved = 1;
            logmsg("[shm] Pool alloc slot %d hwnd=0x%x (%dx%d -> %.1f MB @ 0x%x)",
                   slot_idx, cs->hwnd, vw, vh, (double)new_cap / (1024.0 * 1024.0), new_off);
        }
    }

    uint8_t *dst = g_shm_base + new_off;

    int full_redraw = (buf_moved || cs->last_w != vw || cs->last_h != vh ||
                       slot->hwnd != cs->hwnd || slot->data_offset != new_off);
    int dx0 = vw, dy0 = vh, dx1 = -1, dy1 = -1;

    if (full_redraw) {
        dx0 = 0; dy0 = 0; dx1 = vw - 1; dy1 = vh - 1;
    } else {
        int qwords = vw / 2;
        for (int y = 0; y < vh; y++) {
            const uint64_t *s64 = (const uint64_t *)(src + (size_t)y * (size_t)src_stride);
            const uint64_t *d64 = (const uint64_t *)(dst + (size_t)y * row_bytes);
            int row_min = -1, row_max = -1;
            for (int q = 0; q < qwords; q++) {
                if (s64[q] != d64[q]) { row_min = q * 2; break; }
            }
            if (row_min >= 0) {
                for (int q = qwords - 1; q >= row_min / 2; q--) {
                    if (s64[q] != d64[q]) { row_max = q * 2 + 1; break; }
                }
                if (row_max >= vw) row_max = vw - 1;
                if (y < dy0) dy0 = y;
                if (y > dy1) dy1 = y;
                if (row_min < dx0) dx0 = row_min;
                if (row_max > dx1) dx1 = row_max;
            } else if ((vw & 1) && ((const uint32_t *)s64)[vw - 1] != ((const uint32_t *)d64)[vw - 1]) {
                if (y < dy0) dy0 = y;
                if (y > dy1) dy1 = y;
                if (vw - 1 < dx0) dx0 = vw - 1;
                dx1 = vw - 1;
            }
        }
    }

    HWND hw_chk = (HWND)(uintptr_t)cs->hwnd;
    uint32_t new_app_gen = evaluate_applied_gen(cs, hw_chk, win_x, win_y, vw, vh, 1);
    uint32_t new_wstate = IsZoomed(hw_chk) ? NT_SHM_STATE_MAXIMIZED : NT_SHM_STATE_NORMAL;
    int pos_changed = (cs->last_x != win_x || cs->last_y != win_y);
    int meta_changed = (slot->applied_gen != new_app_gen || slot->win_state != new_wstate);
    if (dx1 < dx0 && !pos_changed && !meta_changed) return;

    uint32_t cur_seq = __atomic_load_n(&slot->seq, __ATOMIC_RELAXED);
    if (cur_seq & 1u) cur_seq++;
    __atomic_store_n(&slot->seq, cur_seq + 1u, __ATOMIC_RELEASE);

    if (dx1 >= dx0) {
        int dw = dx1 - dx0 + 1;
        size_t copy_bytes = (size_t)dw * 4;
        for (int y = dy0; y <= dy1; y++) {
            memcpy(dst + (size_t)y * row_bytes + (size_t)dx0 * 4,
                   src + (size_t)y * (size_t)src_stride + (size_t)dx0 * 4,
                   copy_bytes);
        }
        slot->dirty_x = (uint32_t)dx0;
        slot->dirty_y = (uint32_t)dy0;
        slot->dirty_w = (uint32_t)dw;
        slot->dirty_h = (uint32_t)(dy1 - dy0 + 1);
    } else {
        slot->dirty_x = 0; slot->dirty_y = 0; slot->dirty_w = 0; slot->dirty_h = 0;
    }

    slot->data_offset = new_off;
    slot->hwnd        = cs->hwnd;
    slot->win_x       = win_x;
    slot->win_y       = win_y;
    slot->width       = (uint32_t)vw;
    slot->height      = (uint32_t)vh;
    slot->stride      = (uint32_t)row_bytes;
    slot->format      = NT_SHM_FMT_BGRX32;
    slot->applied_gen = new_app_gen;
    slot->win_state   = new_wstate;

    __atomic_store_n(&slot->seq, cur_seq + 2u, __ATOMIC_RELEASE);
    __atomic_add_fetch(&g_hdr->global_frame_seq, 1u, __ATOMIC_RELEASE);
    cs->shm_off = new_off;
    cs->shm_cap = new_cap;

    if (cs->last_w != vw || cs->last_h != vh || cs->last_x != win_x || cs->last_y != win_y) {
        HWND hw = (HWND)(uintptr_t)cs->hwnd;
        RECT fr = {0, 0, 0, 0};
        GetWindowRect(hw, &fr);
        dtelem("WIN_RECT_CHG hwnd=0x%x vis=(%d,%d %dx%d) full=(%ld,%ld %ldx%ld) zoomed=%d iconic=%d",
               cs->hwnd, win_x, win_y, vw, vh, fr.left, fr.top, fr.right - fr.left, fr.bottom - fr.top,
               IsZoomed(hw) ? 1 : 0, IsIconic(hw) ? 1 : 0);
    }

    if (cs->last_w > 0 && cs->last_h > 0 && (cs->last_w != vw || cs->last_h != vh)) {
        cs->resize_dirty = 1;
        cs->last_resize_ms = GetTickCount();
    } else if (cs->resize_dirty && (cs->last_x != win_x || cs->last_y != win_y)) {
        cs->last_resize_ms = GetTickCount();
    }

    cs->last_w = vw; cs->last_h = vh;
    cs->last_x = win_x; cs->last_y = win_y;
}

static int start_wgc_for_slot(CaptureSlot *cs) {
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

static void poll_wgc_slot(int idx, CaptureSlot *cs) {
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

static void poll_gdi_slot(int idx, CaptureSlot *cs) {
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

static void poll_slot_icon(int idx, CaptureSlot *cs) {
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
