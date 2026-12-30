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

#include "Colour.hpp"
#include "Framebuffer.hpp"

void WriteToFrameBuffer(FrameBuffer* fb, uint64_t x, uint64_t y, Colour& colour) {
    uint64_t raw_colour = colour.Render(fb->pixform);
    switch (fb->pixform) {
    case PixelFormat::RGB565: {
        uint16_t* pixel16 = (uint16_t*)((uint64_t)fb->baseAddr + (y * fb->pitch) + (x * 2));
        *pixel16 = raw_colour;
        break;
    }
    case PixelFormat::ARGB8888:
    case PixelFormat::XRGB8888:
    case PixelFormat::BGRA8888:
    case PixelFormat::BGRX8888:
    case PixelFormat::RGBA8888:
    case PixelFormat::RGBX8888: {
        uint32_t* pixel32 = (uint32_t*)((uint64_t)fb->baseAddr + (y * fb->pitch) + (x * 4));
        *pixel32 = raw_colour;
        break;
    }
    default:
        break;
    }
}

void WriteToFrameBuffer(FrameBuffer* fb, uint64_t x, uint64_t y, uint8_t r, uint8_t g, uint8_t b) {
    Colour c(r, g, b);
    WriteToFrameBuffer(fb, x, y, c);
}

void ClearFrameBuffer(FrameBuffer* fb, Colour& colour) {
    for (uint64_t y = 0; y < fb->height; y++) {
        for (uint64_t x = 0; x < fb->width; x++)
            WriteToFrameBuffer(fb, x, y, colour);
    }
}
