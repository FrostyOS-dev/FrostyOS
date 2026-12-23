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

#ifndef _FRAMEBUFFER_HPP
#define _FRAMEBUFFER_HPP

#include <stdint.h>

enum class PixelFormat {
    RGB565,
    ARGB8888,
    XRGB8888,
    BGRA8888,
    BGRX8888,
    RGBA8888,
    RGBX8888,
    UNKNOWN
};

struct FrameBuffer {
    void* baseAddr;
    uint64_t width;
    uint64_t height;
    uint64_t pitch;
    PixelFormat pixform;
};

class Colour;

void WriteToFrameBuffer(FrameBuffer* fb, uint64_t x, uint64_t y, Colour& colour);
void WriteToFrameBuffer(FrameBuffer* fb, uint64_t x, uint64_t y, uint8_t r, uint8_t g, uint8_t b);
void ClearFrameBuffer(FrameBuffer* fb, Colour& colour);

#endif /* _FRAMEBUFFER_HPP */