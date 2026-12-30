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

#ifndef _WM_LAYER_ARRANGER_HPP
#define _WM_LAYER_ARRANGER_HPP

#include <stdint.h>
#include <vector>

#include "Rect.hpp"

namespace WM {
    namespace LayerAnchor {
        enum : uint32_t {
            Top    = 1,
            Bottom = 2,
            Left   = 4,
            Right  = 8,
            All    = 15
        };
    }

    enum class LayerKind : uint8_t {
        Background,
        Bottom,
        Top,
        Overlay
    }; // back to front

    constexpr int MaxLayerSize = 8192;
    constexpr int MinUsableSize = 64;

    struct LayerSpec {
        LayerKind kind = LayerKind::Top;
        uint32_t anchor = 0;
        int width = 0, height = 0;
        Insets margin;
        int exclusive = 0;
        uint32_t keyboard = 0;
        uint32_t requestedOutput = 0xFFFFFFFF;
        uint64_t order = 0;
    };

    struct LayerInput {
        LayerSpec spec;
        bool mapped = false;
    };

    namespace LayerKeyboard {
        enum : uint32_t {
            None      = 0,
            OnDemand  = 1,
            Exclusive = 2
        };
    }

    uint32_t LayerExclusiveEdge(uint32_t anchor);

    bool LayerSpecValid(const LayerSpec& s);

    Rect ArrangeLayers(const Rect& output, const std::vector<LayerInput>& layers, std::vector<Rect>& framesOut);
}

#endif /* _WM_LAYER_ARRANGER_HPP */