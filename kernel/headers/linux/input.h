#ifndef _LINUX_INPUT_H
#define _LINUX_INPUT_H

#include <stdint.h>

#include "input-event-codes.h"

#if __STDC_HOSTED__
#include <sys/time.h>
#else
struct timeval {
    int64_t tv_sec;
    int64_t tv_usec;
};
#endif

struct input_event {
    struct timeval time;
    uint16_t type;
    uint16_t code;
    int32_t value;
};

#define input_event_sec  time.tv_sec
#define input_event_usec time.tv_usec

struct input_id {
    uint16_t bustype; /* BUS_* is left out on purpose, the names clash with Xorg's xf86str.h */
    uint16_t vendor;
    uint16_t product;
    uint16_t version;
};

struct input_absinfo {
    int32_t value;
    int32_t minimum;
    int32_t maximum;
    int32_t fuzz;
    int32_t flat;
    int32_t resolution;
};

/* Request layout: direction in bits 30-31, argument size in bits 16-29, 'E' in bits 8-15, number in bits 0-7 */
#define __EVIOC_W 0x40000000U
#define __EVIOC_R 0x80000000U
#define __EVIOC(dir, nr, size) ((dir) | ((unsigned int)(size) << 16) | 0x4500U | (unsigned int)(nr))

#define EVIOCGVERSION      __EVIOC(__EVIOC_R, 0x01, sizeof(int32_t))
#define EVIOCGID           __EVIOC(__EVIOC_R, 0x02, sizeof(struct input_id))
#define EVIOCGREP          __EVIOC(__EVIOC_R, 0x03, 2 * sizeof(uint32_t))
#define EVIOCGNAME(len)    __EVIOC(__EVIOC_R, 0x06, len)
#define EVIOCGPHYS(len)    __EVIOC(__EVIOC_R, 0x07, len)
#define EVIOCGUNIQ(len)    __EVIOC(__EVIOC_R, 0x08, len)
#define EVIOCGPROP(len)    __EVIOC(__EVIOC_R, 0x09, len)
#define EVIOCGMTSLOTS(len) __EVIOC(__EVIOC_R, 0x0a, len)
#define EVIOCGKEY(len)     __EVIOC(__EVIOC_R, 0x18, len)
#define EVIOCGLED(len)     __EVIOC(__EVIOC_R, 0x19, len)
#define EVIOCGSW(len)      __EVIOC(__EVIOC_R, 0x1b, len)
#define EVIOCGBIT(ev, len) __EVIOC(__EVIOC_R, 0x20 + (ev), len)
#define EVIOCGABS(abs)     __EVIOC(__EVIOC_R, 0x40 + (abs), sizeof(struct input_absinfo))
#define EVIOCSABS(abs)     __EVIOC(__EVIOC_W, 0xc0 + (abs), sizeof(struct input_absinfo))
#define EVIOCGRAB          __EVIOC(__EVIOC_W, 0x90, sizeof(int32_t)) /* the argument itself is the flag, not a pointer */
#define EVIOCSCLOCKID      __EVIOC(__EVIOC_W, 0xa0, sizeof(int32_t))

#endif /* _LINUX_INPUT_H */