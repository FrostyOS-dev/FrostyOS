/*
Copyright (©) 2026  Frosty515

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program.  If not, see <https://www.gnu.org/licenses/>.
*/

#ifndef _FROSTYOS_ASM_VIDEO_H
#define _FROSTYOS_ASM_VIDEO_H

#include "types.h"

#define FOSV_ABI_VERSION 1

#define FOSV_FOURCC(a, b, c, d) ((_u32)(a) | ((_u32)(b) << 8) | ((_u32)(c) << 16) | ((_u32)(d) << 24))

#define FOSV_FORMAT_INVALID 0u
#define FOSV_FORMAT_RGB565   FOSV_FOURCC('R', 'G', '1', '6')
#define FOSV_FORMAT_XRGB8888 FOSV_FOURCC('X', 'R', '2', '4')
#define FOSV_FORMAT_ARGB8888 FOSV_FOURCC('A', 'R', '2', '4')
#define FOSV_FORMAT_BGRX8888 FOSV_FOURCC('B', 'X', '2', '4')
#define FOSV_FORMAT_BGRA8888 FOSV_FOURCC('B', 'A', '2', '4')
#define FOSV_FORMAT_RGBX8888 FOSV_FOURCC('R', 'X', '2', '4')
#define FOSV_FORMAT_RGBA8888 FOSV_FOURCC('R', 'A', '2', '4')

#define FOSV_MOD_LINEAR 0ull
#define FOSV_MOD_INVALID 0x00FFFFFFFFFFFFFFull

#define FOSV_DCAP_LINEAR_FB     (1u << 0)
#define FOSV_DCAP_MODESET       (1u << 1)
#define FOSV_DCAP_ACCURATE_TIME (1u << 2) // Timings are real
#define FOSV_DCAP_CUSTOM_MODES  (1u << 3)
#define FOSV_DCAP_EDID          (1u << 4)
#define FOSV_DCAP_HOTPLUG       (1u << 5)

#define FOSV_DSTATE_CONNECTED   (1u << 0)


#define FOSV_MODE_PREFERRED   (1u << 0)
#define FOSV_MODE_SYNTHESIZED (1u << 1)
#define FOSV_MODE_CUSTOM      (1u << 2)
#define FOSV_MODE_INTERLACED  (1u << 3)
#define FOSV_MODE_PHSYNC      (1u << 4)
#define FOSV_MODE_NHSYNC      (1u << 5)
#define FOSV_MODE_PVSYNC      (1u << 6)
#define FOSV_MODE_NVSYNC      (1u << 7)

#define FOSV_MODE_INDEX_NONE 0xFFFFFFFFu

typedef struct FOSV_ModeTiming { // 32 bytes
    _u32 clockKHz;
    _u16 hdisplay, hsyncStart, hsyncEnd, htotal;
    _u16 vdisplay, vsyncStart, vsyncEnd, vtotal;
    _u32 refreshMilliHz;
    _u32 flags;
    _u32 _pad0;
} FOSV_ModeTiming;

typedef struct FOSV_ScanoutLayout { // 32 bytes
    _u32 width, height;
    _u32 pitch;
    _u32 format;
    _u64 modifier;
    _u64 offset;
} FOSV_ScanoutLayout;

typedef struct FOSV_FormatEntry { // 16 bytes
    _u32 format;
    _u32 _pad0;
    _u64 modifier;
} FOSV_FormatEntry;

typedef struct FOSV_CardInfo { // 32 bytes
    _u32 abiVersion;
    _u32 caps;
    _u64 displayMask;
    _u8 driver[16];
} FOSV_CardInfo;

typedef struct FOSV_GrantArg { // 8 bytes
    _u32 fd;
    _u32 flags;
} FOSV_GrantArg;

typedef struct FOSV_DisplayInfo { // 112 bytes
    _u32 caps; // FOSV_DCAP_*
    _u32 state; // FOSV_DSTATE_*
    _u32 generation;
    _u32 modeCount;
    _u32 formatCount;
    _u32 edidSize; // bytes, 0 for no EDID
    _u32 currentModeIndex;
    _u16 widthMM, heightMM;
    _u16 minWidth, minHeight;
    _u16 maxWidth, maxHeight;
    _u64 apertureSize;
    FOSV_ModeTiming currentMode;
    FOSV_ScanoutLayout currentLayout;
} FOSV_DisplayInfo;

typedef struct FOSV_ArrayArg { // 16 bytes
    _u32 count;
    _u32 generation;
    _u64 ptr;
} FOSV_ArrayArg;


#define FOSV_SET_TEST_ONLY     (1u << 0)
#define FOSV_SET_CUSTOM_TIMING (1u << 1)

typedef struct FOSV_SetModeArg { // 96 bytes
    _u32 flags;
    _u32 generation;
    _u32 modeIndex;
    _u32 format;
    _u64 modifier;
    _u64 offset;
    FOSV_ModeTiming timing;
    FOSV_ScanoutLayout layout;
} FOSV_SetModeArg;

#define FOSV_CARD_GET_INFO      0x46564300
#define FOSV_CARD_SET_MASTER    0x46564301
#define FOSV_CARD_DROP_MASTER   0x46564302
#define FOSV_CARD_GRANT_DISPLAY 0x46564303

#define FOSV_GET_DISPLAY_INFO 0x46564400
#define FOSV_GET_MODES        0x46564401
#define FOSV_GET_FORMATS      0x46564402
#define FOSV_GET_EDID         0x46564403
#define FOSV_SET_MODE         0x46564404

#endif /* _FROSTYOS_ASM_VIDEO_H */