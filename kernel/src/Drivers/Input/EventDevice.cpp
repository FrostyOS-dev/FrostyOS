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

#include "EventDevice.hpp"
#include "InputClient.hpp"
#include "InputEvent.hpp"
#include "Key.hpp"

#include <errno.h>
#include <string.h>

#include <frostyos/input.h>

#include <Scheduling/Event.hpp>
#include <Scheduling/Process.hpp>

#include <SystemCalls/SystemCall.hpp>

// clang-format off
#include <linux/input.h> // must stay last as its REL_* macros would break ones with the same name in InputEvent.hpp
// clang-format on

namespace {
    // Only the kernel needs these
    constexpr int32_t EVDEV_VERSION = 0x010001;
    constexpr uint16_t EVDEV_BUS_HOST = 0x19;

    constexpr uint32_t IOCTL_SIZE_SHIFT = 16;
    constexpr uint32_t IOCTL_SIZE_MASK = 0x3FFF;

    static_assert(sizeof(input_event) == 24);

    // uses values as nothing in userspace needs the macros
    constexpr uint16_t ToEvdevKey(Key key) {
        switch (key) {
        case Key::ESC: return 1;
        case Key::F1: return 59;
        case Key::F2: return 60;
        case Key::F3: return 61;
        case Key::F4: return 62;
        case Key::F5: return 63;
        case Key::F6: return 64;
        case Key::F7: return 65;
        case Key::F8: return 66;
        case Key::F9: return 67;
        case Key::F10: return 68;
        case Key::F11: return 87;
        case Key::F12: return 88;
        case Key::PRTSC: return 99;
        case Key::SCRLK: return 70;
        case Key::PAUSE: return 119;
        case Key::BACKTICK: return 41;
        case Key::ONE: return 2;
        case Key::TWO: return 3;
        case Key::THREE: return 4;
        case Key::FOUR: return 5;
        case Key::FIVE: return 6;
        case Key::SIX: return 7;
        case Key::SEVEN: return 8;
        case Key::EIGHT: return 9;
        case Key::NINE: return 10;
        case Key::ZERO: return 11;
        case Key::HYPHEN: return 12;
        case Key::EQUAL: return 13;
        case Key::BACKSPACE: return 14;
        case Key::INSERT: return 110;
        case Key::HOME: return 102;
        case Key::PAGE_UP: return 104;
        case Key::NUM_LOCK: return 69;
        case Key::NP_FORWARD_SLASH: return 98;
        case Key::NP_ASTERISK: return 55;
        case Key::NP_HYPHEN: return 74;
        case Key::TAB: return 15;
        case Key::Q: return 16;
        case Key::W: return 17;
        case Key::E: return 18;
        case Key::R: return 19;
        case Key::T: return 20;
        case Key::Y: return 21;
        case Key::U: return 22;
        case Key::I: return 23;
        case Key::O: return 24;
        case Key::P: return 25;
        case Key::OPEN_BRACKET: return 26;
        case Key::CLOSE_BRACKET: return 27;
        case Key::BACKSLASH: return 43;
        case Key::DELETE: return 111;
        case Key::END: return 107;
        case Key::PAGE_DOWN: return 109;
        case Key::NP_SEVEN: return 71;
        case Key::NP_EIGHT: return 72;
        case Key::NP_NINE: return 73;
        case Key::NP_PLUS: return 78;
        case Key::CAPS_LOCK: return 58;
        case Key::A: return 30;
        case Key::S: return 31;
        case Key::D: return 32;
        case Key::F: return 33;
        case Key::G: return 34;
        case Key::H: return 35;
        case Key::J: return 36;
        case Key::K: return 37;
        case Key::L: return 38;
        case Key::SEMICOLON: return 39;
        case Key::APOSTROPHE: return 40;
        case Key::ENTER: return 28;
        case Key::NP_FOUR: return 75;
        case Key::NP_FIVE: return 76;
        case Key::NP_SIX: return 77;
        case Key::LEFT_SHIFT: return 42;
        case Key::Z: return 44;
        case Key::X: return 45;
        case Key::C: return 46;
        case Key::V: return 47;
        case Key::B: return 48;
        case Key::N: return 49;
        case Key::M: return 50;
        case Key::COMMA: return 51;
        case Key::DOT: return 52;
        case Key::FORWARD_SLASH: return 53;
        case Key::RIGHT_SHIFT: return 54;
        case Key::UP_ARROW: return 103;
        case Key::NP_ONE: return 79;
        case Key::NP_TWO: return 80;
        case Key::NP_THREE: return 81;
        case Key::NP_ENTER: return 96;
        case Key::LEFT_CTRL: return 29;
        case Key::LEFT_SUPER: return 125;
        case Key::LEFT_ALT: return 56;
        case Key::SPACE: return 57;
        case Key::RIGHT_ALT: return 100;
        case Key::RIGHT_SUPER: return 126;
        case Key::CONTEXT_MENU: return 127;
        case Key::RIGHT_CTRL: return 97;
        case Key::LEFT_ARROW: return 105;
        case Key::DOWN_ARROW: return 108;
        case Key::RIGHT_ARROW: return 106;
        case Key::NP_ZERO: return 82;
        case Key::NP_DOT: return 83;
        case Key::MM_PREVIOUS_TRACK: return 165;
        case Key::MM_NEXT_TRACK: return 163;
        case Key::MM_MUTE: return 113;
        case Key::MM_PLAY: return 164;
        case Key::MM_STOP: return 166;
        case Key::MM_VOLUME_UP: return 115;
        case Key::MM_VOLUME_DOWN: return 114;
        case Key::MM_POWER: return 116;
        case Key::MM_SLEEP: return 142;
        case Key::MM_WAKE: return 143;
        case Key::MM_BROWSER_HOME: return 172;
        case Key::MM_BROWSER_SEARCH: return 217;
        case Key::MM_BROWSER_FAVOURITES: return 156;
        case Key::MM_BROWSER_REFRESH: return 173;
        case Key::MM_BROWSER_STOP: return 128;
        case Key::MM_BROWSER_FORWARD: return 159;
        case Key::MM_BROWSER_BACK: return 158;
        case Key::MM_MY_COMPUTER: return 157;
        case Key::MM_EMAIL: return 155;
        case Key::MM_MEDIA_SELECT: return 226;
        case Key::MOUSE_BTN_LEFT: return 0x110;
        case Key::MOUSE_BTN_RIGHT: return 0x111;
        case Key::MOUSE_BTN_MIDDLE: return 0x112;
        case Key::MOUSE_BTN_FOUR: return 0x113;
        case Key::MOUSE_BTN_FIVE: return 0x114;
        case Key::UNKNOWN: return 0;
        }
        return 0;
    }

    constexpr bool IsKeyTableValid() {
        for (uint32_t i = 0; i < KEY_COUNT; i++) {
            const uint16_t code = ToEvdevKey(static_cast<Key>(i));
            if (static_cast<Key>(i) == Key::UNKNOWN)
                continue;
            if (code == 0 || code > KEY_MAX)
                return false;
            for (uint32_t j = 0; j < i; j++) {
                if (ToEvdevKey(static_cast<Key>(j)) == code)
                    return false;
            }
        }
        return true;
    }
    static_assert(IsKeyTableValid());

    constexpr bool IsMouseButton(Key key) {
        return key >= Key::MOUSE_BTN_LEFT && key <= Key::MOUSE_BTN_FIVE;
    }

    template <size_t Bits>
    struct Bitmap {
        uint8_t bytes[(Bits + 63) / 64 * 8];

        constexpr void Set(uint32_t bit) { bytes[bit >> 3] = static_cast<uint8_t>(bytes[bit >> 3] | (1u << (bit & 7))); }
    };

    constexpr Bitmap<EV_CNT> MakeTypes(bool mouse) {
        Bitmap<EV_CNT> map = {};
        map.Set(EV_SYN);
        map.Set(EV_KEY);
        if (mouse)
            map.Set(EV_REL);
        return map;
    }

    constexpr Bitmap<KEY_CNT> MakeKeys(bool mouse) {
        Bitmap<KEY_CNT> map = {};
        for (uint32_t i = 0; i < KEY_COUNT; i++) {
            const Key key = static_cast<Key>(i);
            if (key != Key::UNKNOWN && IsMouseButton(key) == mouse)
                map.Set(ToEvdevKey(key));
        }
        return map;
    }

    constexpr Bitmap<REL_CNT> MakeAxes(bool mouse) {
        Bitmap<REL_CNT> map = {};
        if (mouse) {
            map.Set(REL_X);
            map.Set(REL_Y);
            map.Set(REL_WHEEL);
            map.Set(REL_HWHEEL);
        }
        return map;
    }

    struct Capabilities {
        const char* name;
        Bitmap<EV_CNT> types;
        Bitmap<KEY_CNT> keys;
        Bitmap<REL_CNT> axes;
    };

    constexpr Capabilities g_keyboardCaps = {"FrostyOS Keyboard", MakeTypes(false), MakeKeys(false), MakeAxes(false)};
    constexpr Capabilities g_mouseCaps = {"FrostyOS Mouse", MakeTypes(true), MakeKeys(true), MakeAxes(true)};

    constexpr Bitmap<FF_CNT> g_noBits = {};

    bool Translate(const FOSI_Event& in, input_event* out) {
        out->time.tv_sec = in.tv_sec;
        out->time.tv_usec = in.tv_nsec / 1000;
        out->value = static_cast<int32_t>(in.value);

        switch (in.type) {
        case FOSI_ET_KEY:
            out->type = EV_KEY;
            out->code = ToEvdevKey(static_cast<Key>(in.code));
            return out->code != 0;
        case FOSI_ET_REL:
            out->type = EV_REL;
            switch (in.code) {
            case FOSI_REL_X:
                out->code = REL_X;
                return true;
            case FOSI_REL_Y:
                out->code = REL_Y;
                return true;
            case FOSI_REL_WHEEL:
                out->code = REL_WHEEL;
                return true;
            case FOSI_REL_HWHEEL:
                out->code = REL_HWHEEL;
                return true;
            }
            return false;
        case FOSI_ET_SYN:
            out->type = EV_SYN;
            out->code = in.code == FOSI_SYN_DROPPED ? SYN_DROPPED : SYN_REPORT;
            return true;
        }
        return false;
    }

    int Reply(void* arg, size_t len, const void* data, size_t size, int* result, Process* proc) {
        const size_t n = size < len ? size : len;
        if (!UserWrite(arg, data, n, proc))
            return EFAULT;
        *result = static_cast<int>(n);
        return ESUCCESS;
    }

    bool IsHungUp(InputClient* client) {
        return client->PollReady(POLLHUP) != 0;
    }
}

EventDevice::EventDevice(Input::EventSourceID source, Input::EventSourceType type) : m_source(source), m_type(type), m_refCount(1) {
}

int EventDevice::OpenFile(int flags, const Credential& cred, void** priv) {
    *priv = nullptr;
    if (Input::g_EventManager == nullptr)
        return -ENODEV;

    InputClient* client = new InputClient();
    if (client == nullptr)
        return -ENOMEM;

    int rc = Input::g_EventManager->AttachClient(m_source, client);
    if (rc < 0) {
        delete client;
        return rc;
    }

    *priv = client;
    return ESUCCESS;
}

int EventDevice::CloseFile(void* priv, int flags, const Credential& cred) {
    InputClient* client = static_cast<InputClient*>(priv);
    if (client == nullptr)
        return ESUCCESS;

    if (Input::g_EventManager != nullptr)
        Input::g_EventManager->DetachClient(client);
    delete client;
    return ESUCCESS;
}

int EventDevice::ReadFile(void* priv, void* out, size_t size, int flags, uint64_t offset, size_t* bytesRead, const Credential& cred) {
    *bytesRead = 0;
    InputClient* client = static_cast<InputClient*>(priv);
    if (client == nullptr)
        return -EBADF;
    if (size == 0)
        return ESUCCESS;
    if (size < sizeof(input_event))
        return -EINVAL;

    uint8_t* dst = static_cast<uint8_t*>(out);
    return client->Drain(size / sizeof(input_event), flags, [&](const FOSI_Event& in) {
        input_event ev;
        if (!Translate(in, &ev))
            return;
        memcpy(dst + *bytesRead, &ev, sizeof(input_event));
        *bytesRead += sizeof(input_event);
    });
}

int EventDevice::WriteFile(void* priv, const void* in, size_t size, int flags, uint64_t offset, size_t* bytesWritten, const Credential& cred) {
    *bytesWritten = 0;
    InputClient* client = static_cast<InputClient*>(priv);
    if (client == nullptr)
        return -EBADF;
    if (IsHungUp(client))
        return -ENODEV;
    if (size == 0)
        return ESUCCESS;
    if (size < sizeof(input_event))
        return -EINVAL;

    // ignore writes for now
    *bytesWritten = size - size % sizeof(input_event);
    return ESUCCESS;
}

int EventDevice::IoctlFile(void* priv, size_t op, void* arg, int* result, Process* proc, const Credential& cred) {
    InputClient* client = static_cast<InputClient*>(priv);
    if (client == nullptr || Input::g_EventManager == nullptr)
        return EBADF;

    const uint32_t cmd = static_cast<uint32_t>(op);
    if (((cmd >> 8) & 0xFF) != 'E')
        return ENOTTY;
    if (IsHungUp(client))
        return ENODEV;

    switch (cmd) {
    case EVIOCGVERSION:
        if (!UserWrite(arg, &EVDEV_VERSION, sizeof(EVDEV_VERSION), proc))
            return EFAULT;
        *result = 0;
        return ESUCCESS;
    case EVIOCGID: {
        const input_id id = {EVDEV_BUS_HOST, 0, 0, 0};
        if (!UserWrite(arg, &id, sizeof(id), proc))
            return EFAULT;
        *result = 0;
        return ESUCCESS;
    }
    case EVIOCGRAB: {
        int rc = Input::g_EventManager->SetClaim(client, arg != nullptr, proc);
        if (rc < 0)
            return -rc;
        *result = 0;
        return ESUCCESS;
    }
    }

    const Capabilities& caps = m_type == Input::EventSourceType::Mouse ? g_mouseCaps : g_keyboardCaps;
    const size_t len = (cmd >> IOCTL_SIZE_SHIFT) & IOCTL_SIZE_MASK;

    switch (cmd & ~(IOCTL_SIZE_MASK << IOCTL_SIZE_SHIFT)) {
    case EVIOCGNAME(0):
        return Reply(arg, len, caps.name, strlen(caps.name) + 1, result, proc);
    case EVIOCGPHYS(0):
    case EVIOCGUNIQ(0):
        return ENOENT;
    case EVIOCGBIT(0, 0):
        return Reply(arg, len, caps.types.bytes, sizeof(caps.types.bytes), result, proc);
    case EVIOCGBIT(EV_KEY, 0):
        return Reply(arg, len, caps.keys.bytes, sizeof(caps.keys.bytes), result, proc);
    case EVIOCGBIT(EV_REL, 0):
        return Reply(arg, len, caps.axes.bytes, sizeof(caps.axes.bytes), result, proc);
    case EVIOCGBIT(EV_FF, 0):
        return Reply(arg, len, g_noBits.bytes, sizeof(g_noBits.bytes), result, proc);
    case EVIOCGBIT(EV_ABS, 0):
    case EVIOCGBIT(EV_MSC, 0):
    case EVIOCGBIT(EV_SW, 0):
    case EVIOCGBIT(EV_LED, 0):
    case EVIOCGBIT(EV_SND, 0):
    case EVIOCGPROP(0):
    case EVIOCGLED(0):
    case EVIOCGSW(0):
        return Reply(arg, len, g_noBits.bytes, sizeof(uint64_t), result, proc);
    case EVIOCGKEY(0): {
        FOSI_KeyState state;
        int rc = Input::g_EventManager->GetKeyState(client, &state);
        if (rc < 0)
            return -rc;
        Bitmap<KEY_CNT> down = {};
        for (uint32_t i = 0; i < KEY_COUNT; i++) {
            if (((state.bits[i >> 3] >> (i & 7)) & 1) != 0)
                down.Set(ToEvdevKey(static_cast<Key>(i)));
        }
        return Reply(arg, len, down.bytes, sizeof(down.bytes), result, proc);
    }
    }
    return EINVAL;
}

EventWaitQueue* EventDevice::GetPollQueueFile(void* priv, uint32_t events) {
    InputClient* client = static_cast<InputClient*>(priv);
    return client != nullptr ? client->GetWaitQueue() : nullptr;
}

uint32_t EventDevice::PollReadyFile(void* priv, uint32_t events) {
    InputClient* client = static_cast<InputClient*>(priv);
    return client != nullptr ? client->PollReady(events) : POLLNVAL;
}

void EventDevice::Retain() {
    __atomic_fetch_add(&m_refCount, 1, __ATOMIC_RELAXED);
}

void EventDevice::Release() {
    if (__atomic_sub_fetch(&m_refCount, 1, __ATOMIC_ACQ_REL) == 0)
        delete this;
}
