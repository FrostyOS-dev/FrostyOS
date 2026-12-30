/*
Copyright (©) 2024-2026  Frosty515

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

#ifndef _COLOUR_HPP
#define _COLOUR_HPP

#include <stdint.h>

#include "Framebuffer.hpp"

class Colour {
public:
    Colour() = default;
    Colour(uint8_t r, uint8_t g, uint8_t b) : m_r(r), m_g(g), m_b(b) {}

    inline uint64_t Render(PixelFormat pixform) {
        if (!m_dirty)
            return m_colour;
        switch (pixform) {
        case PixelFormat::RGB565:
            m_colour = (((m_r >> 3) & 0x1F) << 11) | (((m_g >> 2) & 0x3F) << 5) | ((m_b >> 3) & 0x1F);
            break;
        case PixelFormat::ARGB8888:
        case PixelFormat::XRGB8888:
            m_colour = 0xFF000000 | ((m_r & 0xFF) << 16) | ((m_g & 0xFF) << 8) | (m_b & 0xFF);
            break;
        case PixelFormat::BGRA8888:
        case PixelFormat::BGRX8888:
            m_colour = ((m_b & 0xFF) << 24) | ((m_g & 0xFF) << 16) | ((m_r & 0xFF) << 8) | 0xFF;
            break;
        case PixelFormat::RGBA8888:
        case PixelFormat::RGBX8888:
            m_colour = ((m_r & 0xFF) << 24) | ((m_g & 0xFF) << 16) | ((m_b & 0xFF) << 8) | 0xFF;
            break;
        }
        m_dirty = false;
        return m_colour;
    }

    inline uint8_t GetR() const { return m_r; }
    inline uint8_t GetG() const { return m_g; }
    inline uint8_t GetB() const { return m_b; }

    inline void SetR(uint8_t r) {
        m_r = r;
        m_dirty = true;
    }
    inline void SetG(uint8_t g) {
        m_g = g;
        m_dirty = true;
    }
    inline void SetB(uint8_t b) {
        m_b = b;
        m_dirty = true;
    }

private:
    bool m_dirty = true;
    uint64_t m_colour = 0;

    uint8_t m_r = 0;
    uint8_t m_g = 0;
    uint8_t m_b = 0;
};

#endif /* _COLOUR_HPP */