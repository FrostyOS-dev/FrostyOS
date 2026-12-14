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
#include "ObjectPages.hpp"
#include "PageMapper.hpp"
#include "Pager.hpp"
#include "PMM.hpp"
#include "VMM.hpp"
#include "VMRegionAllocator.hpp"
#include "VMSelfTest.hpp"

#include <errno.h>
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

        MemoryObject* NewTestObject(uint64_t pages) {
            MemoryObject* obj = CreateMemObj();
            if (obj == nullptr)
                return nullptr;
            obj->pager = g_defaultPager;
            obj->pagerData = nullptr;
            obj->size = pages;
            obj->refCount = 1;
            obj->kind = ObjectKind::Backed;
            return obj;
        }

        bool OwnedBy(uint64_t phys, MemoryObject* obj, uint64_t offset, uint32_t refs) {
            FrameDesc* d = FrameTable::Lookup(phys);
            if (d == nullptr)
                return false;
            uint64_t w = FrameTable::LoadWord(*d);
            return FrameTable::StateOf(w) == FrameState::Backed && d->owner == reinterpret_cast<uint64_t>(obj) && d->aux == offset && FrameTable::RefOf(w) == refs;
        }

        uint64_t ObjRefs(MemoryObject* obj) {
            return __atomic_load_n(&obj->refCount, __ATOMIC_ACQUIRE);
        }

        int SelfTestPinTruncate() {
            MemoryObject* obj = NewTestObject(4);
            ST_EXPECT(obj != nullptr);

            PagePin pins[4];
            ST_EXPECT(PinPage(obj, 0, 0, &pins[0]) == -ENOENT);                       // hole, no create
            ST_EXPECT(PinPage(obj, 4 * PAGE_SIZE, PIN_CREATE, &pins[0]) == -EFAULT);  // past the size
            ST_EXPECT(ObjRefs(obj) == 1);

            for (uint64_t i = 0; i < 4; i++) {
                ST_EXPECT(PinPage(obj, i * PAGE_SIZE, PIN_CREATE, &pins[i]) == 0);
                ST_EXPECT(pins[i].counted);
                ST_EXPECT(OwnedBy(pins[i].phys, obj, i * PAGE_SIZE, 2)); // the index + this pin
            }
            ST_EXPECT(ObjRefs(obj) == 5);

            PagePin again;
            ST_EXPECT(PinPage(obj, 2 * PAGE_SIZE + 100, 0, &again) == 0); // an unaligned offset pins its page
            ST_EXPECT(again.phys == pins[2].phys);
            ST_EXPECT(OwnedBy(pins[2].phys, obj, 2 * PAGE_SIZE, 3));
            UnpinPage(&again);

            uint64_t kept = pins[1].phys;
            UnpinPage(&pins[0]);
            UnpinPage(&pins[2]);
            UnpinPage(&pins[3]);

            TruncateMemoryObject(obj, 0);
            obj->lock.Lock();
            bool empty = obj->pages.IsEmpty();
            obj->lock.Unlock();
            ST_EXPECT(empty);

            FrameDesc* d = FrameTable::Lookup(kept);
            ST_EXPECT(d != nullptr);
            uint64_t w = FrameTable::LoadWord(*d);
            ST_EXPECT(FrameTable::StateOf(w) == FrameState::Backed && d->owner == 0 && d->aux == 0 && FrameTable::RefOf(w) == 1);
            memset(PinAddress(pins[1]), 0xA5, PAGE_SIZE); // the orphan is still ours to use

            UnpinPage(&pins[1]);
            ST_EXPECT(__atomic_load_n(&d->owner, __ATOMIC_RELAXED) != reinterpret_cast<uint64_t>(obj)); // freed (or already reused)
            ST_EXPECT(ObjRefs(obj) == 1);
            ReleaseMemoryObject(obj);
            return 0;
        }

        int SelfTestPinRelease() {
            MemoryObject* obj = NewTestObject(4);
            ST_EXPECT(obj != nullptr);

            PagePin first, last;
            ST_EXPECT(PinPage(obj, 0, PIN_CREATE, &first) == 0);
            ST_EXPECT(PinPage(obj, 3 * PAGE_SIZE, PIN_CREATE, &last) == 0);
            uint64_t p0 = first.phys;
            uint64_t p3 = last.phys;

            ReleaseMemoryObject(obj); // the creator's reference: the pins keep it alive
            ST_EXPECT(ObjRefs(obj) == 2);
            ST_EXPECT(OwnedBy(p0, obj, 0, 2));
            ST_EXPECT(OwnedBy(p3, obj, 3 * PAGE_SIZE, 2));

            UnpinPage(&first);
            ST_EXPECT(ObjRefs(obj) == 1);
            ST_EXPECT(OwnedBy(p0, obj, 0, 1));

            UnpinPage(&last); // the object is destroyed here: do not touch obj after this
            FrameDesc* d0 = FrameTable::Lookup(p0);
            FrameDesc* d3 = FrameTable::Lookup(p3);
            ST_EXPECT(d0 != nullptr && d3 != nullptr);
            ST_EXPECT(__atomic_load_n(&d0->owner, __ATOMIC_RELAXED) != reinterpret_cast<uint64_t>(obj));
            ST_EXPECT(__atomic_load_n(&d3->owner, __ATOMIC_RELAXED) != reinterpret_cast<uint64_t>(obj));
            return 0;
        }

        int SelfTestAnonPin() {
            void* v = g_KVMM->AllocateAnonPages(1, DEFAULT_KALLOC_PHYS_FLAGS);
            ST_EXPECT(v != nullptr);
            uint64_t phys = g_KVMM->GetPageMapper()->GetPhysicalAddr(reinterpret_cast<uint64_t>(v));
            FrameDesc* d = FrameTable::Lookup(phys);
            ST_EXPECT(d != nullptr);
            uint64_t w = FrameTable::LoadWord(*d);
            ST_EXPECT(FrameTable::StateOf(w) == FrameState::AnonKernel && d->owner != 0 && FrameTable::RefOf(w) == 1);

            FrameGet(phys); // legal: the mapping holds the frame
            ST_EXPECT(FrameTable::GetRefCount(*d) == 2);

            ST_EXPECT(g_KVMM->FreePages(v)); // unmaps, drops the Anon
            w = FrameTable::LoadWord(*d);
            ST_EXPECT(FrameTable::StateOf(w) == FrameState::AnonKernel && d->owner == 0 && FrameTable::RefOf(w) == 1);

            FramePut(phys);
            w = FrameTable::LoadWord(*d);
            ST_EXPECT(!(FrameTable::StateOf(w) == FrameState::AnonKernel && __atomic_load_n(&d->owner, __ATOMIC_RELAXED) == 0 && FrameTable::RefOf(w) == 1));
            return 0;
        }

        uint64_t ScratchVA(uint64_t pages) {
            return reinterpret_cast<uint64_t>(g_KVMM->GetAllocator()->AllocatePages(pages));
        }

        void FreeScratch(uint64_t va, uint64_t pages) {
            PageMapper* m = g_KVMM->GetPageMapper();
            m->UnmapRange(va, pages);
            m->InvalidatePages(va, pages, true);
            m->ReclaimTables(va, pages);
            g_KVMM->GetAllocator()->FreePages(reinterpret_cast<void*>(va), pages);
        }

        int SelfTestMapCount() {
            MemoryObject* obj = NewTestObject(2);
            ST_EXPECT(obj != nullptr);
            PagePin a, b;
            ST_EXPECT(PinPage(obj, 0, PIN_CREATE, &a) == 0);
            ST_EXPECT(PinPage(obj, PAGE_SIZE, PIN_CREATE, &b) == 0);
            FrameDesc* da = FrameTable::Lookup(a.phys);
            FrameDesc* db = FrameTable::Lookup(b.phys);
            ST_EXPECT(da != nullptr && db != nullptr);
            ST_EXPECT(FrameTable::GetMapCount(*da) == 0 && FrameTable::GetMapCount(*db) == 0);

            PageMapper* m = g_KVMM->GetPageMapper();
            uint64_t va = ScratchVA(2);
            ST_EXPECT(va != 0);

            ST_EXPECT(m->MapPage(va, a.phys, Protection::READ_WRITE, false, CacheType::DEFAULT));
            ST_EXPECT(m->MapPage(va + PAGE_SIZE, a.phys, Protection::READ_WRITE, false, CacheType::DEFAULT));
            ST_EXPECT(FrameTable::GetMapCount(*da) == 2);
            ST_EXPECT(m->MapPage(va, a.phys, Protection::READ_WRITE, false, CacheType::DEFAULT)); // same frame again
            ST_EXPECT(FrameTable::GetMapCount(*da) == 2);
            ST_EXPECT(m->MapPage(va + PAGE_SIZE, b.phys, Protection::READ_WRITE, false, CacheType::DEFAULT)); // replace
            ST_EXPECT(FrameTable::GetMapCount(*da) == 1 && FrameTable::GetMapCount(*db) == 1);
            m->InvalidatePages(va, 2, true);

            FrameTable::ClearFlag(*da, FrameBits::FLAG_DIRTY | FrameBits::FLAG_REFERENCED);
            *reinterpret_cast<volatile uint8_t*>(va) = 0x5A; // the CPU sets A and D on the PTE

            ST_EXPECT(!m->UnmapPageIfMaps(va, b.phys)); // a different frame is mapped there
            ST_EXPECT(FrameTable::GetMapCount(*da) == 1);
            ST_EXPECT(m->UnmapPageIfMaps(va, a.phys));
            m->InvalidatePages(va, 1, true);
            ST_EXPECT(FrameTable::GetMapCount(*da) == 0);
            ST_EXPECT(FrameTable::HasFlag(*da, FrameBits::FLAG_DIRTY) && FrameTable::HasFlag(*da, FrameBits::FLAG_REFERENCED));
            ST_EXPECT(!m->UnmapPageIfMaps(va, a.phys)); // already gone

            ST_EXPECT(m->UnmapPage(va + PAGE_SIZE));
            ST_EXPECT(FrameTable::GetMapCount(*db) == 0);
            FreeScratch(va, 2);

            ST_EXPECT(*static_cast<volatile uint8_t*>(PinAddress(a)) == 0x5A); // the write went to frame a
            UnpinPage(&a);
            UnpinPage(&b);
            ReleaseMemoryObject(obj);
            return 0;
        }

        int SelfTestRemapKeepsDirty() {
            MemoryObject* obj = NewTestObject(1);
            ST_EXPECT(obj != nullptr);
            PagePin p;
            ST_EXPECT(PinPage(obj, 0, PIN_CREATE, &p) == 0);
            FrameDesc* d = FrameTable::Lookup(p.phys);
            ST_EXPECT(d != nullptr);
            FrameTable::ClearFlag(*d, FrameBits::FLAG_DIRTY | FrameBits::FLAG_REFERENCED);

            PageMapper* m = g_KVMM->GetPageMapper();
            uint64_t va = ScratchVA(1);
            ST_EXPECT(va != 0);
            ST_EXPECT(m->MapPage(va, p.phys, Protection::READ_WRITE, false, CacheType::DEFAULT));
            m->InvalidatePages(va, 1, true);
            *reinterpret_cast<volatile uint8_t*>(va) = 0x11;

            ST_EXPECT(m->RemapPage(va, Protection::READ, false, CacheType::DEFAULT));
            m->InvalidatePages(va, 1, true);
            ST_EXPECT(!FrameTable::HasFlag(*d, FrameBits::FLAG_DIRTY)); // still only recorded in the PTE
            ST_EXPECT(FrameTable::GetMapCount(*d) == 1);

            ST_EXPECT(m->UnmapPage(va));
            m->InvalidatePages(va, 1, true);
            ST_EXPECT(FrameTable::HasFlag(*d, FrameBits::FLAG_DIRTY)); // survived the protection change
            ST_EXPECT(FrameTable::GetMapCount(*d) == 0);

            FreeScratch(va, 1);
            UnpinPage(&p);
            ReleaseMemoryObject(obj);
            return 0;
        }

        int SelfTestAccessed() {
            MemoryObject* obj = NewTestObject(1);
            ST_EXPECT(obj != nullptr);
            PagePin p;
            ST_EXPECT(PinPage(obj, 0, PIN_CREATE, &p) == 0);
            FrameDesc* d = FrameTable::Lookup(p.phys);
            ST_EXPECT(d != nullptr);
            FrameTable::ClearFlag(*d, FrameBits::FLAG_DIRTY | FrameBits::FLAG_REFERENCED);

            PageMapper* m = g_KVMM->GetPageMapper();
            uint64_t va = ScratchVA(1);
            ST_EXPECT(va != 0);
            ST_EXPECT(m->MapPage(va, p.phys, Protection::READ_WRITE, false, CacheType::DEFAULT));
            m->InvalidatePages(va, 1, true);

            volatile uint8_t v = *reinterpret_cast<volatile uint8_t*>(va); // sets A
            (void)v;
            ST_EXPECT(m->TestClearAccessed(va, p.phys));
            ST_EXPECT(!m->TestClearAccessed(va, p.phys));             // cleared, not touched since
            ST_EXPECT(!m->TestClearAccessed(va, p.phys + PAGE_SIZE)); // a frame that is not mapped there
            ST_EXPECT(!m->CleanDirty(va, p.phys));                    // only read so far

            m->InvalidatePages(va, 1, true); // without this the CPU may keep its cached A=1 entry and not set A again
            *reinterpret_cast<volatile uint8_t*>(va) = 0x22;         // sets A and D
            ST_EXPECT(m->TestClearAccessed(va, p.phys));
            ST_EXPECT(m->CleanDirty(va, p.phys));
            ST_EXPECT(FrameTable::HasFlag(*d, FrameBits::FLAG_DIRTY)); // moved to the frame
            ST_EXPECT(!m->CleanDirty(va, p.phys));
            ST_EXPECT(FrameTable::GetMapCount(*d) == 1);             // nothing was unmapped

            ST_EXPECT(m->UnmapPage(va));
            m->InvalidatePages(va, 1, true);
            ST_EXPECT(FrameTable::GetMapCount(*d) == 0);
            FreeScratch(va, 1);
            UnpinPage(&p);
            ReleaseMemoryObject(obj);
            return 0;
        }
    }

    int RunSelfTest(uint32_t id) {
        switch (id) {
        case VMT_SELFTEST_FRAMETABLE:
            return SelfTestFrameTable();
        case VMT_SELFTEST_PIN_TRUNCATE:
            return SelfTestPinTruncate();
        case VMT_SELFTEST_PIN_RELEASE:
            return SelfTestPinRelease();
        case VMT_SELFTEST_ANON_PIN:
            return SelfTestAnonPin();
        case VMT_SELFTEST_MAPCOUNT:
            return SelfTestMapCount();
        case VMT_SELFTEST_REMAP_DIRTY:
            return SelfTestRemapKeepsDirty();
        case VMT_SELFTEST_ACCESSED:
            return SelfTestAccessed();
        default:
            return -1;
        }
    }
}