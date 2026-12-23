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

#include "../FBVideo/FBDisplay.hpp"

namespace Video {

    BGADisplay::BGADisplay(uint64_t id) : FBDisplay(id) {

    }

    BGADisplay::~BGADisplay() {

    }

    int BGADisplay::Init() {
        return FBDisplay::Init();
    }

    int BGADisplay::ProgramScanout(FrameBuffer& geometry, uint64_t offset, bool testOnly) {
        BGAVideoDevice* device = static_cast<BGAVideoDevice*>(GetDevice());
        if (device == nullptr)
            return -ENODEV;
        return device->ProgramMode(geometry, offset, testOnly);
    }

}