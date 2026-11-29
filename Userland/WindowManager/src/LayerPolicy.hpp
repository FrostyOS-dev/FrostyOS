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

#ifndef _WM_LAYER_POLICY_HPP
#define _WM_LAYER_POLICY_HPP

#include <algorithm>
#include <stdint.h>
#include <vector>

#include "LayerArranger.hpp"
#include "Rect.hpp"

namespace WM {
    struct LayerPolicy {
        bool allowAll = true; // development mode: any client can create any layer
        
        std::vector<uint32_t> layerUIDs; // uids allowed to create Background, Bottom and Top layers
        std::vector<uint32_t> overlayUIDs; // uids allowed to create Overlay layers

        int maxExclusivePercent = 50;

        bool Allows(bool credsKnown, uint32_t uid, LayerKind kind) const {
            if (allowAll)
                return true;
            if (!credsKnown)
                return false;
            const std::vector<uint32_t>& list = kind == LayerKind::Overlay ? overlayUIDs : layerUIDs;
            return std::find(list.begin(), list.end(), uid) != list.end();
        }

        int ClampExclusive(int exclusive, uint32_t anchor, const Rect& output) const {
            if (exclusive <= 0)
                return exclusive;
            uint32_t edge = LayerExclusiveEdge(anchor);
            if (edge == 0)
                return exclusive;
            int extent = (edge == LayerAnchor::Top || edge == LayerAnchor::Bottom) ? output.Height() : output.Width();
            int percent = std::clamp(maxExclusivePercent, 0, 100);
            return std::min(exclusive, extent * percent / 100);
        }
    };
}

#endif /* _WM_LAYER_POLICY_HPP */