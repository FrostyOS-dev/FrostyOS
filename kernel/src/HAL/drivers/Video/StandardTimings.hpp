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

#ifndef _HAL_VIDEO_STANDARD_TIMINGS_HPP
#define _HAL_VIDEO_STANDARD_TIMINGS_HPP

#include <stdint.h>

#include <frostyos/video.h>

namespace Video {
    FOSV_ModeTiming MakeReducedTiming(uint32_t width, uint32_t height, uint32_t refreshHz);

    bool GetStandardTiming(uint32_t width, uint32_t height, uint32_t refreshHz, bool allowReduced, FOSV_ModeTiming* out);

    bool GetCTATiming(uint8_t vic, FOSV_ModeTiming* out);
}

#endif /* _HAL_VIDEO_STANDARD_TIMINGS_HPP */