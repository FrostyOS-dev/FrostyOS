#ifndef _LINUX_FB_H
#define _LINUX_FB_H

// Only required portion of linux/fb.h

#include <linux/types.h>

#define FBIOGET_VSCREENINFO 0x4600
#define FBIOPUT_VSCREENINFO 0x4601
#define FBIOGET_FSCREENINFO 0x4602
#define FBIOGETCMAP         0x4604
#define FBIOPUTCMAP         0x4605
#define FBIOPAN_DISPLAY     0x4606
#define FBIOBLANK           0x4611
#define FBIO_WAITFORVSYNC   0x40044620 /* _IOW('F',0x20,__u32) */

#define FB_TYPE_PACKED_PIXELS 0

#define FB_VISUAL_TRUECOLOR   2
#define FB_VISUAL_DIRECTCOLOR 4

#define FB_ACCEL_NONE         0
#define FB_ACTIVATE_NOW 0
#define FB_ACTIVATE_TEST 2
#define FB_ACTIVATE_MASK 15

#define FB_VMODE_NONINTERLACED 0
#define FB_VMODE_INTERLACED 1
#define FB_VMODE_DOUBLE 2
#define FB_VMODE_MASK 255

#define FB_BLANK_UNBLANK 0   /* NORMAL=1, VSYNC_SUSPEND=2, HSYNC_SUSPEND=3, POWERDOWN=4 */

#define FB_SYNC_HOR_HIGH_ACT 1
#define FB_SYNC_VERT_HIGH_ACT 2
#define FB_SYNC_EXT 4
#define FB_SYNC_COMP_HIGH_ACT 8
#define FB_SYNC_BROADCAST 16

struct fb_bitfield { __u32 offset, length, msb_right; };

struct fb_var_screeninfo {          /* 40 x u32 = 160 bytes */
    __u32 xres, yres, xres_virtual, yres_virtual, xoffset, yoffset;
    __u32 bits_per_pixel, grayscale;
    struct fb_bitfield red, green, blue, transp;
    __u32 nonstd, activate, height, width, accel_flags;
    __u32 pixclock, left_margin, right_margin, upper_margin, lower_margin;
    __u32 hsync_len, vsync_len, sync, vmode, rotate, colorspace;
    __u32 reserved[4];
};

struct fb_fix_screeninfo {
    char id[16];
    unsigned long smem_start;
    __u32 smem_len, type, type_aux, visual;
    __u16 xpanstep, ypanstep, ywrapstep;
    __u32 line_length;
    unsigned long mmio_start;
    __u32 mmio_len, accel;
    __u16 capabilities, reserved[2];
};

struct fb_cmap {
    __u32 start, len;
    __u16 *red, *green, *blue, *transp;
};

#endif /* _LINUX_FB_H */