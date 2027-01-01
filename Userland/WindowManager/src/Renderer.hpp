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

#ifndef _WM_RENDERER_HPP
#define _WM_RENDERER_HPP

#include <stdint.h>
#include <vector>

#include "BandStack.hpp"
#include "Output.hpp"
#include "Rect.hpp"
#include "Region.hpp"

namespace WM {
    struct CursorImage {
        Rect rect; // global coordinates
        const uint32_t* pixels = nullptr; // premultiplied ARGB
    };

    class Renderer {
    public:
        void Paint(Output& o, const BandStack& bands, const CursorImage* cursor, std::vector<WindowObj*>& broken);

    private:
        struct Item {
            WindowObj* window;
            Region visible;
        };

        std::vector<Item> m_plan;
    };
}

#endif /* _WM_RENDERER_HPP */
