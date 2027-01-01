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

#include "PoolAccess.hpp"
#include "Renderer.hpp"
#include "Window.hpp"

#include <algorithm>
#include <stddef.h>

#include <LibWM/Protocol.hpp>

namespace WM {
    namespace P = LibWM::Proto;

    static constexpr uint32_t BackgroundColour = 0xFF203040;
    static constexpr uint32_t LetterboxColour = 0xFF0A0A0A;

    static uint32_t* Row(Output& o, int x, int y) {
        return &o.back[(size_t)(y - o.rect.y0) * o.rect.Width() + (x - o.rect.x0)];
    }

    static void Fill(Output& o, const Rect& r, uint32_t colour) {
        if (r.Empty())
            return;
        for (int y = r.y0; y < r.y1; y++)
            std::fill_n(Row(o, r.x0, y), r.Width(), colour);
    }

    static inline uint32_t BlendPreMul(uint32_t s, uint32_t d) {
        uint32_t a = s >> 24;
        if (a == 255)
            return s;
        if (a == 0)
            return d;
        uint32_t ia = 255 - a;
        auto ch = [&](int sh) {
            uint32_t v = ((s >> sh) & 255) + (((d >> sh) & 255) * ia + 127) / 255;
            return v > 255 ? 255u : v;
        };
        return 0xFF000000 | ch(16) << 16 | ch(8) << 8 | ch(0);
    }

    static bool IsOpaque(const WindowObj& w) {
        return w.current->format == P::XRGB8888;
    }

    static bool DrawWindow(Output& o, const WindowObj& w, const Region& visible) {
        const BufferObj& b = *w.current;
        const Rect content = w.Content();

        const Rect buffer{content.x0, content.y0, content.x0 + (int)b.width, content.y0 + (int)b.height};
        const bool opaque = IsOpaque(w);

        PoolAccess access(*b.pool);
        const uint8_t* base = b.pool->Data() + b.offset;

        for (const Rect& r : visible.Rects()) {
            const Rect covered = buffer.Interset(r);
            if (covered.Empty()) {
                Fill(o, r, LetterboxColour);
                continue;
            }

            Fill(o, {covered.x1, r.y0, r.x1, covered.y1}, LetterboxColour);
            Fill(o, {r.x0, covered.y1, r.x1, r.y1}, LetterboxColour);

            const int width = covered.Width();
            for (int y = covered.y0; y < covered.y1; y++) {
                const uint32_t* src = reinterpret_cast<const uint32_t*>(base + (size_t)(y - content.y0) * b.stride) + (covered.x0 - content.x0);
                uint32_t* dst = Row(o, covered.x0, y);
                if (opaque) {
                    for (int x = 0; x < width; x++)
                        dst[x] = src[x] | 0xFF000000;
                } else {
                    for (int x = 0; x < width; x++)
                        dst[x] = BlendPreMul(src[x], dst[x]);
                }
            }
        }
        return !access.Faulted();
    }

    static void DrawCursor(Output& o, const CursorImage& cursor, const Region& damage) {
        const Region visible = damage.Intersect(cursor.rect);
        for (const Rect& r : visible.Rects()) {
            for (int y = r.y0; y < r.y1; y++) {
                const uint32_t* src = cursor.pixels + (size_t)(y - cursor.rect.y0) * cursor.rect.Width() + (r.x0 - cursor.rect.x0);
                uint32_t* dst = Row(o, r.x0, y);
                for (int x = 0; x < r.Width(); x++)
                    dst[x] = BlendPreMul(src[x], dst[x]);
            }
        }
    }

    void Renderer::Paint(Output& o, const BandStack& bands, const CursorImage* cursor, std::vector<WindowObj*>& broken) {
        const Region damage = o.damage;
        o.damage.Clear();
        if (damage.Empty())
            return;

        Region left = damage;
        m_plan.clear();
        bands.FindTopDown([&](WindowObj* w) {
            if (w->current == nullptr)
                return false;
            Region visible = left.Intersect(w->Content());
            if (visible.Empty())
                return false;
            m_plan.push_back({w, visible});
            if (IsOpaque(*w))
                left.Subtract(w->Content());
            return left.Empty();
        });

        for (const Rect& r : left.Rects())
            Fill(o, r, BackgroundColour);
        for (auto it = m_plan.rbegin(); it != m_plan.rend(); ++it) {
            if (!DrawWindow(o, *it->window, it->visible))
                broken.push_back(it->window);
        }
        if (cursor != nullptr)
            DrawCursor(o, *cursor, damage);

        for (const Rect& r : damage.Rects())
            o.display->Present(o.back.data(), (size_t)o.rect.Width(), r.Moved(-o.rect.x0, -o.rect.y0));
    }
}