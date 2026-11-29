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

#include "LayerArranger.hpp"

#include <algorithm>
#include <numeric>
#include <vector>

namespace WM {
    namespace {
        struct Span {
            int lo, hi;
        };

        Span PlaceAxis(Span bounds, bool anchorLo, bool anchorHi, int size, int marginLo, int marginHi) {
            int avail = bounds.hi - bounds.lo;

            if (anchorLo && anchorHi && size == 0) { // streched between the two margins
                int lo = bounds.lo + marginLo;
                int hi = bounds.hi - marginHi;
                if (hi <= lo)
                    hi = lo + 1;
                return {lo, hi};
            }

            int len = std::clamp(size, 1, std::max(1, avail));
            int lo;
            if (anchorLo && anchorHi)
                lo = bounds.lo + (avail - len) / 2;
            else if (anchorLo)
                lo = bounds.lo + marginLo;
            else if (anchorHi)
                lo = bounds.hi - len - marginHi;
            else
                lo = bounds.lo + (avail - len) / 2;
            lo = std::clamp(lo, bounds.lo, std::max(bounds.lo, bounds.hi - len));
            return {lo, lo + len};
        }
    }

    uint32_t LayerExclusiveEdge(uint32_t a) {
        using namespace LayerAnchor;
        switch (a & All) {
        case Top:
        case Bottom:
        case Left:
        case Right:
            return a;
        case Top | Left | Right:
            return Top;
        case Bottom | Left | Right:
            return Bottom;
        case Left | Top | Bottom:
            return Left;
        case Right | Top | Bottom:
            return Right;
        default:
            return 0;
        }
    }

    bool LayerSpecValid(const LayerSpec& s) {
        using namespace LayerAnchor;
        if ((s.anchor & ~(uint32_t)All) != 0)
            return false;
        bool stretchX = (s.anchor & Left) && (s.anchor & Right);
        bool stretchY = (s.anchor & Top) && (s.anchor & Bottom);

        if (s.width < 0 || s.height < 0 || s.width > MaxLayerSize || s.height > MaxLayerSize)
            return false;
        if (!stretchX && s.width == 0)
            return false;
        if (!stretchY && s.height == 0)
            return false;

        for (int m : {s.margin.left, s.margin.top, s.margin.right, s.margin.bottom}) {
            if (m < 0 || m > MaxLayerSize)
                return false;
        }
        if (s.exclusive < -MaxLayerSize || s.exclusive > MaxLayerSize)
            return false;
        if (s.keyboard > LayerKeyboard::Exclusive)
            return false;
        
        if (s.keyboard == LayerKeyboard::Exclusive && s.kind != LayerKind::Top && s.kind != LayerKind::Overlay)
            return false;
        return true;
    }

    Rect ArrangeLayers(const Rect& output, const std::vector<LayerInput>& layers, std::vector<Rect>& framesOut) {
        using namespace LayerAnchor;
        framesOut.assign(layers.size(), Rect{});

        std::vector<size_t> order(layers.size());
        std::iota(order.begin(), order.end(), size_t{0});
        std::sort(order.begin(), order.end(), [&](size_t a, size_t b) -> bool {
            const LayerSpec& sa = layers[a].spec;
            const LayerSpec& sb = layers[b].spec;
            if (sa.kind != sb.kind)
                return sa.kind > sb.kind;
            if (sa.order != sb.order)
                return sa.order < sb.order;
            return a < b;
        });

        Rect usable = output;
        for (size_t i : order) {
            const LayerSpec& s = layers[i].spec;
            const Rect& bounds = s.exclusive < 0 ? output : usable;

            Span x = PlaceAxis({bounds.x0, bounds.x1}, (s.anchor & Left) != 0, (s.anchor & Right) != 0, s.width, s.margin.left, s.margin.right);
            Span y = PlaceAxis({bounds.y0, bounds.y1}, (s.anchor & Top) != 0, (s.anchor & Bottom) != 0, s.height, s.margin.top, s.margin.bottom);
            framesOut[i] = {x.lo, y.lo, x.hi, y.hi};

            if (s.exclusive <= 0 || !layers[i].mapped)
                continue;
            uint32_t edge = LayerExclusiveEdge(s.anchor);
            if (edge == 0)
                continue;

            Rect next = usable;
            switch (edge) {
            case Top:
                next.y0 += s.exclusive + s.margin.top;
                break;
            case Bottom:
                next.y1 -= s.exclusive + s.margin.bottom;
                break;
            case Left:
                next.x0 += s.exclusive + s.margin.left;
                break;
            case Right:
                next.x1 -= s.exclusive + s.margin.right;
                break;
            }

            if (next.Width() >= MinUsableSize && next.Height() >= MinUsableSize)
                usable = next;
        }
        return usable;
    }
}