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

#ifndef _WM_REGION_HPP
#define _WM_REGION_HPP

#include <array>
#include <span>
#include <stddef.h>

#include "Rect.hpp"

namespace WM {
    class Region {
    public:
        static constexpr size_t MaxRects = 16;

        bool Empty() const { return m_count == 0; }
        void Clear() { m_count = 0; }

        void Add(Rect r);
        bool Subtract(const Rect& r);
        Region Intersect(const Rect& r) const;

        std::span<const Rect> Rects() const { return {m_rects.data(), m_count}; }
        Rect Bounds() const;

    private:
        std::array<Rect, MaxRects> m_rects;
        size_t m_count = 0;
    };
}

#endif /* _WM_REGION_HPP */