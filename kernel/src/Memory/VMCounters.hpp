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

#ifndef _VM_COUNTERS_HPP
#define _VM_COUNTERS_HPP

#include <stddef.h>
#include <stdint.h>

#include <frostyos/asm/vmtest.h>

namespace VMM {
    extern VMTCounters g_vmCounters;
    extern uint64_t g_balloonPages;

    void SnapshotCounters(VMTCounters* out);

    void ResetCounters(uint64_t currentFreePages);

    inline void NoteFreeCount(uint64_t freePages) {
        uint64_t cur = __atomic_load_n(&g_vmCounters.minFreeSeen, __ATOMIC_RELAXED);
        while (freePages < cur && !__atomic_compare_exchange_n(&g_vmCounters.minFreeSeen, &cur, freePages, true, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {
        }
    }
}

#define VM_COUNT(field) __atomic_fetch_add(&::VMM::g_vmCounters.field, 1, __ATOMIC_RELAXED)
#define VM_COUNT_ADD(field, n) __atomic_fetch_add(&::VMM::g_vmCounters.field, (n), __ATOMIC_RELAXED)
#define VM_COUNT_SUB(field, n) __atomic_fetch_sub(&::VMM::g_vmCounters.field, (n), __ATOMIC_RELAXED)

#endif /* _VM_COUNTERS_HPP */
