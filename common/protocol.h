#ifndef NT_SEAMLESS_PROTOCOL_H
#define NT_SEAMLESS_PROTOCOL_H

#include <stdint.h>

#define NT_SEAMLESS_PORT 5555

#define MSG_WIN_INFO      1
#define MSG_WIN_DESTROY   2
#define MSG_WIN_FRAME     3
#define MSG_WM_MOVERESIZE 4

#define MSG_MOUSE       101
#define MSG_KEY         102
#define MSG_WIN_RESIZE  103
#define MSG_WIN_CLOSE       104
#define MSG_WIN_FOCUS       105
#define MSG_DISPLAY_CONFIG  106

#define WIN_FLAG_POPUP   (1u << 0)
#define WIN_FLAG_FOCUSED (1u << 1)

#define MOUSE_EVT_MOVE   1
#define MOUSE_EVT_DOWN   2
#define MOUSE_EVT_UP     3
#define MOUSE_EVT_WHEEL  4

#define KEY_FLAG_UP       (1u << 0)
#define KEY_FLAG_EXTENDED (1u << 1)

#ifdef _MSC_VER
#pragma pack(push, 1)
#define PACKED
#else
#define PACKED __attribute__((packed))
#endif

typedef struct PACKED {
    uint32_t type;
    uint32_t length;
} MsgHeader;

typedef struct PACKED {
    uint64_t hwnd;
    uint64_t owner_hwnd;
    int32_t  x;
    int32_t  y;
    int32_t  w;
    int32_t  h;
    uint32_t flags;
    uint32_t title_len;
    /* Followed by title_len bytes of UTF-8 title */
} MsgWinInfo;

typedef struct PACKED {
    uint64_t hwnd;
} MsgWinDestroy;

typedef struct PACKED {
    uint64_t hwnd;
    uint32_t w;
    uint32_t h;
    uint32_t stride;
    /* Followed by h * stride bytes of BGRA32 pixels */
} MsgWinFrame;

typedef struct PACKED {
    uint64_t hwnd;
    int32_t  x;
    int32_t  y;
    uint32_t event;
    int32_t  button;
} MsgMouse;

typedef struct PACKED {
    uint64_t hwnd;
    uint16_t scancode;
    uint16_t flags;
} MsgKey;

typedef struct PACKED {
    uint64_t hwnd;
    int32_t  w;
    int32_t  h;
} MsgWinResize;

typedef struct PACKED {
    uint64_t hwnd;
} MsgWinClose;

typedef struct PACKED {
    uint64_t hwnd;
} MsgWinFocus;

typedef struct PACKED {
    uint64_t hwnd;
    uint32_t direction; /* EWMH _NET_WM_MOVERESIZE direction (0..8) */
} MsgWmMoveResize;

typedef struct PACKED {
    uint32_t width;
    uint32_t height;
    uint32_t dpi;       /* e.g. 96, 120, 137, 144, 192 */
    uint32_t dark_mode; /* 0 = light, 1 = dark */
} MsgDisplayConfig;

#ifdef _MSC_VER
#pragma pack(pop)
#endif

#endif
