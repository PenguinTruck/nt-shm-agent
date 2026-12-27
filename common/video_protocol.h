#ifndef NT_VIDEO_PROTOCOL_H
#define NT_VIDEO_PROTOCOL_H

#include <stdint.h>

#define NT_VIDEO_VSOCK_PORT 5556
#define NT_VIDEO_MAX_TARGETS 64

#define VID_CMD_SET_TARGETS 1  /* Linux -> Windows: list of visible RAIL HWNDs to capture */
#define VID_MSG_FRAME       2  /* Windows -> Linux: raw BGRA32/BGRX32 window frame */

#ifdef _MSC_VER
#pragma pack(push, 1)
#define VPACKED
#else
#define VPACKED __attribute__((packed))
#endif

typedef struct VPACKED {
    uint32_t type;
    uint32_t length;
} VidHeader;

typedef struct VPACKED {
    uint32_t count;
    uint32_t hwnds[NT_VIDEO_MAX_TARGETS];
} VidCmdTargets;

typedef struct VPACKED {
    uint32_t hwnd;
    int32_t  x;      /* Live DWMWA_EXTENDED_FRAME_BOUNDS left in Windows desktop coords */
    int32_t  y;      /* Live DWMWA_EXTENDED_FRAME_BOUNDS top in Windows desktop coords */
    uint32_t w;
    uint32_t h;
    uint32_t stride;
    /* Followed by h * stride bytes of BGRX32 pixels (top-down) */
} VidMsgFrame;

#ifdef _MSC_VER
#pragma pack(pop)
#endif

#endif
