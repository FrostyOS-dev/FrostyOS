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

#include "StandardTimings.hpp"

#include <stdint.h>

#include <frostyos/video.h>

namespace Video {
    namespace {
        constexpr uint32_t PP = FOSV_MODE_PHSYNC | FOSV_MODE_PVSYNC;
        constexpr uint32_t PN = FOSV_MODE_PHSYNC | FOSV_MODE_NVSYNC;
        constexpr uint32_t NP = FOSV_MODE_NHSYNC | FOSV_MODE_PVSYNC;
        constexpr uint32_t NN = FOSV_MODE_NHSYNC | FOSV_MODE_NVSYNC;

#define TIMING(clock, hd, hss, hse, ht, vd, vss, vse, vt, sync) {clock, hd, hss, hse, ht, vd, vss, vse, vt, 0, FOSV_MODE_SYNTHESIZED | sync, 0}

        struct DMTEntry {
            uint8_t refreshHz;
            bool reduced;
            FOSV_ModeTiming timing;
        };

        // clang-format off
        // without interlaced modes and modes that an EDID can't refer to
        constexpr DMTEntry g_dmtTimings[] = {
            { 85, false, TIMING(  31500,  640,  672,  736,  832,  350,  382,  385,  445, PN)},
            { 85, false, TIMING(  31500,  640,  672,  736,  832,  400,  401,  404,  445, NP)},
            { 85, false, TIMING(  35500,  720,  756,  828,  936,  400,  401,  404,  446, NP)},
            { 60, false, TIMING(  25175,  640,  656,  752,  800,  480,  490,  492,  525, NN)},
            { 72, false, TIMING(  31500,  640,  664,  704,  832,  480,  489,  492,  520, NN)},
            { 75, false, TIMING(  31500,  640,  656,  720,  840,  480,  481,  484,  500, NN)},
            { 85, false, TIMING(  36000,  640,  696,  752,  832,  480,  481,  484,  509, NN)},
            { 56, false, TIMING(  36000,  800,  824,  896, 1024,  600,  601,  603,  625, PP)},
            { 60, false, TIMING(  40000,  800,  840,  968, 1056,  600,  601,  605,  628, PP)},
            { 72, false, TIMING(  50000,  800,  856,  976, 1040,  600,  637,  643,  666, PP)},
            { 75, false, TIMING(  49500,  800,  816,  896, 1056,  600,  601,  604,  625, PP)},
            { 85, false, TIMING(  56250,  800,  832,  896, 1048,  600,  601,  604,  631, PP)},
            { 60, false, TIMING(  33750,  848,  864,  976, 1088,  480,  486,  494,  517, PP)},
            { 60, false, TIMING(  65000, 1024, 1048, 1184, 1344,  768,  771,  777,  806, NN)},
            { 70, false, TIMING(  75000, 1024, 1048, 1184, 1328,  768,  771,  777,  806, NN)},
            { 75, false, TIMING(  78750, 1024, 1040, 1136, 1312,  768,  769,  772,  800, PP)},
            { 85, false, TIMING(  94500, 1024, 1072, 1168, 1376,  768,  769,  772,  808, PP)},
            { 75, false, TIMING( 108000, 1152, 1216, 1344, 1600,  864,  865,  868,  900, PP)},
            { 60, false, TIMING(  74250, 1280, 1390, 1430, 1650,  720,  725,  730,  750, PP)},
            { 60, true , TIMING(  79500, 1280, 1344, 1472, 1664,  768,  771,  778,  798, NP)},
            { 75, false, TIMING( 102250, 1280, 1360, 1488, 1696,  768,  771,  778,  805, NP)},
            { 85, false, TIMING( 117500, 1280, 1360, 1496, 1712,  768,  771,  778,  809, NP)},
            { 60, true , TIMING(  83500, 1280, 1352, 1480, 1680,  800,  803,  809,  831, NP)},
            { 75, false, TIMING( 106500, 1280, 1360, 1488, 1696,  800,  803,  809,  838, NP)},
            { 85, false, TIMING( 122500, 1280, 1360, 1496, 1712,  800,  803,  809,  843, NP)},
            { 60, false, TIMING( 108000, 1280, 1376, 1488, 1800,  960,  961,  964, 1000, PP)},
            { 85, false, TIMING( 148500, 1280, 1344, 1504, 1728,  960,  961,  964, 1011, PP)},
            { 60, false, TIMING( 108000, 1280, 1328, 1440, 1688, 1024, 1025, 1028, 1066, PP)},
            { 75, false, TIMING( 135000, 1280, 1296, 1440, 1688, 1024, 1025, 1028, 1066, PP)},
            { 85, false, TIMING( 157500, 1280, 1344, 1504, 1728, 1024, 1025, 1028, 1072, PP)},
            { 60, false, TIMING(  85500, 1360, 1424, 1536, 1792,  768,  771,  777,  795, PP)},
            { 60, false, TIMING(  85500, 1366, 1436, 1579, 1792,  768,  771,  774,  798, PP)},
            { 60, true , TIMING( 121750, 1400, 1488, 1632, 1864, 1050, 1053, 1057, 1089, NP)},
            { 75, false, TIMING( 156000, 1400, 1504, 1648, 1896, 1050, 1053, 1057, 1099, NP)},
            { 85, false, TIMING( 179500, 1400, 1504, 1656, 1912, 1050, 1053, 1057, 1105, NP)},
            { 60, true , TIMING( 106500, 1440, 1520, 1672, 1904,  900,  903,  909,  934, NP)},
            { 75, false, TIMING( 136750, 1440, 1536, 1688, 1936,  900,  903,  909,  942, NP)},
            { 85, false, TIMING( 157000, 1440, 1544, 1696, 1952,  900,  903,  909,  948, NP)},
            { 60, false, TIMING( 108000, 1600, 1624, 1704, 1800,  900,  901,  904, 1000, PP)},
            { 60, false, TIMING( 162000, 1600, 1664, 1856, 2160, 1200, 1201, 1204, 1250, PP)},
            { 65, false, TIMING( 175500, 1600, 1664, 1856, 2160, 1200, 1201, 1204, 1250, PP)},
            { 70, false, TIMING( 189000, 1600, 1664, 1856, 2160, 1200, 1201, 1204, 1250, PP)},
            { 75, false, TIMING( 202500, 1600, 1664, 1856, 2160, 1200, 1201, 1204, 1250, PP)},
            { 85, false, TIMING( 229500, 1600, 1664, 1856, 2160, 1200, 1201, 1204, 1250, PP)},
            { 60, true , TIMING( 146250, 1680, 1784, 1960, 2240, 1050, 1053, 1059, 1089, NP)},
            { 75, false, TIMING( 187000, 1680, 1800, 1976, 2272, 1050, 1053, 1059, 1099, NP)},
            { 85, false, TIMING( 214750, 1680, 1808, 1984, 2288, 1050, 1053, 1059, 1105, NP)},
            { 60, false, TIMING( 204750, 1792, 1920, 2120, 2448, 1344, 1345, 1348, 1394, NP)},
            { 75, false, TIMING( 261000, 1792, 1888, 2104, 2456, 1344, 1345, 1348, 1417, NP)},
            { 60, false, TIMING( 218250, 1856, 1952, 2176, 2528, 1392, 1393, 1396, 1439, NP)},
            { 75, false, TIMING( 288000, 1856, 1984, 2208, 2560, 1392, 1393, 1396, 1500, NP)},
            { 60, false, TIMING( 148500, 1920, 2008, 2052, 2200, 1080, 1084, 1089, 1125, PP)},
            { 60, true , TIMING( 193250, 1920, 2056, 2256, 2592, 1200, 1203, 1209, 1245, NP)},
            { 75, false, TIMING( 245250, 1920, 2056, 2264, 2608, 1200, 1203, 1209, 1255, NP)},
            { 85, false, TIMING( 281250, 1920, 2064, 2272, 2624, 1200, 1203, 1209, 1262, NP)},
            { 60, false, TIMING( 234000, 1920, 2048, 2256, 2600, 1440, 1441, 1444, 1500, NP)},
            { 75, false, TIMING( 297000, 1920, 2064, 2288, 2640, 1440, 1441, 1444, 1500, NP)},
            { 60, false, TIMING( 162000, 2048, 2074, 2154, 2250, 1152, 1153, 1156, 1200, PP)},
        };

        struct CTAEntry {
            uint8_t vic;
            uint8_t alias;
            FOSV_ModeTiming timing;
        };

        // Without interlaced and pixel-repeated modes, 480 and 576p above 60 Hz, and 8K
        constexpr CTAEntry g_ctaTimings[] = {
            {  1,   0, TIMING(  25175,  640,  656,  752,  800,  480,  490,  492,  525, NN)},
            {  2,   3, TIMING(  27000,  720,  736,  798,  858,  480,  489,  495,  525, NN)},
            {  4,  69, TIMING(  74250, 1280, 1390, 1430, 1650,  720,  725,  730,  750, PP)},
            { 16,  76, TIMING( 148500, 1920, 2008, 2052, 2200, 1080, 1084, 1089, 1125, PP)},
            { 17,  18, TIMING(  27000,  720,  732,  796,  864,  576,  581,  586,  625, NN)},
            { 19,  68, TIMING(  74250, 1280, 1720, 1760, 1980,  720,  725,  730,  750, PP)},
            { 31,  75, TIMING( 148500, 1920, 2448, 2492, 2640, 1080, 1084, 1089, 1125, PP)},
            { 32,  72, TIMING(  74250, 1920, 2558, 2602, 2750, 1080, 1084, 1089, 1125, PP)},
            { 33,  73, TIMING(  74250, 1920, 2448, 2492, 2640, 1080, 1084, 1089, 1125, PP)},
            { 34,  74, TIMING(  74250, 1920, 2008, 2052, 2200, 1080, 1084, 1089, 1125, PP)},
            { 41,  70, TIMING( 148500, 1280, 1720, 1760, 1980,  720,  725,  730,  750, PP)},
            { 47,  71, TIMING( 148500, 1280, 1390, 1430, 1650,  720,  725,  730,  750, PP)},
            { 60,  65, TIMING(  59400, 1280, 3040, 3080, 3300,  720,  725,  730,  750, PP)},
            { 61,  66, TIMING(  74250, 1280, 3700, 3740, 3960,  720,  725,  730,  750, PP)},
            { 62,  67, TIMING(  74250, 1280, 3040, 3080, 3300,  720,  725,  730,  750, PP)},
            { 63,  78, TIMING( 297000, 1920, 2008, 2052, 2200, 1080, 1084, 1089, 1125, PP)},
            { 64,  77, TIMING( 297000, 1920, 2448, 2492, 2640, 1080, 1084, 1089, 1125, PP)},
            { 79,   0, TIMING(  59400, 1680, 3040, 3080, 3300,  720,  725,  730,  750, PP)},
            { 80,   0, TIMING(  59400, 1680, 2908, 2948, 3168,  720,  725,  730,  750, PP)},
            { 81,   0, TIMING(  59400, 1680, 2380, 2420, 2640,  720,  725,  730,  750, PP)},
            { 82,   0, TIMING(  82500, 1680, 1940, 1980, 2200,  720,  725,  730,  750, PP)},
            { 83,   0, TIMING(  99000, 1680, 1940, 1980, 2200,  720,  725,  730,  750, PP)},
            { 84,   0, TIMING( 165000, 1680, 1740, 1780, 2000,  720,  725,  730,  825, PP)},
            { 85,   0, TIMING( 198000, 1680, 1740, 1780, 2000,  720,  725,  730,  825, PP)},
            { 86,   0, TIMING(  99000, 2560, 3558, 3602, 3750, 1080, 1084, 1089, 1100, PP)},
            { 87,   0, TIMING(  90000, 2560, 3008, 3052, 3200, 1080, 1084, 1089, 1125, PP)},
            { 88,   0, TIMING( 118800, 2560, 3328, 3372, 3520, 1080, 1084, 1089, 1125, PP)},
            { 89,   0, TIMING( 185625, 2560, 3108, 3152, 3300, 1080, 1084, 1089, 1125, PP)},
            { 90,   0, TIMING( 198000, 2560, 2808, 2852, 3000, 1080, 1084, 1089, 1100, PP)},
            { 91,   0, TIMING( 371250, 2560, 2778, 2822, 2970, 1080, 1084, 1089, 1250, PP)},
            { 92,   0, TIMING( 495000, 2560, 3108, 3152, 3300, 1080, 1084, 1089, 1250, PP)},
            { 93, 103, TIMING( 297000, 3840, 5116, 5204, 5500, 2160, 2168, 2178, 2250, PP)},
            { 94, 104, TIMING( 297000, 3840, 4896, 4984, 5280, 2160, 2168, 2178, 2250, PP)},
            { 95, 105, TIMING( 297000, 3840, 4016, 4104, 4400, 2160, 2168, 2178, 2250, PP)},
            { 96, 106, TIMING( 594000, 3840, 4896, 4984, 5280, 2160, 2168, 2178, 2250, PP)},
            { 97, 107, TIMING( 594000, 3840, 4016, 4104, 4400, 2160, 2168, 2178, 2250, PP)},
            { 98,   0, TIMING( 297000, 4096, 5116, 5204, 5500, 2160, 2168, 2178, 2250, PP)},
            { 99,   0, TIMING( 297000, 4096, 5064, 5152, 5280, 2160, 2168, 2178, 2250, PP)},
            {100,   0, TIMING( 297000, 4096, 4184, 4272, 4400, 2160, 2168, 2178, 2250, PP)},
            {101,   0, TIMING( 594000, 4096, 5064, 5152, 5280, 2160, 2168, 2178, 2250, PP)},
            {102,   0, TIMING( 594000, 4096, 4184, 4272, 4400, 2160, 2168, 2178, 2250, PP)},
            {108, 109, TIMING(  90000, 1280, 2240, 2280, 2500,  720,  725,  730,  750, PP)},
            {110,   0, TIMING(  99000, 1680, 2490, 2530, 2750,  720,  725,  730,  750, PP)},
            {111, 112, TIMING( 148500, 1920, 2558, 2602, 2750, 1080, 1084, 1089, 1125, PP)},
            {113,   0, TIMING( 198000, 2560, 3558, 3602, 3750, 1080, 1084, 1089, 1100, PP)},
            {114, 116, TIMING( 594000, 3840, 5116, 5204, 5500, 2160, 2168, 2178, 2250, PP)},
            {115,   0, TIMING( 594000, 4096, 5116, 5204, 5500, 2160, 2168, 2178, 2250, PP)},
            {117, 119, TIMING(1188000, 3840, 4896, 4984, 5280, 2160, 2168, 2178, 2250, PP)},
            {118, 120, TIMING(1188000, 3840, 4016, 4104, 4400, 2160, 2168, 2178, 2250, PP)},
            {121,   0, TIMING( 396000, 5120, 7116, 7204, 7500, 2160, 2168, 2178, 2200, PP)},
            {122,   0, TIMING( 396000, 5120, 6816, 6904, 7200, 2160, 2168, 2178, 2200, PP)},
            {123,   0, TIMING( 396000, 5120, 5784, 5872, 6000, 2160, 2168, 2178, 2200, PP)},
            {124,   0, TIMING( 742500, 5120, 5866, 5954, 6250, 2160, 2168, 2178, 2475, PP)},
            {125,   0, TIMING( 742500, 5120, 6216, 6304, 6600, 2160, 2168, 2178, 2250, PP)},
            {126,   0, TIMING( 742500, 5120, 5284, 5372, 5500, 2160, 2168, 2178, 2250, PP)},
            {127,   0, TIMING(1485000, 5120, 6216, 6304, 6600, 2160, 2168, 2178, 2250, PP)},
            {193,   0, TIMING(1485000, 5120, 5284, 5372, 5500, 2160, 2168, 2178, 2250, PP)},
            {218,   0, TIMING(1188000, 4096, 4896, 4984, 5280, 2160, 2168, 2178, 2250, PP)},
            {219,   0, TIMING(1188000, 4096, 4184, 4272, 4400, 2160, 2168, 2178, 2250, PP)},
        };
        // clang-format on

#undef TIMING
    }

    FOSV_ModeTiming MakeReducedTiming(uint32_t width, uint32_t height, uint32_t refreshHz) {
        constexpr uint32_t MinVBlankNS = 460'000;
        constexpr uint32_t HBlank = 160;
        constexpr uint32_t VFrontPorch = 3;
        constexpr uint32_t MinVBackPorch = 6;
        constexpr uint32_t ClockStepKHz = 250;

        // height of the vsync tells the display the aspect ratio
        uint32_t vsync = 10;
        if (width * 3 == height * 4)
            vsync = 4;
        else if (width * 9 == height * 16)
            vsync = 5;
        else if (width * 10 == height * 16)
            vsync = 6;
        else if (width * 4 == height * 5 || width * 9 == height * 15)
            vsync = 7;

        const uint32_t lineNS = (1'000'000'000 / refreshHz - MinVBlankNS) / height;
        uint32_t vblank = MinVBlankNS / lineNS + 1;
        if (vblank < VFrontPorch + vsync + MinVBackPorch)
            vblank = VFrontPorch + vsync + MinVBackPorch;

        FOSV_ModeTiming t = {};
        t.hdisplay = static_cast<uint16_t>(width);
        t.hsyncStart = static_cast<uint16_t>(width + 48);
        t.hsyncEnd = static_cast<uint16_t>(width + 80);
        t.htotal = static_cast<uint16_t>(width + HBlank);
        t.vdisplay = static_cast<uint16_t>(height);
        t.vsyncStart = static_cast<uint16_t>(height + VFrontPorch);
        t.vsyncEnd = static_cast<uint16_t>(height + VFrontPorch + vsync);
        t.vtotal = static_cast<uint16_t>(height + vblank);
        const uint32_t clockKHz = static_cast<uint32_t>(static_cast<uint64_t>(t.htotal) * t.vtotal * refreshHz / 1000);
        t.clockKHz = clockKHz - clockKHz % ClockStepKHz;
        t.flags = FOSV_MODE_SYNTHESIZED | PN;
        return t;
    }

    bool GetStandardTiming(uint32_t width, uint32_t height, uint32_t refreshHz, bool allowReduced, FOSV_ModeTiming* out) {
        for (const DMTEntry& entry : g_dmtTimings) {
            if (entry.timing.hdisplay != width || entry.timing.vdisplay != height || entry.refreshHz != refreshHz)
                continue;
            *out = allowReduced && entry.reduced ? MakeReducedTiming(width, height, refreshHz) : entry.timing;
            return true;
        }

        if (!allowReduced)
            return false;
        *out = MakeReducedTiming(width, height, refreshHz);
        return true;
    }

    bool GetCTATiming(uint8_t vic, FOSV_ModeTiming* out) {
        if (vic == 0)
            return false;
        for (const CTAEntry& entry : g_ctaTimings) {
            if (entry.vic != vic && entry.alias != vic)
                continue;
            *out = entry.timing;
            return true;
        }
        return false;
    }
}
