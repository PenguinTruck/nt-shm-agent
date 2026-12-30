#ifndef NT_SHM_VIDEO_H
#define NT_SHM_VIDEO_H

#include <stdint.h>

/* Lock-free IVSHMEM-plain Shared Memory Video + Atomic Window Sync Layout (128 MB BAR)
 *
 * Physical RAM is directly mapped into both Windows (via ivshmem.sys IOCTL_IVSHMEM_REQUEST_MMAP)
 * and Linux (via mmap("/dev/shm/nt-dev1-ivshmem")).
 * Zero TCP, zero vsock, zero VMEXIT, zero video codec, zero magic timers!
 *
 * Single-Master Atomic Sync Model (like Wayland xdg_toplevel configure/ack/commit):
 *   1. Host WM (any EWMH X11 WM or future Wayland) is the Single Master for window geometry/state.
 *   2. Linux writes desired (x, y, w, h, state) into header.desired[] and bumps desired.gen++.
 *   3. Windows nt-shm-agent applies ShowWindowAsync / SetWindowPos and stamps slot.applied_gen = gen
 *      atomically in the Seqlock ONLY once the matching-size frame is committed.
 *   4. Linux ignores stale server geometry updates and mismatched-size frames while
 *      slot.applied_gen < rw->desired_gen (zero ms-cooldown heuristics!).
 *
 * Layout (total = 128 MB = 134,217,728 bytes):
 *   0x00000000 .. 0x0000FFFF (64 KB)   : NtShmHeader (control + input ring + desired geom + slots)
 *   0x00010000 .. 0x07810000 (120 MB)  : 12 x 10 MB BGRA32/BGRX32 pixel buffers
 */

#define NT_SHM_MAGIC          0x4E545348u /* "NTSH" */
#define NT_SHM_VERSION        6u
#define NT_SHM_TOTAL_BYTES    (128u * 1024u * 1024u)
#define NT_SHM_HEADER_BYTES   65536u
#define NT_SHM_MAX_SLOTS      12u
#define NT_SHM_SLOT_BYTES     (10u * 1024u * 1024u) /* 10 MB per window */
#define NT_SHM_DEFAULT_PATH   "/dev/shm/nt-dev1-ivshmem"
#define NT_SHM_INPUT_RING_SZ  256u  /* Power of 2, lock-free SPSC ring */

/* Pixel format flags */
#define NT_SHM_FMT_BGRX32     0u  /* opaque RGB (force A=0xFF) */
#define NT_SHM_FMT_BGRA32     1u  /* real alpha channel */

/* Window state flags for desired[].flags and slots[].win_state */
#define NT_SHM_STATE_NORMAL     0u
#define NT_SHM_STATE_MAXIMIZED  1u

/* High-frequency mouse input event kinds */
#define NT_SHM_MOUSE_MOVE      1u
#define NT_SHM_MOUSE_DOWN      2u
#define NT_SHM_MOUSE_UP        3u
#define NT_SHM_MOUSE_WHEEL     4u
#define NT_SHM_MOUSE_UP_NOMOVE 5u
#define NT_SHM_MOUSE_REL_MOVE  6u  /* 3D Raw Input relative delta (x=dx, y=dy) */
#define NT_SHM_MOUSE_RAISE     7u  /* Sync Windows Z-order: raise HWND (x=hwnd, data=1: also activate) */
#define NT_SHM_MOUSE_PARK      8u  /* Hide/park cursor from all Win apps during KWin drag / Linux hover */

/* Unified Linux XIM <-> Windows TSF IME Bridge */
#define NT_IME_MAX_CHARS       256u
#define NT_IME_RING_SZ         32u  /* Power of 2, lock-free SPSC ring */
#define NT_IME_CMD_PREEDIT     1u   /* Inline composition update (utf16[0..len-1], caret) */
#define NT_IME_CMD_COMMIT      2u   /* Final committed text (utf16[0..len-1]) */
#define NT_IME_CMD_CANCEL      3u   /* Cancel/clear active composition */

#define NT_LOCAL_IME_MAP_NAME  L"Global\\NTSeamlessIME"
#define NT_LOCAL_IME_FILE_PATH L"C:\\nt-seamless\\ime.shm"
#define NT_LOCAL_IME_MAGIC     0x4E54494Du /* "NTIM" */
#define NT_LOCAL_IME_VERSION   1u
#define WM_NT_IME_CMD          0x8055u     /* WM_APP + 0x55: posted by nt-shm-agent -> TSF msg_hwnd */

/* Process-tree & RAIL-launched window whitelist (replaces size heuristics) */
#define NT_WL_MAX_EXES         16u
#define NT_WL_MAX_HWNDS        64u

typedef struct {
    /* Linux -> Windows: lowercase basenames launched via RAIL (accumulated for multi-app sessions) */
    volatile uint32_t exe_seq;
    volatile uint32_t exe_count;
    char              exe_names[NT_WL_MAX_EXES][64];
    /* Linux -> Windows: bump to request immediate whitelist re-evaluation of a new HWND */
    volatile uint32_t query_seq;
    volatile uint32_t query_hwnd;

    /* Windows -> Linux: authoritative process-tree whitelist verdicts */
    volatile uint32_t verdict_seq;
    volatile uint32_t allowed_count;
    volatile uint32_t allowed_hwnds[NT_WL_MAX_HWNDS];
    volatile uint32_t blocked_count;
    volatile uint32_t blocked_hwnds[NT_WL_MAX_HWNDS];
} NtShmWhitelist;

/* Windows -> Linux live cursor sync (Wine winex11.drv standard cursor table + custom ARGB bitmap) */
#define NT_CUR_MAX_DIM        64u
#define NT_CUR_HIDDEN         0u
#define NT_CUR_ARROW          1u
#define NT_CUR_IBEAM          2u
#define NT_CUR_WAIT           3u
#define NT_CUR_CROSS          4u
#define NT_CUR_UPARROW        5u
#define NT_CUR_SIZENWSE       6u
#define NT_CUR_SIZENESW       7u
#define NT_CUR_SIZEWE         8u
#define NT_CUR_SIZENS         9u
#define NT_CUR_SIZEALL        10u
#define NT_CUR_NO             11u
#define NT_CUR_HAND           12u
#define NT_CUR_APPSTART       13u
#define NT_CUR_HELP           14u
#define NT_CUR_STD_COUNT      15u
#define NT_CUR_CUSTOM         100u

typedef struct {
    volatile uint32_t seq;       /* Seqlock: odd = Windows writing, even = stable */
    volatile uint32_t kind;      /* NT_CUR_* */
    volatile uint32_t handle_id; /* Raw HCURSOR value (for change detection) */
    volatile uint32_t width;     /* Custom cursor width (1..NT_CUR_MAX_DIM) */
    volatile uint32_t height;    /* Custom cursor height (1..NT_CUR_MAX_DIM) */
    volatile uint32_t hot_x;     /* Hotspot X */
    volatile uint32_t hot_y;     /* Hotspot Y */
    volatile uint32_t lock_hwnd; /* Non-zero HWND when Windows game confines/hides cursor (3D mouselook) */
    uint32_t          pixels[NT_CUR_MAX_DIM * NT_CUR_MAX_DIM]; /* ARGB32 (premultiplied) */
} NtShmCursor;

typedef struct {
    uint32_t kind;                  /* NT_IME_CMD_* */
    uint32_t len;                   /* UTF-16 code units (0..NT_IME_MAX_CHARS) */
    uint32_t caret;                 /* Caret index in UTF-16 code units */
    uint32_t seq;                   /* Monotonic command sequence number */
    uint16_t text[NT_IME_MAX_CHARS];
} NtShmImeCmd;

/* IVSHMEM IME channel between Linux nt-rail-client and Windows nt-shm-agent */
typedef struct {
    /* Linux -> Windows */
    volatile uint32_t cmd_write_idx;
    volatile uint32_t cmd_read_idx;
    NtShmImeCmd       cmd_ring[NT_IME_RING_SZ];

    /* Windows -> Linux live TSF / Caret state */
    volatile uint32_t state_seq;    /* Bumped whenever caret or TSF focus changes */
    volatile uint32_t tsf_active;   /* 1 if TSF TIP currently owns an editable context */
    volatile uint32_t focus_hwnd;   /* Top-level or focused HWND */
    volatile uint32_t focus_pid;    /* PID of process with active TSF context */
    volatile int32_t  caret_x;      /* Virtual desktop screen X */
    volatile int32_t  caret_y;      /* Virtual desktop screen Y (top of caret) */
    volatile int32_t  caret_w;      /* Caret width */
    volatile int32_t  caret_h;      /* Caret height */
    volatile uint32_t caret_valid;  /* 1 if caret rect is valid */
    volatile uint32_t reserved0;
} NtShmImeBlock;

/* Windows-local IPC block shared between nt-shm-agent.exe (Session 5) and nt-tsf64/32.dll
 * (loaded in 64-bit, 32-bit WoW64, and UWP/WinUI3 AppContainer processes). */
typedef struct {
    volatile uint32_t magic;        /* NT_LOCAL_IME_MAGIC */
    volatile uint32_t version;      /* NT_LOCAL_IME_VERSION */

    /* TSF TIP -> nt-shm-agent (written by whichever process currently owns TSF focus) */
    volatile uint32_t active_pid;
    volatile uint32_t active_tid;
    volatile uint64_t msg_hwnd;     /* Message-only HWND on active TSF UI thread */
    volatile uint32_t focus_hwnd;   /* Top-level or focused HWND */
    volatile uint32_t tsf_active;   /* 1 while a TSF context has focus */
    volatile uint32_t caret_seq;    /* Bumped on every caret/focus update */
    volatile int32_t  caret_x;
    volatile int32_t  caret_y;
    volatile int32_t  caret_w;
    volatile int32_t  caret_h;
    volatile uint32_t caret_valid;
    volatile uint32_t tsf_ack_seq;  /* Latest cmd.seq processed by TSF TIP */

    /* nt-shm-agent -> TSF TIP command slot (posted via WM_NT_IME_CMD) */
    volatile uint32_t cmd_write_idx;
    volatile uint32_t cmd_read_idx;
    NtShmImeCmd       cmd_ring[NT_IME_RING_SZ];
} NtLocalImeShm;

typedef struct {
    int32_t  x;      /* Windows virtual desktop X */
    int32_t  y;      /* Windows virtual desktop Y */
    uint16_t kind;   /* NT_SHM_MOUSE_* */
    int16_t  data;   /* button (1=L,2=M,3=R) or wheel delta (+120/-120) */
} NtShmMouseEvt;

/* Linux (Single Master) -> Windows desired window geometry & state */
typedef struct {
    volatile uint32_t gen;      /* Monotonic generation counter (0 = unused, bumped with RELEASE) */
    volatile uint32_t hwnd;     /* Target Windows HWND */
    volatile int32_t  x;        /* Desired visible left (DWMWA_EXTENDED_FRAME_BOUNDS) */
    volatile int32_t  y;        /* Desired visible top */
    volatile int32_t  w;        /* Desired visible width */
    volatile int32_t  h;        /* Desired visible height */
    volatile uint32_t flags;    /* NT_SHM_STATE_NORMAL or NT_SHM_STATE_MAXIMIZED */
    volatile uint32_t reserved;
} NtShmDesiredGeom;

typedef struct {
    volatile uint32_t seq;          /* Seqlock: odd = Windows writing, even = stable frame ready */
    volatile uint32_t hwnd;         /* Windows HWND (matches RAIL windowId) */
    volatile int32_t  win_x;        /* Live DWMWA_EXTENDED_FRAME_BOUNDS left */
    volatile int32_t  win_y;        /* Live DWMWA_EXTENDED_FRAME_BOUNDS top */
    volatile uint32_t width;        /* Visible width in pixels */
    volatile uint32_t height;       /* Visible height in pixels */
    volatile uint32_t stride;       /* Bytes per row (= width * 4) */
    volatile uint32_t format;       /* NT_SHM_FMT_BGRX32 or NT_SHM_FMT_BGRA32 */
    volatile uint32_t dirty_x;      /* Dirty bounding box within [0..width, 0..height] */
    volatile uint32_t dirty_y;
    volatile uint32_t dirty_w;
    volatile uint32_t dirty_h;
    volatile uint32_t data_offset;  /* Byte offset from SHM base to pixel buffer */
    volatile uint32_t applied_gen;  /* Highest desired[].gen committed in this frame */
    volatile uint32_t win_state;    /* Live Windows state: NT_SHM_STATE_NORMAL / MAXIMIZED */
    volatile uint32_t reserved0;
} NtShmSlot;

typedef struct {
    volatile uint32_t magic;            /* NT_SHM_MAGIC */
    volatile uint32_t version;          /* NT_SHM_VERSION */
    volatile uint32_t agent_heartbeat;  /* Incremented by Windows agent every loop */
    volatile uint32_t client_heartbeat; /* Incremented by Linux client every poll */
    volatile uint32_t agent_pid;        /* Active Windows capture agent PID */
    volatile uint32_t capture_mode;     /* 1 = PrintWindow+SHM, 2 = WGC+SHM */
    volatile uint32_t global_frame_seq; /* Incremented whenever ANY slot publishes a new frame */
    volatile uint32_t max_fps;          /* Live active FPS cap (0 = unlimited, or e.g. 60/30/15/3) */

    /* Windows -> Linux: WM_NCHITTEST result of the latest NT_SHM_MOUSE_DOWN (<0.5ms!) */
    volatile uint32_t last_down_seq;
    volatile uint32_t last_down_hwnd;
    volatile int32_t  last_down_ht;
    volatile int32_t  last_down_x;
    volatile int32_t  last_down_y;
    volatile uint32_t host_win_active;  /* 1 = Windows window focused or hovered on host, 0 = background */

    /* Linux -> Windows target HWND list (no vsock needed!) */
    volatile uint32_t target_seq;
    volatile uint32_t target_count;
    volatile uint32_t target_hwnds[NT_SHM_MAX_SLOTS];

    /* Linux -> Windows atomic desired geometry table (Single Master) */
    NtShmDesiredGeom  desired[NT_SHM_MAX_SLOTS];

    /* Linux -> Windows lock-free high-frequency mouse ring (up to 1000Hz, zero coalescing) */
    volatile uint32_t input_write_idx;
    volatile uint32_t input_read_idx;
    NtShmMouseEvt     input_ring[NT_SHM_INPUT_RING_SZ];

    /* Per-window video slots */
    NtShmSlot slots[NT_SHM_MAX_SLOTS];

    /* Unified XIM <-> TSF IME bridge */
    NtShmImeBlock ime;

    /* Process-tree window whitelist */
    NtShmWhitelist whitelist;

    /* Live Windows -> Linux cursor sync */
    NtShmCursor cursor;

    /* Per-allowed-HWND Windows app exe basename (aligned with whitelist.allowed_hwnds[i])
     * so X11 assigns per-app WM_CLASS and separates Taskbar icons just like Windows! */
    char allowed_app_names[NT_WL_MAX_HWNDS][48];
} NtShmHeader;

#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(NtShmHeader) <= NT_SHM_HEADER_BYTES, "NtShmHeader exceeds 64KB");
#endif

/*
 * Live Native Windows Taskbar Icon Sync Table (108 KB in spare tail @ 124 MB)
 *   0x07C00000 .. 0x07C20000 : NtShmIconTable (12 slots x 48x48 straight ARGB32)
 * Polled every 500ms by nt-shm-agent using native Windows 11 taskbar fallback chain:
 *   1. Shell/AppUserModel host icon (e.g. CabinetWClass -> explorer.exe index 0)
 *   2. Dynamic WM_GETICON (ICON_BIG -> ICON_SMALL2 -> ICON_SMALL)
 *   3. Window class icon (GCLP_HICON -> GCLP_HICONSM)
 *   4. Executable embedded icon (ExtractIconExW index 0; resolves UWP CoreWindow PID)
 */
#define NT_ICON_SHM_OFFSET   (124u * 1024u * 1024u) /* 0x07C00000 */
#define NT_ICON_MAGIC        0x4E544943u            /* "NTIC" */
#define NT_ICON_VERSION      1u
#define NT_ICON_DIM          48u
#define NT_ICON_MAX_PIXELS   (NT_ICON_DIM * NT_ICON_DIM)

typedef struct {
    volatile uint32_t seq;      /* Seqlock: odd = Windows writing, even = stable */
    volatile uint32_t hwnd;     /* Windows HWND */
    volatile uint32_t width;    /* 1..48 */
    volatile uint32_t height;   /* 1..48 */
    volatile uint32_t hash;     /* FNV-1a 32-bit hash of straight ARGB32 pixels */
    volatile uint32_t reserved;
    uint32_t pixels[NT_ICON_MAX_PIXELS]; /* Straight 0xAARRGGBB for X11 _NET_WM_ICON */
} NtShmIconSlot;

typedef struct {
    volatile uint32_t magic;        /* NT_ICON_MAGIC */
    volatile uint32_t version;      /* NT_ICON_VERSION */
    volatile uint32_t global_seq;   /* Incremented whenever any slot icon changes */
    volatile uint32_t reserved;
    NtShmIconSlot slots[NT_SHM_MAX_SLOTS];
} NtShmIconTable;

#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(NT_ICON_SHM_OFFSET + sizeof(NtShmIconTable) <= NT_SHM_TOTAL_BYTES, "NtShmIconTable exceeds 128MB");
#endif

#endif
