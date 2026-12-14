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

#include "VMCounters.hpp"

#include <stddef.h>
#include <stdint.h>

#include <frostyos/asm/vmtest.h>

namespace VMM {
    VMTCounters g_vmCounters = {};
    uint64_t g_balloonPages = 0;

    void SnapshotCounters(VMTCounters* out) {
        const _u64* src = reinterpret_cast<const _u64*>(&g_vmCounters);
        _u64* dst = reinterpret_cast<_u64*>(out);
        for (size_t i = 0; i < sizeof(VMTCounters) / sizeof(_u64); i++)
            dst[i] = __atomic_load_n(&src[i], __ATOMIC_RELAXED);
    }

    void ResetCounters(uint64_t currentFreePages) {
        constexpr size_t dirtyIndex = offsetof(VMTCounters, dirtyFrames) / sizeof(_u64);
        constexpr size_t minIndex = offsetof(VMTCounters, minFreeSeen) / sizeof(_u64);
        _u64* c = reinterpret_cast<_u64*>(&g_vmCounters);
        for (size_t i = 0; i < sizeof(VMTCounters) / sizeof(_u64); i++) {
            if (i == dirtyIndex)
                continue;
            __atomic_store_n(&c[i], i == minIndex ? currentFreePages : 0, __ATOMIC_RELAXED);
        }
    }
}