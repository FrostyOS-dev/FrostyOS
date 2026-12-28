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

#ifndef _BGA_DISPLAY_HPP
#define _BGA_DISPLAY_HPP

#include "../FBVideo/FBDisplay.hpp"

namespace Video {
    class BGADisplay final : public FBDisplay {
    public:
        BGADisplay(uint64_t id);
        ~BGADisplay() override;

        int Init() override;
        uint32_t GetCaps() const override;

    protected:
        SizeLimits GetSizeLimits() const override;
        uint32_t GetFormats(FOSV_FormatEntry (&out)[MaxFormats]) const override;

        bool ReadEDIDBlock(size_t index, uint8_t* out) override;

        int ProgramScanout(FrameBuffer& geometry, const FOSV_ModeTiming& timing, uint64_t offset, bool testOnly) override;
    };
}

#endif /* _BGA_DISPLAY_HPP */