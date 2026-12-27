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

#ifndef _HAL_VIDEO_FORMATS_HPP
#define _HAL_VIDEO_FORMATS_HPP

#include <stdint.h>

#include <frostyos/video.h>

#include <Graphics/Framebuffer.hpp>

namespace Video {

#define FOSV_FORMAT_LIST(X) \
    X(RGB565, 2)            \
    X(XRGB8888, 4)          \
    X(ARGB8888, 4)          \
    X(BGRX8888, 4)          \
    X(BGRA8888, 4)          \
    X(RGBX8888, 4)          \
    X(RGBA8888, 4)

    constexpr PixelFormat FormatToPixelFormat(uint32_t fourcc) {
        switch (fourcc) {
#define X(name, bytes) case FOSV_FORMAT_##name: return PixelFormat::name;
            FOSV_FORMAT_LIST(X)
#undef X
        default:
            return PixelFormat::UNKNOWN;
        }
    }

    constexpr uint32_t PixelFormatToFormat(PixelFormat format) {
        switch (format) {
#define X(name, bytes) case PixelFormat::name: return FOSV_FORMAT_##name;
            FOSV_FORMAT_LIST(X)
#undef X
        default:
            return FOSV_FORMAT_INVALID;
        }
    }

    constexpr uint32_t FormatBytesPerPixel(uint32_t fourcc) {
        switch (fourcc) {
#define X(name, bytes) case FOSV_FORMAT_##name: return bytes;
            FOSV_FORMAT_LIST(X)
#undef X
        default:
            return 0;
        }
    }

#undef FOSV_FORMAT_LIST
}

#endif /* _HAL_VIDEO_FORMATS_HPP */