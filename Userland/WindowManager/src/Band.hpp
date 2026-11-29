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

#ifndef _WM_BAND_HPP
#define _WM_BAND_HPP

#include <stddef.h>
#include <stdint.h>

namespace WM {
    enum class Band : uint8_t {
        Background,
        Bottom,
        Tiled,
        Floating,
        Top,
        Fullscreen,
        Overlay,
        Count
    };

    constexpr size_t BandCount = static_cast<size_t>(Band::Count);

    struct BandInfo {
        bool raisable;
        bool isLayer;
    };

    constexpr BandInfo GetBandInfo(Band b) {
        switch (b) {
        case Band::Background:
            return {false, true};
        case Band::Bottom:
            return {false, true};
        case Band::Tiled:
            return {false, false}; // cannot be raised as it would reshuffle the layout
        case Band::Floating:
            return {true, false};
        case Band::Top:
            return {false, true};
        case Band::Fullscreen:
            return {true, false};
        case Band::Overlay:
            return {false, true};
        default:
            return {false, false};
        }
    }
}

#endif /* _WM_BAND_HPP */