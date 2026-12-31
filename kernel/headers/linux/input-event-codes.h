#ifndef _LINUX_INPUT_EVENT_CODES_H
#define _LINUX_INPUT_EVENT_CODES_H

/*
 * Numbers used by the evdev ABI. Only what Xorg's evdev driver, libevdev and mtdev need to build.
 *
 * libevdev's make-event-names.py parses this file. It only picks up "#define NAME number" at the start of a line, so
 * every *_MAX must be a plain number. Aliases and counts are deliberately written so that it skips them.
 */

/* Event types */
#define EV_SYN       0x00
#define EV_KEY       0x01
#define EV_REL       0x02
#define EV_ABS       0x03
#define EV_MSC       0x04
#define EV_SW        0x05
#define EV_LED       0x11
#define EV_SND       0x12
#define EV_REP       0x14
#define EV_FF        0x15
#define EV_FF_STATUS 0x17
#define EV_MAX       0x1f
#define EV_CNT       (EV_MAX + 1)

/* EV_SYN */
#define SYN_REPORT    0x0
#define SYN_MT_REPORT 0x2
#define SYN_DROPPED   0x3
#define SYN_MAX       0xf

/* EV_KEY: 0x000-0x0ff and 0x160 up are keys, 0x100-0x15f are buttons */
#define KEY_OK  0x160
#define KEY_MAX 0x2ff
#define KEY_CNT (KEY_MAX + 1)

#define BTN_MISC 0x100
#define BTN_0    0x100
#define BTN_2    0x102
#define BTN_3    0x103

#define BTN_MOUSE  0x110
#define BTN_LEFT   0x110
#define BTN_RIGHT  0x111
#define BTN_MIDDLE 0x112
#define BTN_SIDE   0x113

#define BTN_JOYSTICK 0x120

#define BTN_GAMEPAD 0x130
#define BTN_A       (BTN_GAMEPAD + 0)
#define BTN_B       (BTN_GAMEPAD + 1)
#define BTN_X       (BTN_GAMEPAD + 3)
#define BTN_Y       (BTN_GAMEPAD + 4)

#define BTN_TOOL_PEN       0x140
#define BTN_TOOL_RUBBER    0x141
#define BTN_TOOL_BRUSH     0x142
#define BTN_TOOL_PENCIL    0x143
#define BTN_TOOL_AIRBRUSH  0x144
#define BTN_TOOL_FINGER    0x145
#define BTN_TOOL_MOUSE     0x146
#define BTN_TOOL_LENS      0x147
#define BTN_TOOL_QUINTTAP  0x148
#define BTN_TOUCH          0x14a
#define BTN_STYLUS         0x14b
#define BTN_STYLUS2        0x14c
#define BTN_TOOL_DOUBLETAP 0x14d
#define BTN_TOOL_TRIPLETAP 0x14e
#define BTN_TOOL_QUADTAP   0x14f

/* EV_REL */
#define REL_X      0x0
#define REL_Y      0x1
#define REL_HWHEEL 0x6
#define REL_DIAL   0x7
#define REL_WHEEL  0x8
#define REL_MAX    0xf
#define REL_CNT    (REL_MAX + 1)

/* EV_ABS: 0x2f up is multitouch */
#define ABS_X              0x00
#define ABS_Y              0x01
#define ABS_PRESSURE       0x18
#define ABS_DISTANCE       0x19
#define ABS_RESERVED       0x2e
#define ABS_MT_SLOT        0x2f
#define ABS_MT_TOUCH_MAJOR 0x30
#define ABS_MT_TOUCH_MINOR 0x31
#define ABS_MT_WIDTH_MAJOR 0x32
#define ABS_MT_WIDTH_MINOR 0x33
#define ABS_MT_ORIENTATION 0x34
#define ABS_MT_POSITION_X  0x35
#define ABS_MT_POSITION_Y  0x36
#define ABS_MT_TOOL_TYPE   0x37
#define ABS_MT_TRACKING_ID 0x39
#define ABS_MT_TOOL_Y      0x3d
#define ABS_MAX            0x3f
#define ABS_CNT            (ABS_MAX + 1)

/* EV_MSC */
#define MSC_MAX 0x7
#define MSC_CNT (MSC_MAX + 1)

/* EV_SW: the parser ignores SW_MAX, so it needs one real code */
#define SW_LID 0x00
#define SW_MAX 0x10
#define SW_CNT (SW_MAX + 1)

/* EV_LED */
#define LED_NUML    0x0
#define LED_CAPSL   0x1
#define LED_SCROLLL 0x2
#define LED_COMPOSE 0x3
#define LED_KANA    0x4
#define LED_MAX     0xf
#define LED_CNT     (LED_MAX + 1)

/* EV_SND */
#define SND_MAX 0x7
#define SND_CNT (SND_MAX + 1)

/* EV_REP */
#define REP_DELAY  0x0
#define REP_PERIOD 0x1
#define REP_MAX    0x1
#define REP_CNT    (REP_MAX + 1)

/* EV_FF */
#define FF_MAX 0x7f
#define FF_CNT (FF_MAX + 1)

/* Device properties */
#define INPUT_PROP_MAX 0x1f
#define INPUT_PROP_CNT (INPUT_PROP_MAX + 1)

/* ABS_MT_TOOL_TYPE values */
#define MT_TOOL_MAX 0xf

#define KEY_F20             190
#define KEY_F21             191
#define KEY_F22             192
#define KEY_F23             193
#define KEY_MICMUTE         248
#define KEY_TOUCHPAD_TOGGLE 0x212
#define KEY_TOUCHPAD_ON     0x213
#define KEY_TOUCHPAD_OFF    0x214
#define ABS_MT_PRESSURE     0x3a
#define ABS_MT_DISTANCE     0x3b

#endif /* _LINUX_INPUT_EVENT_CODES_H */