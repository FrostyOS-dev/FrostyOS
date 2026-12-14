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
#include "MemoryMap.hpp"
#include "PagingUtil.hpp"
#include "PMM.hpp"

#include <stdint.h>
#include <string.h>
#include <util.h>

#include <HAL/HAL.hpp>

FrameDesc** g_frameChunks = nullptr;
uint64_t g_frameChunkCount = 0;
bool g_frameTableReady = false;

namespace FrameTable {

    namespace {
        uint64_t g_chunksAllocated = 0;
        uint64_t g_dirBytes = 0;

        bool IsRamType(uint64_t type) {
            return type == MEMORY_MAP_ENTRY_USABLE || type == MEMORY_MAP_ENTRY_BOOTLOADER_RECLAIMABLE || type == MEMORY_MAP_ENTRY_KERNEL_AND_MODULES || type == MEMORY_MAP_ENTRY_ACPI_RECLAIMABLE;
        }

        const char* const g_stateNames[FRAME_STATE_COUNT] = {
            "unmanaged", "free", "kernel", "anon", "backed", "pagetable", "reserved", "kernel-anon"
        };
    }

    bool Init(MemoryMapEntry** memoryMap, uint64_t memoryMapEntryCount) {
        if (g_frameChunks != nullptr)
            return false;

        // Step 1: get ram size
        uint64_t pfnEnd = 0;
        for (uint64_t i = 0; i < memoryMapEntryCount; i++) {
            if (IsRamType(memoryMap[i]->Type) && memoryMap[i]->Length != 0)
                pfnEnd = (memoryMap[i]->Base + memoryMap[i]->Length) >> FRAME_PAGE_SHIFT;
        }
        if (pfnEnd == 0)
            return false;

        // Step 2: chunk pointer table
        uint64_t chunkCount = (pfnEnd + FRAME_CHUNK_FRAMES - 1) >> FRAME_CHUNK_SHIFT;
        uint64_t dirPages = DIV_ROUNDUP(chunkCount * sizeof(FrameDesc*), PAGE_SIZE);
        void* dirPhys = g_PMM->AllocatePages(dirPages);
        if (dirPhys == nullptr)
            return false;
        FrameDesc** dir = static_cast<FrameDesc**>(to_HHDM(dirPhys));
        memset(dir, 0, dirPages * PAGE_SIZE);

        // Step 3: zeroed chunk for every chunk that holds any RAM
        uint64_t chunksAllocated = 0;
        for (uint64_t i = 0; i < memoryMapEntryCount; i++) {
            if (!IsRamType(memoryMap[i]->Type) || memoryMap[i]->Length == 0)
                continue;
            uint64_t firstPfn = memoryMap[i]->Base >> FRAME_PAGE_SHIFT;
            uint64_t lastPfn = ((memoryMap[i]->Base + memoryMap[i]->Length) >> FRAME_PAGE_SHIFT) - 1;
            for (uint64_t c = firstPfn >> FRAME_CHUNK_SHIFT; c <= (lastPfn >> FRAME_CHUNK_SHIFT); c++) {
                if (dir[c] != nullptr)
                    continue;
                void* chunkPhys = g_PMM->AllocatePages(FRAME_CHUNK_PAGES);
                if (chunkPhys == nullptr)
                    return false;
                FrameDesc* chunk = static_cast<FrameDesc*>(to_HHDM(chunkPhys));
                memset(chunk, 0, FRAME_CHUNK_PAGES * PAGE_SIZE);
                dir[c] = chunk;
                chunksAllocated++;
            }
        }

        // Step 4: classify chunks
        for (uint64_t i = 0; i < memoryMapEntryCount; i++) {
            if (!IsRamType(memoryMap[i]->Type) || memoryMap[i]->Length == 0)
                continue;
            FrameState state = memoryMap[i]->Type == MEMORY_MAP_ENTRY_USABLE ? FrameState::Kernel : FrameState::Reserved;
            uint64_t firstPfn = memoryMap[i]->Base >> FRAME_PAGE_SHIFT;
            uint64_t endPfn = (memoryMap[i]->Base + memoryMap[i]->Length) >> FRAME_PAGE_SHIFT;
            for (uint64_t pfn = firstPfn; pfn < endPfn; pfn++) {
                FrameDesc* d = &dir[pfn >> FRAME_CHUNK_SHIFT][pfn & (FRAME_CHUNK_FRAMES - 1)];
                d->owner = 0;
                d->aux = 0;
                d->word = static_cast<uint64_t>(state);
            }
        }

        g_dirBytes = dirPages * PAGE_SIZE;
        g_chunksAllocated = chunksAllocated;
        g_frameChunks = dir;
        g_frameChunkCount = chunkCount;

        // Step 5: mark frame of PMM free list as free
        bool ok = true;
        g_PMM->ForEachFreeRun([&](uint64_t phys, uint64_t pages) -> bool {
            for (uint64_t i = 0; i < pages; i++) {
                FrameDesc* d = Lookup(phys + i * PAGE_SIZE);
                if (d == nullptr || StateOf(d->word) != FrameState::Kernel) {
                    ok = false;
                    return false;
                }
                d->word = static_cast<uint64_t>(FrameState::Free);
            }
            return true;
        });
        if (!ok)
            return false;

        // from now on the PMM keeps the table up to date
        __atomic_store_n(&g_frameTableReady, true, __ATOMIC_RELEASE);
        return true;
    }

    uint32_t RefInc(FrameDesc& d) {
        uint64_t old = __atomic_fetch_add(&d.word, FrameBits::REF_ONE, __ATOMIC_ACQ_REL);
        if (RefOf(old) == FrameBits::REF_MAX)
            PANIC("FrameTable: refCount overflow");
        return RefOf(old) + 1;
    }

    uint32_t RefDec(FrameDesc& d) {
        uint64_t old = __atomic_fetch_sub(&d.word, FrameBits::REF_ONE, __ATOMIC_ACQ_REL);
        if (RefOf(old) == 0)
            PANIC("FrameTable: refCount underflow");
        return RefOf(old) - 1;
    }

    uint32_t MapInc(FrameDesc& d) {
        uint64_t old = __atomic_fetch_add(&d.word, FrameBits::MAP_ONE, __ATOMIC_ACQ_REL);
        if (MapOf(old) == FrameBits::MAP_MAX)
            PANIC("FrameTable: mapCount overflow");
        return MapOf(old) + 1;
    }

    uint32_t MapDec(FrameDesc& d) {
        uint64_t old = __atomic_fetch_sub(&d.word, FrameBits::MAP_ONE, __ATOMIC_ACQ_REL);
        if (MapOf(old) == 0)
            PANIC("FrameTable: mapCount underflow");
        return MapOf(old) - 1;
    }

    FrameState Transition(FrameDesc& d, FrameState state, uint32_t refCount, uint64_t* oldWord) {
        d.owner = 0;
        d.aux = 0;
        uint64_t word = static_cast<uint64_t>(state) | (static_cast<uint64_t>(refCount) << FrameBits::REF_SHIFT);
        uint64_t old = __atomic_exchange_n(&d.word, word, __ATOMIC_ACQ_REL);
        if (oldWord != nullptr)
            *oldWord = old;
        return StateOf(old);
    }

    void Claim(uint64_t phys, FrameState state, uint64_t owner, uint64_t aux, uint32_t refCount) {
        FrameDesc& d = Get(phys);
        d.owner = owner;
        d.aux = aux;
        uint64_t word = static_cast<uint64_t>(state) | (static_cast<uint64_t>(refCount) << FrameBits::REF_SHIFT);
        FrameState old = StateOf(__atomic_exchange_n(&d.word, word, __ATOMIC_ACQ_REL));
        if (old != FrameState::Kernel)
            PANIC("FrameTable: attempted to claim frame that is not an allocated, unowned frame");
    }

    void OnAllocate(uint64_t phys, uint64_t count) {
        if (!Ready())
            return;
        for (uint64_t i = 0; i < count; i++) {
            FrameDesc* d = Lookup(phys + i * PAGE_SIZE);
            if (d == nullptr)
                PANIC("FrameTable: PMM allocated a frame that is not managed by the frame table");
            if (Transition(*d, FrameState::Kernel) != FrameState::Free)
                PANIC("FrameTable: PMM allocated frame that was not free");
        }
    }

    void OnFree(uint64_t phys, uint64_t count) {
        if (!Ready())
            return;
        for (uint64_t i = 0; i < count; i++) {
            FrameDesc* d = Lookup(phys + i * PAGE_SIZE);
            if (d == nullptr)
                PANIC("FrameTable: freeing a frame that is not managed by the frame table");
            uint64_t old = 0;
            FrameState s = Transition(*d, FrameState::Free, 0, &old);
            if (s == FrameState::Free)
                PANIC("FrameTable: double free");
            if (s == FrameState::Reserved)
                PANIC("FrameTable: freeing a reserved frame");
            if (MapOf(old) != 0)
                PANIC("FrameTable: freeing a frame that is still mapped");
        }
    }

    void OnReclaim(uint64_t phys, uint64_t count) {
        if (!Ready())
            return;
        for (uint64_t i = 0; i < count; i++) {
            FrameDesc* d = Lookup(phys + i * PAGE_SIZE);
            if (d == nullptr)
                PANIC("FrameTable: reclaiming a frame that is not managed by the frame table");
            if (Transition(*d, FrameState::Free) != FrameState::Reserved)
                PANIC("FrameTable: reclaiming a frame that was not reserved");
        }
    }

    void GetStats(FrameStats* out) {
        memset(out, 0, sizeof(*out));
        for (uint64_t c = 0; c < g_frameChunkCount; c++) {
            FrameDesc* chunk = g_frameChunks[c];
            if (chunk == nullptr)
                continue;
            for (uint64_t i = 0; i < FRAME_CHUNK_FRAMES; i++) {
                uint64_t w = LoadWord(chunk[i]);
                FrameState s = StateOf(w);
                out->counts[static_cast<uint32_t>(s)]++;
                if (MapOf(w) != 0)
                    out->mapped++;
                if ((w & FrameBits::FLAG_DIRTY) != 0)
                    out->dirty++;
                if (s == FrameState::Backed && __atomic_load_n(&chunk[i].owner, __ATOMIC_RELAXED) == 0)
                    out->orphans++;
            }
        }
        for (uint32_t s = 1; s < FRAME_STATE_COUNT; s++)
            out->managed += out->counts[s];
        out->chunks = g_chunksAllocated;
        out->tableBytes = g_dirBytes + g_chunksAllocated * FRAME_CHUNK_PAGES * PAGE_SIZE;
    }

    uint64_t CountState(FrameState state) {
        FrameStats stats;
        GetStats(&stats);
        return stats.counts[static_cast<uint32_t>(state)];
    }

    void Dump(fd_t fd) {
        FrameStats stats;
        GetStats(&stats);
        fprintf(fd, "FrameTable: %lu managed frames, %lu chunks, %lu bytes\n", stats.managed, stats.chunks, stats.tableBytes);
        for (uint32_t s = 1; s < FRAME_STATE_COUNT; s++)
            fprintf(fd, "  %s: %lu\n", g_stateNames[s], stats.counts[s]);
    }

    bool SelfTest(fd_t fd, MemoryMapEntry** memoryMap, uint64_t memoryMapEntryCount) {
#define ST_EXPECT(cond) do { if (!(cond)) { fprintf(fd, "FrameTable self-test FAILED: %s (line %d)\n", #cond, __LINE__); return false; } } while (0)

        FrameStats before;
        GetStats(&before);

        // the counts match the memory map and the PMM (the test must run before any bootloader memory is reclaimed)
        uint64_t ramFrames = 0;
        uint64_t usableFrames = 0;
        for (uint64_t i = 0; i < memoryMapEntryCount; i++) {
            if (!IsRamType(memoryMap[i]->Type))
                continue;
            ramFrames += memoryMap[i]->Length >> FRAME_PAGE_SHIFT;
            if (memoryMap[i]->Type == MEMORY_MAP_ENTRY_USABLE)
                usableFrames += memoryMap[i]->Length >> FRAME_PAGE_SHIFT;
        }
        ST_EXPECT(before.managed == ramFrames);
        ST_EXPECT(before.counts[static_cast<unsigned>(FrameState::Reserved)] == ramFrames - usableFrames);
        ST_EXPECT(before.counts[static_cast<unsigned>(FrameState::Free)] == g_PMM->GetFreePageCount());

        // frames that are not RAM are never managed, even when they sit inside a populated chunk
        for (uint64_t i = 0; i < memoryMapEntryCount; i++) {
            if (IsRamType(memoryMap[i]->Type) || memoryMap[i]->Length == 0)
                continue;
            ST_EXPECT(Lookup(memoryMap[i]->Base) == nullptr);
            ST_EXPECT(Lookup(memoryMap[i]->Base + memoryMap[i]->Length - PAGE_SIZE) == nullptr);
        }

        // single page alloc / free keeps the states in step with the PMM
        void* pages[256];
        for (int round = 0; round < 16; round++) {
            for (int i = 0; i < 256; i++) {
                pages[i] = g_PMM->AllocatePage();
                ST_EXPECT(pages[i] != nullptr);
                FrameDesc* d = Lookup(reinterpret_cast<uint64_t>(pages[i]));
                ST_EXPECT(d != nullptr);
                ST_EXPECT(GetState(*d) == FrameState::Kernel && d->owner == 0 && GetRefCount(*d) == 0 && GetMapCount(*d) == 0);
            }
            for (int i = 0; i < 256; i++)
                g_PMM->FreePage(pages[i]);
            for (int i = 0; i < 256; i++)
                ST_EXPECT(GetState(*Lookup(reinterpret_cast<uint64_t>(pages[i]))) == FrameState::Free);
        }

        // contiguous alloc / free
        void* run = g_PMM->AllocatePages(64);
        ST_EXPECT(run != nullptr);
        for (uint64_t i = 0; i < 64; i++)
            ST_EXPECT(GetState(*Lookup(reinterpret_cast<uint64_t>(run) + i * PAGE_SIZE)) == FrameState::Kernel);
        g_PMM->FreePages(run, 64);
        for (uint64_t i = 0; i < 64; i++)
            ST_EXPECT(GetState(*Lookup(reinterpret_cast<uint64_t>(run) + i * PAGE_SIZE)) == FrameState::Free);

        // the packed word: fields are independent, Claim and free reset everything
        void* page = g_PMM->AllocatePage();
        ST_EXPECT(page != nullptr);
        uint64_t phys = reinterpret_cast<uint64_t>(page);
        FrameDesc* d = Lookup(phys);
        ST_EXPECT(d != nullptr);
        Claim(phys, FrameState::Anon, 0x1234, 0x5678, 1);
        ST_EXPECT(GetState(*d) == FrameState::Anon && GetRefCount(*d) == 1 && d->owner == 0x1234 && d->aux == 0x5678);
        ST_EXPECT(RefInc(*d) == 2);
        ST_EXPECT(RefDec(*d) == 1);
        ST_EXPECT(MapInc(*d) == 1);
        ST_EXPECT(MapInc(*d) == 2);
        ST_EXPECT(MapDec(*d) == 1);
        ST_EXPECT(MapDec(*d) == 0);
        ST_EXPECT(TestAndSetFlag(*d, FrameBits::FLAG_BUSY));
        ST_EXPECT(!TestAndSetFlag(*d, FrameBits::FLAG_BUSY));
        SetFlag(*d, FrameBits::FLAG_DIRTY);
        ClearFlag(*d, FrameBits::FLAG_BUSY);
        ST_EXPECT(!HasFlag(*d, FrameBits::FLAG_BUSY) && HasFlag(*d, FrameBits::FLAG_DIRTY));
        ST_EXPECT(GetState(*d) == FrameState::Anon && GetRefCount(*d) == 1 && GetMapCount(*d) == 0);
        g_PMM->FreePage(page);
        ST_EXPECT(LoadWord(*d) == static_cast<uint64_t>(FrameState::Free) && d->owner == 0 && d->aux == 0);

        // nothing leaked
        FrameStats after;
        GetStats(&after);
        ST_EXPECT(memcmp(before.counts, after.counts, sizeof(before.counts)) == 0);

#undef ST_EXPECT
        return true;
    }
}