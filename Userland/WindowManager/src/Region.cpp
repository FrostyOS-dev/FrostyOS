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

#include "Region.hpp"

#include <stdint.h>

namespace WM {
    static int64_t Area(const Rect& r) {
        return (int64_t)r.Width() * r.Height();
    }

    static size_t Cut(const Rect& a, const Rect& b, std::array<Rect, 4>& out) {
        Rect hole = a.Interset(b);
        if (hole.Empty()) {
            out[0] = a;
            return 1;
        }
        const Rect pieces[] = {
            {a.x0, a.y0, a.x1, hole.y0},
            {a.x0, hole.y1, a.x1, a.y1},
            {a.x0, hole.y0, hole.x0, hole.y1},
            {hole.x1, hole.y0, a.x1, hole.y1}
        };
        size_t n = 0;
        for (const Rect& p : pieces) {
            if (!p.Empty())
                out[n++] = p;
        }
        return n;
    }

    void Region::Add(Rect r) {
        if (r.Empty())
            return;

        for (size_t i = 0; i < m_count;) {
            Rect both = m_rects[i];
            both.Add(r);
            if (Area(both) <= Area(m_rects[i]) + Area(r)) {
                r = both;
                m_rects[i] = m_rects[--m_count];
                i = 0;
            } else
                i++;
        }

        Region fresh;
        fresh.m_rects[fresh.m_count++] = r;
        bool fits = true;
        for (const Rect& have : Rects())
            fits = fits && fresh.Subtract(have);

        if (!fits || m_count + fresh.m_count > MaxRects) { // too fragmented
            r.Add(Bounds());
            m_rects[0] = r;
            m_count = 1;
            return;
        }
        for (const Rect& p : fresh.Rects())
            m_rects[m_count++] = p;
    }

    bool Region::Subtract(const Rect& r) {
        Region result;
        for (const Rect& have : Rects()) {
            std::array<Rect, 4> pieces;
            size_t n = Cut(have, r, pieces);
            if (result.m_count + n > MaxRects)
                return false;
            for (size_t i = 0; i < n; i++)
                result.m_rects[result.m_count++] = pieces[i];
        }
        *this = result;
        return true;
    }

    Region Region::Intersect(const Rect& r) const {
        Region result;
        for (const Rect& have : Rects()) {
            Rect common = have.Interset(r);
            if (!common.Empty())
                result.m_rects[result.m_count++] = common;
        }
        return result;
    }

    Rect Region::Bounds() const {
        Rect bounds;
        for (const Rect& r : Rects())
            bounds.Add(r);
        return bounds;
    }
}
