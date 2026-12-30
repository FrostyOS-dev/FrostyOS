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

#ifndef _HAL_VIDEO_MODE_LIST_HPP
#define _HAL_VIDEO_MODE_LIST_HPP

#include <stdint.h>

#include <frostyos/video.h>

namespace Video {
    // Flags that are part of the timing itself
    constexpr uint32_t ModeTimingFlags = FOSV_MODE_INTERLACED | FOSV_MODE_PHSYNC | FOSV_MODE_NHSYNC | FOSV_MODE_PVSYNC | FOSV_MODE_NVSYNC;

    class ModeList {
    public:
        static constexpr uint32_t MaxModes = 64;

        void Clear();
        bool Add(const FOSV_ModeTiming& timing);
        void MarkPreferred(uint32_t index);
        void Sort();

        uint32_t Count() const;
        const FOSV_ModeTiming* Get(uint32_t index) const;
        const FOSV_ModeTiming* Data() const;

        uint32_t Find(const FOSV_ModeTiming& timing) const;
        uint32_t FindBySize(uint32_t width, uint32_t height) const;
        uint32_t FindSimilar(const FOSV_ModeTiming& timing) const;

    private:
        FOSV_ModeTiming m_modes[MaxModes] = {};
        uint32_t m_count = 0;
    };

    bool SameTiming(const FOSV_ModeTiming& a, const FOSV_ModeTiming& b);
    int CheckTimingShape(const FOSV_ModeTiming& timing);
    uint32_t ComputeRefreshMilliHz(const FOSV_ModeTiming& timing);

    FOSV_ModeTiming MakeNominalTiming(uint32_t width, uint32_t height, uint32_t refreshHz);

    const FOSV_ModeTiming* GetCommonModes(uint32_t* count); // built-in modes without EDID
}

#endif /* _HAL_VIDEO_MODE_LIST_HPP */