/*
Copyright (©) 2027  Frosty515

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

#ifndef _WM_OUTPUT_HPP
#define _WM_OUTPUT_HPP

#include <stdint.h>
#include <vector>

#include "Rect.hpp"
#include "Region.hpp"

#include "Backends/VideoBackend.hpp"

namespace WM {
    struct Output {
        VideoDisplay* display = nullptr;
        Rect rect;
        Rect usable;
        bool layoutDirty = true;
        std::vector<uint32_t> back;
        Region damage; // global coordinates
    };
}

#endif /* _WM_OUTPUT_HPP */