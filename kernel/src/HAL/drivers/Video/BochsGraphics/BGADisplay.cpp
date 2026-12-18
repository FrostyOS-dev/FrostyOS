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

#include "BGADisplay.hpp"

#include "../VideoDevice.hpp"

#include <errno.h>

namespace Video {

    BGADisplay::BGADisplay(uint64_t id) : FBDisplay(id) {

    }

    BGADisplay::BGADisplay(uint64_t id, const FrameBuffer& framebuffer) : FBDisplay(id, nullptr), m_fb(framebuffer) {
        SetFrameBuffer(&m_fb);
    }

    BGADisplay::~BGADisplay() {

    }

    int BGADisplay::Init() {
        m_info.cap = FOSV_DCAP_LINEAR_FB;
        m_info.modeCount = 1;
        if (m_framebuffer != nullptr) {
            m_info.currentMode.width = m_framebuffer->width;
            m_info.currentMode.height = m_framebuffer->height;
            m_info.currentMode.pitch = m_framebuffer->pitch;
            m_info.currentMode.refreshRate = VIDEO_DEFAULT_REFRESH_RATE;
            m_info.currentMode.pixelClock = VIDEO_DEFAULT_REFRESH_RATE * m_framebuffer->width * m_framebuffer->height;
            m_info.currentMode.pixelFormat = PixelFormatFromFB(m_framebuffer);
            memcpy(&m_info.nativeMode, &m_info.currentMode, sizeof(FOSV_VideoMode));
            m_modes = &m_info.currentMode;
        }
        return ESUCCESS;
    }

}