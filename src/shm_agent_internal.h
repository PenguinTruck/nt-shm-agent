#ifndef NT_SHM_AGENT_INTERNAL_H
#define NT_SHM_AGENT_INTERNAL_H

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

typedef struct ICaptureItem_L ICaptureItem_L;
typedef struct IFramePool_L IFramePool_L;
typedef struct ICaptureSession_L ICaptureSession_L;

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
    /* Debounced DWM inset tracking & 0ms owned-window DWM offset sync */
    int               inset_chg_ticks;
    int               zoom_wait_ticks;
    int               last_frame_x, last_frame_y;
    /* Native Windows 11 taskbar icon 500ms sync state */
    HICON             last_hicon;
    uint32_t          last_icon_hash;
    DWORD             last_icon_poll_ms;
    int               icon_is_static_shell;
} CaptureSlot;

/* Shared globals (defined in nt_shm_agent.c / shm_wgc.c) */
extern uint8_t        *g_shm_base;
extern NtShmHeader    *g_hdr;
extern NtShmIconTable *g_icon_tbl;
extern CaptureSlot     g_slots[NT_SHM_MAX_SLOTS];
extern int             g_wgc_ready;
extern HANDLE          g_wake_main_evt;
extern volatile DWORD  g_last_input_ms;

/* Logging (nt_shm_agent.c) */
void logmsg(const char *fmt, ...);
void dtelem(const char *fmt, ...);

/* Process-tree whitelist (shm_whitelist.c) */
BOOL CALLBACK find_uwp_child_cb(HWND ch, LPARAM lp);
void refresh_whitelist_verdicts(void);

/* Local TSF IME bridge (shm_ime.c) */
int  init_local_ime_ipc(void);
void activate_nt_tsf_profile(void);
void poll_ime_bridge(void);

/* Live cursor sync (shm_cursor.c) */
void init_std_cursors(void);
void poll_cursor_sync(void);

/* High-frequency 1000Hz input ring (shm_input.c) */
DWORD WINAPI input_thread_proc(LPVOID arg);

/* Geometry sync & dynamic IVSHMEM video pool (shm_geom.c) */
void get_visible_rect(HWND hwnd, RECT *out_vis, RECT *out_full);
int  is_valid_dwm_inset(int ml, int mt, int mr, int mb);
void apply_desired_geom_for_slot(CaptureSlot *cs);
uint32_t evaluate_applied_gen(CaptureSlot *cs, HWND hwnd, int win_x, int win_y,
                              int vw, int vh, int has_new_frame);
void publish_frame_to_shm(int slot_idx, CaptureSlot *cs,
                          const uint8_t *src, int src_stride,
                          int vw, int vh, int win_x, int win_y);

/* WGC / GDI capture (shm_wgc.c) */
int  init_wgc(void);
void release_slot_wgc(CaptureSlot *cs);
int  start_wgc_for_slot(CaptureSlot *cs);
void poll_wgc_slot(int idx, CaptureSlot *cs);
void poll_gdi_slot(int idx, CaptureSlot *cs);
void sync_owned_dwm_offsets(HWND owner);

/* Native Windows 11 taskbar icon 500ms sync (shm_icon.c) */
void poll_slot_icon(int idx, CaptureSlot *cs);

#endif /* NT_SHM_AGENT_INTERNAL_H */
