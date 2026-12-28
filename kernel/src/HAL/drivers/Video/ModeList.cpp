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

#include "ModeList.hpp"

#include <errno.h>
#include <stdint.h>
#include <util.h>

#include <frostyos/video.h>

namespace Video {
    namespace {
        bool Before(const FOSV_ModeTiming& a, const FOSV_ModeTiming& b) {
            const bool preferredA = (a.flags & FOSV_MODE_PREFERRED) != 0;
            const bool preferredB = (b.flags & FOSV_MODE_PREFERRED) != 0;
            if (preferredA != preferredB)
                return preferredA;
            const uint32_t areaA = static_cast<uint32_t>(a.hdisplay) * a.vdisplay;
            const uint32_t areaB = static_cast<uint32_t>(b.hdisplay) * b.vdisplay;
            if (areaA != areaB)
                return areaA > areaB;
            return a.refreshMilliHz > b.refreshMilliHz;
        }

#define MODE(clock, hd, hss, hse, ht, vd, vss, vse, vt, sync) {clock, hd, hss, hse, ht, vd, vss, vse, vt, 0, FOSV_MODE_SYNTHESIZED | sync, 0}
        constexpr FOSV_ModeTiming g_commonModes[] = {
            MODE( 25175,  640,  656,  752,  800,  480,  490,  492,  525, FOSV_MODE_NHSYNC | FOSV_MODE_NVSYNC),
            MODE( 40000,  800,  840,  968, 1056,  600,  601,  605,  628, FOSV_MODE_PHSYNC | FOSV_MODE_PVSYNC),
            MODE( 65000, 1024, 1048, 1184, 1344,  768,  771,  777,  806, FOSV_MODE_NHSYNC | FOSV_MODE_NVSYNC),
            MODE( 74250, 1280, 1390, 1430, 1650,  720,  725,  730,  750, FOSV_MODE_PHSYNC | FOSV_MODE_PVSYNC),
            MODE(108000, 1280, 1328, 1440, 1688, 1024, 1025, 1028, 1066, FOSV_MODE_PHSYNC | FOSV_MODE_PVSYNC),
            MODE(108000, 1600, 1624, 1704, 1800,  900,  901,  904, 1000, FOSV_MODE_PHSYNC | FOSV_MODE_PVSYNC),
            MODE(148500, 1920, 2008, 2052, 2200, 1080, 1084, 1089, 1125, FOSV_MODE_PHSYNC | FOSV_MODE_PVSYNC),
            MODE(154000, 1920, 1968, 2000, 2080, 1200, 1203, 1209, 1235, FOSV_MODE_PHSYNC | FOSV_MODE_NVSYNC),
        };
#undef MODE
    }

    void ModeList::Clear() {
        m_count = 0;
    }

    bool ModeList::Add(const FOSV_ModeTiming& timing) {
        if (FindSimilar(timing) != FOSV_MODE_INDEX_NONE)
            return true;
        if (m_count >= MaxModes)
            return false;
        FOSV_ModeTiming& mode = m_modes[m_count++];
        mode = timing;
        mode.refreshMilliHz = ComputeRefreshMilliHz(timing);
        mode._pad0 = 0;
        return true;
    }

    void ModeList::MarkPreferred(uint32_t index) {
        if (index < m_count)
            m_modes[index].flags |= FOSV_MODE_PREFERRED;
    }

    void ModeList::Sort() {
        for (uint32_t i = 1; i < m_count; i++) {
            const FOSV_ModeTiming mode = m_modes[i];
            uint32_t j = i;
            for (; j > 0 && Before(mode, m_modes[j - 1]); j--)
                m_modes[j] = m_modes[j - 1];
            m_modes[j] = mode;
        }
    }

    uint32_t ModeList::Count() const {
        return m_count;
    }

    const FOSV_ModeTiming* ModeList::Get(uint32_t index) const {
        return index < m_count ? &m_modes[index] : nullptr;
    }

    const FOSV_ModeTiming* ModeList::Data() const {
        return m_modes;
    }

    uint32_t ModeList::Find(const FOSV_ModeTiming& timing) const {
        for (uint32_t i = 0; i < m_count; i++) {
            if (SameTiming(m_modes[i], timing))
                return i;
        }
        return FOSV_MODE_INDEX_NONE;
    }

    uint32_t ModeList::FindBySize(uint32_t width, uint32_t height) const {
        for (uint32_t i = 0; i < m_count; i++) {
            if (m_modes[i].hdisplay == width && m_modes[i].vdisplay == height)
                return i;
        }
        return FOSV_MODE_INDEX_NONE;
    }

    uint32_t ModeList::FindSimilar(const FOSV_ModeTiming& timing) const {
        const uint32_t refreshHz = (ComputeRefreshMilliHz(timing) + 500) / 1000;
        for (uint32_t i = 0; i < m_count; i++) {
            const FOSV_ModeTiming& mode = m_modes[i];
            if (mode.hdisplay == timing.hdisplay && mode.vdisplay == timing.vdisplay
                && (mode.refreshMilliHz + 500) / 1000 == refreshHz
                && ((mode.flags ^ timing.flags) & FOSV_MODE_INTERLACED) == 0)
                return i;
        }
        return FOSV_MODE_INDEX_NONE;
    }

    bool SameTiming(const FOSV_ModeTiming& a, const FOSV_ModeTiming& b) {
        return a.clockKHz == b.clockKHz
            && a.hdisplay == b.hdisplay && a.hsyncStart == b.hsyncStart && a.hsyncEnd == b.hsyncEnd && a.htotal == b.htotal
            && a.vdisplay == b.vdisplay && a.vsyncStart == b.vsyncStart && a.vsyncEnd == b.vsyncEnd && a.vtotal == b.vtotal
            && (a.flags & ModeTimingFlags) == (b.flags & ModeTimingFlags);
    }

    int CheckTimingShape(const FOSV_ModeTiming& t) {
        if (t.clockKHz == 0 || t.hdisplay == 0 || t.vdisplay == 0)
            return -EINVAL;
        if (t.hsyncStart < t.hdisplay || t.hsyncEnd < t.hsyncStart || t.htotal < t.hsyncEnd)
            return -EINVAL;
        if (t.vsyncStart < t.vdisplay || t.vsyncEnd < t.vsyncStart || t.vtotal < t.vsyncEnd)
            return -EINVAL;
        constexpr uint32_t bothH = FOSV_MODE_PHSYNC | FOSV_MODE_NHSYNC;
        constexpr uint32_t bothV = FOSV_MODE_PVSYNC | FOSV_MODE_NVSYNC;
        if ((t.flags & bothH) == bothH || (t.flags & bothV) == bothV)
            return -EINVAL;
        return ESUCCESS;
    }

    uint32_t ComputeRefreshMilliHz(const FOSV_ModeTiming& t) {
        const uint64_t pixels = static_cast<uint64_t>(t.htotal) * t.vtotal;
        if (pixels == 0)
            return 0;
        uint64_t rate = static_cast<uint64_t>(t.clockKHz) * 1'000'000;
        if ((t.flags & FOSV_MODE_INTERLACED) != 0)
            rate *= 2;
        rate = (rate + pixels / 2) / pixels;
        return static_cast<uint32_t>(MIN(rate, UINT64_C(0xFFFFFFFF)));
    }

    FOSV_ModeTiming MakeNominalTiming(uint32_t width, uint32_t height, uint32_t refreshHz) {
        FOSV_ModeTiming t = {};
        t.hdisplay = static_cast<uint16_t>(width);
        t.hsyncStart = static_cast<uint16_t>(width + 48);
        t.hsyncEnd = static_cast<uint16_t>(width + 80);
        t.htotal = static_cast<uint16_t>(width + 160);
        t.vdisplay = static_cast<uint16_t>(height);
        t.vsyncStart = static_cast<uint16_t>(height + 3);
        t.vsyncEnd = static_cast<uint16_t>(height + 8);
        t.vtotal = static_cast<uint16_t>(height + 8 + height / 32 + 1);
        t.clockKHz = static_cast<uint32_t>(static_cast<uint64_t>(t.htotal) * t.vtotal * refreshHz / 1000);
        t.flags = FOSV_MODE_SYNTHESIZED | FOSV_MODE_PHSYNC | FOSV_MODE_NVSYNC;
        t.refreshMilliHz = ComputeRefreshMilliHz(t);
        return t;
    }

    const FOSV_ModeTiming* GetCommonModes(uint32_t* count) {
        *count = sizeof(g_commonModes) / sizeof(g_commonModes[0]);
        return g_commonModes;
    }
}
