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

#include "EDID.hpp"
#include "ModeList.hpp"
#include "StandardTimings.hpp"

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <util.h>

#include <frostyos/video.h>

namespace Video {
    namespace {
        constexpr size_t ExtensionCountOffset = 126;
        constexpr size_t ChecksumOffset = EDIDBlockSize - 1;

        constexpr size_t DescriptorOffset = 54;
        constexpr size_t DescriptorCount = 4;
        constexpr size_t DescriptorSize = 18;
        constexpr uint8_t DescriptorEstablished3 = 0xF7;
        constexpr uint8_t DescriptorStandard = 0xFA;

        constexpr uint8_t ExtensionCTA = 0x02;
        constexpr uint8_t ExtensionDisplayID = 0x70;
        constexpr uint8_t CTAVideoBlock = 2;
        constexpr uint8_t CTACountOverrideHeader = 0xE2;
        constexpr uint8_t CTACountOverride = 0x78;
        constexpr uint8_t DisplayIDType1Timing = 0x03;
        constexpr uint8_t DisplayIDType7Timing = 0x22;
        constexpr size_t DisplayIDTimingSize = 20;

        struct ModeID {
            uint16_t width, height;
            uint8_t refreshHz;
            bool reduced;
        };

        // clang-format off
        constexpr ModeID g_established[16] = {
            {   0,    0,  0, false}, {   0,    0,  0, false}, { 640,  480, 60, false}, {   0,    0,  0, false},
            { 640,  480, 72, false}, { 640,  480, 75, false}, { 800,  600, 56, false}, { 800,  600, 60, false},
            { 800,  600, 72, false}, { 800,  600, 75, false}, {   0,    0,  0, false}, {   0,    0,  0, false},
            {1024,  768, 60, false}, {1024,  768, 70, false}, {1024,  768, 75, false}, {1280, 1024, 75, false},
        };

        constexpr ModeID g_established3[44] = {
            { 640,  350, 85, false}, { 640,  400, 85, false}, { 720,  400, 85, false}, { 640,  480, 85, false},
            { 848,  480, 60, false}, { 800,  600, 85, false}, {1024,  768, 85, false}, {1152,  864, 75, false},
            {1280,  768, 60, true }, {1280,  768, 60, false}, {1280,  768, 75, false}, {1280,  768, 85, false},
            {1280,  960, 60, false}, {1280,  960, 85, false}, {1280, 1024, 60, false}, {1280, 1024, 85, false},
            {1360,  768, 60, false}, {1440,  900, 60, true }, {1440,  900, 60, false}, {1440,  900, 75, false},
            {1440,  900, 85, false}, {1400, 1050, 60, true }, {1400, 1050, 60, false}, {1400, 1050, 75, false},
            {1400, 1050, 85, false}, {1680, 1050, 60, true }, {1680, 1050, 60, false}, {1680, 1050, 75, false},
            {1680, 1050, 85, false}, {1600, 1200, 60, false}, {1600, 1200, 65, false}, {1600, 1200, 70, false},
            {1600, 1200, 75, false}, {1600, 1200, 85, false}, {1792, 1344, 60, false}, {1792, 1344, 75, false},
            {1856, 1392, 60, false}, {1856, 1392, 75, false}, {1920, 1200, 60, true }, {1920, 1200, 60, false},
            {1920, 1200, 75, false}, {1920, 1200, 85, false}, {1920, 1440, 60, false}, {1920, 1440, 75, false},
        };
        // clang-format on

        uint32_t Read16(const uint8_t* p) {
            return p[0] | static_cast<uint32_t>(p[1]) << 8;
        }

        struct Axis {
            uint32_t active, blank, syncOffset, syncWidth;
        };

        bool MakeTiming(uint32_t clockKHz, const Axis& h, const Axis& v, uint32_t flags, FOSV_ModeTiming* out) {
            const uint32_t htotal = h.active + h.blank;
            const uint32_t vtotal = v.active + v.blank;
            if (clockKHz == 0 || h.active < 64 || v.active < 64 || htotal > UINT16_MAX || vtotal > UINT16_MAX)
                return false;
            if (h.syncWidth == 0 || v.syncWidth == 0 || h.active + h.syncOffset >= htotal || v.active + v.syncOffset >= vtotal)
                return false;

            *out = {};
            out->clockKHz = clockKHz;
            out->hdisplay = static_cast<uint16_t>(h.active);
            out->hsyncStart = static_cast<uint16_t>(h.active + h.syncOffset);
            out->hsyncEnd = static_cast<uint16_t>(MIN(h.active + h.syncOffset + h.syncWidth, htotal)); // some displays overshoot
            out->htotal = static_cast<uint16_t>(htotal);
            out->vdisplay = static_cast<uint16_t>(v.active);
            out->vsyncStart = static_cast<uint16_t>(v.active + v.syncOffset);
            out->vsyncEnd = static_cast<uint16_t>(MIN(v.active + v.syncOffset + v.syncWidth, vtotal));
            out->vtotal = static_cast<uint16_t>(vtotal);
            out->flags = flags;
            return true;
        }

        bool IsDetailedTiming(const uint8_t* d) {
            return Read16(d) != 0;
        }

        bool DecodeDetailedTiming(const uint8_t* d, FOSV_ModeTiming* out) {
            const uint8_t features = d[17];
            if ((features & 0x80) != 0)
                return false;

            const Axis h = {
                d[2] | (d[4] & 0xF0u) << 4,
                d[3] | (d[4] & 0x0Fu) << 8,
                d[8] | (d[11] & 0xC0u) << 2,
                d[9] | (d[11] & 0x30u) << 4
            };
            const Axis v = {
                d[5] | (d[7] & 0xF0u) << 4,
                d[6] | (d[7] & 0x0Fu) << 8,
                (d[10] & 0xF0u) >> 4 | (d[11] & 0x0Cu) << 2,
                (d[10] & 0x0Fu) | (d[11] & 0x03u) << 4
            };

            uint32_t flags = 0;
            if ((features & 0x18) == 0x18) {
                flags |= (features & 0x02) != 0 ? FOSV_MODE_PHSYNC : FOSV_MODE_NHSYNC;
                flags |= (features & 0x04) != 0 ? FOSV_MODE_PVSYNC : FOSV_MODE_NVSYNC;
            }
            return MakeTiming(Read16(d) * 10, h, v, flags, out);
        }

        bool DecodeDisplayIDTiming(const uint8_t* d, uint32_t clockUnitKHz, FOSV_ModeTiming* out) {
            if ((d[3] & 0x10) != 0) // interlaced
                return false;

            const uint32_t clock = (d[0] | static_cast<uint32_t>(d[1]) << 8 | static_cast<uint32_t>(d[2]) << 16) + 1;
            const Axis h = {Read16(d + 4) + 1, Read16(d + 6) + 1, (Read16(d + 8) & 0x7FFF) + 1, Read16(d + 10) + 1};
            const Axis v = {Read16(d + 12) + 1, Read16(d + 14) + 1, (Read16(d + 16) & 0x7FFF) + 1, Read16(d + 18) + 1};
            const uint32_t flags = ((d[9] & 0x80) != 0 ? FOSV_MODE_PHSYNC : FOSV_MODE_NHSYNC)
                | ((d[17] & 0x80) != 0 ? FOSV_MODE_PVSYNC : FOSV_MODE_NVSYNC);
            return MakeTiming(clock * clockUnitKHz, h, v, flags, out);
        }

        class Parser {
        public:
            Parser(const uint8_t* blob, size_t size, EDIDInfo* out) : m_blob(blob), m_blockCount(MIN(size / EDIDBlockSize, EDID_BlockCount(blob, size))), m_out(out) {}

            void Parse() {
                m_digital = (m_blob[20] & 0x80) != 0;
                m_out->widthMM = static_cast<uint16_t>(m_blob[21] * 10);
                m_out->heightMM = static_cast<uint16_t>(m_blob[22] * 10);
                if (m_out->widthMM == 0 || m_out->heightMM == 0) {
                    m_out->widthMM = 0;
                    m_out->heightMM = 0;
                }

                ParseBaseDetailed();
                for (size_t i = 1; i < m_blockCount; i++) {
                    const uint8_t* block = Extension(i);
                    if (block != nullptr && block[0] == ExtensionDisplayID)
                        ParseDisplayID(block);
                    else if (block != nullptr && block[0] == ExtensionCTA)
                        ParseCTADetailed(block);
                }
                for (size_t i = 1; i < m_blockCount; i++) {
                    const uint8_t* block = Extension(i);
                    if (block != nullptr && block[0] == ExtensionCTA)
                        ParseCTAVideo(block);
                }
                ParseBaseStandard();
            }

        private:
            const uint8_t* Extension(size_t index) const {
                const uint8_t* block = m_blob + index * EDIDBlockSize;
                return EDID_IsBlockValid(block) ? block : nullptr;
            }

            void Add(const FOSV_ModeTiming& timing, bool preferred) {
                m_out->modes.Add(timing);
                if (!preferred || m_havePreferred)
                    return;
                const uint32_t index = m_out->modes.FindSimilar(timing);
                m_out->modes.MarkPreferred(index);
                m_havePreferred = index != FOSV_MODE_INDEX_NONE;
            }

            void AddStandard(const ModeID& mode) {
                FOSV_ModeTiming timing;
                if (mode.refreshHz != 0 && GetStandardTiming(mode.width, mode.height, mode.refreshHz, m_digital || mode.reduced, &timing))
                    Add(timing, false);
            }

            void AddStandard(const uint8_t* p) {
                if (p[0] <= 1 || (p[0] == 0x20 && p[1] == 0x20))
                    return;

                const uint32_t width = (p[0] + 31u) * 8;
                uint32_t height = 0;
                switch (p[1] >> 6) {
                case 0:
                    height = m_blob[19] >= 3 ? width * 10 / 16 : width; // was 1:1 before EDID 1.3
                    break;
                case 1:
                    height = width * 3 / 4;
                    break;
                case 2:
                    height = width * 4 / 5;
                    break;
                default:
                    height = width * 9 / 16;
                    break;
                }
                ModeID mode = {static_cast<uint16_t>(width), static_cast<uint16_t>(height), static_cast<uint8_t>((p[1] & 0x3F) + 60), false};

                // 1366 isn't a multiple of 8, so displays round it
                if (mode.refreshHz == 60 && ((width == 1360 && height == 765) || (width == 1368 && height == 769))) {
                    mode.width = 1366;
                    mode.height = 768;
                }
                AddStandard(mode);
            }

            void ParseBaseDetailed() {
                bool preferred = m_blob[19] >= 4 || (m_blob[24] & 0x02) != 0; // always first from EDID 1.4

                for (size_t i = 0; i < DescriptorCount; i++) {
                    const uint8_t* d = m_blob + DescriptorOffset + i * DescriptorSize;
                    FOSV_ModeTiming timing;
                    if (!IsDetailedTiming(d) || !DecodeDetailedTiming(d, &timing))
                        continue;
                    Add(timing, preferred);
                    if (preferred)
                        UseDetailedSize(d);
                    preferred = false;
                }
            }

            void UseDetailedSize(const uint8_t* d) {
                const uint32_t width = d[12] | (d[14] & 0xF0u) << 4;
                const uint32_t height = d[13] | (d[14] & 0x0Fu) << 8;
                if (IsClose(width, m_out->widthMM) && IsClose(height, m_out->heightMM)) {
                    m_out->widthMM = static_cast<uint16_t>(width);
                    m_out->heightMM = static_cast<uint16_t>(height);
                }
            }

            static bool IsClose(uint32_t mm, uint32_t roundedMM) {
                return roundedMM != 0 && mm + 10 >= roundedMM && mm <= roundedMM + 10;
            }

            void ParseBaseStandard() {
                for (size_t i = 0; i < 16; i++) {
                    if ((m_blob[35 + i / 8] & (0x80 >> (i % 8))) != 0)
                        AddStandard(g_established[i]);
                }

                for (size_t i = 38; i < DescriptorOffset; i += 2)
                    AddStandard(m_blob + i);

                for (size_t i = 0; i < DescriptorCount; i++) {
                    const uint8_t* d = m_blob + DescriptorOffset + i * DescriptorSize;
                    if (IsDetailedTiming(d))
                        continue;
                    if (d[3] == DescriptorStandard) {
                        for (size_t j = 5; j < 17; j += 2)
                            AddStandard(d + j);
                    } else if (d[3] == DescriptorEstablished3) {
                        for (size_t j = 0; j < sizeof(g_established3) / sizeof(g_established3[0]); j++) {
                            if ((d[6 + j / 8] & (0x80 >> (j % 8))) != 0)
                                AddStandard(g_established3[j]);
                        }
                    }
                }
            }

            void ParseCTADetailed(const uint8_t* block) {
                if (block[2] < 4)
                    return;
                for (size_t pos = block[2]; pos + DescriptorSize <= ChecksumOffset && IsDetailedTiming(block + pos); pos += DescriptorSize) {
                    FOSV_ModeTiming timing;
                    if (DecodeDetailedTiming(block + pos, &timing))
                        Add(timing, false);
                }
            }

            void ParseCTAVideo(const uint8_t* block) {
                if (block[1] < 3)
                    return;

                const size_t end = MIN(static_cast<size_t>(block[2]), ChecksumOffset);
                size_t pos = 4;
                while (pos < end) {
                    const uint8_t tag = block[pos] >> 5;
                    const size_t length = block[pos] & 0x1F;
                    pos++;
                    if (length > end - pos)
                        return;
                    for (size_t i = 0; tag == CTAVideoBlock && i < length; i++) {
                        const uint8_t code = block[pos + i];
                        // 129 to 192 are codes 1 to 64
                        const uint8_t vic = code > 128 && code <= 192 ? code - 128 : code;
                        FOSV_ModeTiming timing;
                        if (GetCTATiming(vic, &timing))
                            Add(timing, false);
                    }
                    pos += length;
                }
            }

            void ParseDisplayID(const uint8_t* block) {
                const size_t end = MIN(static_cast<size_t>(block[2]) + 5, ChecksumOffset);
                size_t pos = 5;
                while (pos + 3 <= end) {
                    const uint8_t tag = block[pos];
                    const size_t length = block[pos + 2];
                    pos += 3;
                    if (length > end - pos)
                        return;
                    if (tag == DisplayIDType1Timing || tag == DisplayIDType7Timing) {
                        for (size_t i = 0; i + DisplayIDTimingSize <= length; i += DisplayIDTimingSize) {
                            const uint8_t* d = block + pos + i;
                            FOSV_ModeTiming timing;
                            if (DecodeDisplayIDTiming(d, tag == DisplayIDType1Timing ? 10 : 1, &timing))
                                Add(timing, (d[3] & 0x80) != 0);
                        }
                    }
                    pos += length;
                }
            }

            const uint8_t* m_blob;
            size_t m_blockCount;
            EDIDInfo* m_out;
            bool m_digital = false;
            bool m_havePreferred = false;
        };
    }

    bool EDID_IsBlockValid(const uint8_t* block) {
        uint8_t sum = 0;
        for (size_t i = 0; i < EDIDBlockSize; i++)
            sum = static_cast<uint8_t>(sum + block[i]);
        return sum == 0;
    }

    bool EDID_IsBaseBlockValid(const uint8_t* block) {
        constexpr uint8_t header[8] = {0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00};
        for (size_t i = 0; i < sizeof(header); i++) {
            if (block[i] != header[i])
                return false;
        }
        return block[18] == 1 && EDID_IsBlockValid(block);
    }

    size_t EDID_BlockCount(const uint8_t* blob, size_t size) {
        const uint8_t* extension = blob + EDIDBlockSize;
        if (size >= 2 * EDIDBlockSize && blob[ExtensionCountOffset] == 1 && extension[0] == ExtensionCTA && extension[1] >= 3 && extension[2] >= 7
            && extension[4] == CTACountOverrideHeader && extension[5] == CTACountOverride && extension[6] != 0 && EDID_IsBlockValid(extension))
            return static_cast<size_t>(extension[6]) + 1;
        return static_cast<size_t>(blob[ExtensionCountOffset]) + 1;
    }

    int EDID_Parse(const uint8_t* blob, size_t size, EDIDInfo* out) {
        out->widthMM = 0;
        out->heightMM = 0;
        out->modes.Clear();
        if (size < EDIDBlockSize || !EDID_IsBaseBlockValid(blob))
            return -EINVAL;

        Parser(blob, size, out).Parse();
        return ESUCCESS;
    }
}
