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
#include "BGAVideoDevice.hpp"

#include "../Formats.hpp"

#include "../FBVideo/FBDisplay.hpp"

#include <frostyos/video.h>

namespace Video {

    BGADisplay::BGADisplay(uint64_t id) : FBDisplay(id) {

    }

    BGADisplay::~BGADisplay() {

    }

    int BGADisplay::Init() {
        return FBDisplay::Init();
    }

    uint32_t BGADisplay::GetCaps() const {
        return FOSV_DCAP_LINEAR_FB | FOSV_DCAP_MODESET | FOSV_DCAP_CUSTOM_MODES;
    }

    SizeLimits BGADisplay::GetSizeLimits() const {
        return static_cast<BGAVideoDevice*>(GetDevice())->GetSizeLimits();
    }

    uint32_t BGADisplay::GetFormats(FOSV_FormatEntry (&out)[MaxFormats]) const {
        out[0] = {FOSV_FORMAT_XRGB8888, 0, FOSV_MOD_LINEAR};
        out[1] = {FOSV_FORMAT_RGB565, 0, FOSV_MOD_LINEAR};
        return 2;
    }

    bool BGADisplay::ReadEDIDBlock(size_t index, uint8_t* out) {
        BGAVideoDevice* device = static_cast<BGAVideoDevice*>(GetDevice());
        return device != nullptr && device->ReadEDIDBlock(index, out);
    }

    int BGADisplay::ProgramScanout(FrameBuffer& geometry, const FOSV_ModeTiming& timing, uint64_t offset, bool testOnly) {
        (void)timing;

        BGAVideoDevice* device = static_cast<BGAVideoDevice*>(GetDevice());
        if (device == nullptr)
            return -ENODEV;

        const uint64_t size = geometry.width * FormatBytesPerPixel(PixelFormatToFormat(geometry.pixform)) * geometry.height;
        if (offset > GetApertureSize() || size > GetApertureSize() - offset)
            return -ENOSPC;

        return device->ProgramMode(geometry, offset, testOnly);
    }

}