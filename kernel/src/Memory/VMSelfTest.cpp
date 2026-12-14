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

#include "FrameTable.hpp"
#include "PMM.hpp"
#include "VMSelfTest.hpp"

#include <stdint.h>
#include <util.h>

#include <frostyos/asm/vmtest.h>

#define ST_EXPECT(cond) do { if (!(cond)) return __LINE__; } while (0)

namespace VMM {
    namespace {
        constexpr uint64_t FAKE_OWNER = 0xDEAD0000BEEF0000ull; // never a real pointer

        int SelfTestFrameTable() {
            // 1. The frame table and the PMM agree on the free count. Other CPUs may allocate between the reads, so retry.
            bool agreed = false;
            for (int attempt = 0; attempt < 16 && !agreed; attempt++) {
                uint64_t before = g_PMM->GetFreePageCount();
                uint64_t counted = FrameTable::CountState(FrameState::Free);
                uint64_t after = g_PMM->GetFreePageCount();
                agreed = before == after && counted == before;
            }
            ST_EXPECT(agreed);

            // 2. Single pages come out of the PMM as unowned Kernel frames.
            void* pages[64];
            for (int round = 0; round < 8; round++) {
                for (int i = 0; i < 64; i++) {
                    pages[i] = g_PMM->AllocatePage();
                    ST_EXPECT(pages[i] != nullptr);
                    FrameDesc* d = FrameTable::Lookup(reinterpret_cast<uint64_t>(pages[i]));
                    ST_EXPECT(d != nullptr);
                    uint64_t w = FrameTable::LoadWord(*d);
                    ST_EXPECT(FrameTable::StateOf(w) == FrameState::Kernel);
                    ST_EXPECT(d->owner == 0 && d->aux == 0);
                    ST_EXPECT(FrameTable::RefOf(w) == 0 && FrameTable::MapOf(w) == 0);
                    ST_EXPECT((w & FrameBits::FLAGS_MASK) == 0);
                }
                for (int i = 0; i < 64; i++)
                    g_PMM->FreePage(pages[i]);
            }

            // 3. Contiguous allocations mark every frame.
            void* run = g_PMM->AllocatePages(16);
            ST_EXPECT(run != nullptr);
            for (uint64_t i = 0; i < 16; i++) {
                FrameDesc* d = FrameTable::Lookup(reinterpret_cast<uint64_t>(run) + i * PAGE_SIZE);
                ST_EXPECT(d != nullptr && FrameTable::GetState(*d) == FrameState::Kernel);
            }
            g_PMM->FreePages(run, 16);

            // 4. The packed word: fields are independent and a free resets everything.
            void* page = g_PMM->AllocatePage();
            ST_EXPECT(page != nullptr);
            uint64_t phys = reinterpret_cast<uint64_t>(page);
            FrameDesc* d = FrameTable::Lookup(phys);
            ST_EXPECT(d != nullptr);
            FrameTable::Claim(phys, FrameState::Anon, FAKE_OWNER, 0x5678, 1);
            ST_EXPECT(FrameTable::GetState(*d) == FrameState::Anon && d->owner == FAKE_OWNER && d->aux == 0x5678);
            ST_EXPECT(FrameTable::GetRefCount(*d) == 1);
            ST_EXPECT(FrameTable::RefInc(*d) == 2);
            ST_EXPECT(FrameTable::MapInc(*d) == 1);
            ST_EXPECT(FrameTable::RefDec(*d) == 1);
            ST_EXPECT(FrameTable::MapDec(*d) == 0);
            ST_EXPECT(FrameTable::TestAndSetFlag(*d, FrameBits::FLAG_BUSY));
            ST_EXPECT(!FrameTable::TestAndSetFlag(*d, FrameBits::FLAG_BUSY));
            FrameTable::SetFlag(*d, FrameBits::FLAG_DIRTY);
            FrameTable::ClearFlag(*d, FrameBits::FLAG_BUSY);
            ST_EXPECT(FrameTable::HasFlag(*d, FrameBits::FLAG_DIRTY) && !FrameTable::HasFlag(*d, FrameBits::FLAG_BUSY));
            ST_EXPECT(FrameTable::GetRefCount(*d) == 1 && FrameTable::GetMapCount(*d) == 0);
            g_PMM->FreePage(page);
            // free or already reused by another CPU: either way the fake owner must be gone
            ST_EXPECT(__atomic_load_n(&d->owner, __ATOMIC_RELAXED) != FAKE_OWNER);

            return 0;
        }
    }

    int RunSelfTest(uint32_t id) {
        switch (id) {
        case VMT_SELFTEST_FRAMETABLE:
            return SelfTestFrameTable();
        default:
            return -1;
        }
    }
}