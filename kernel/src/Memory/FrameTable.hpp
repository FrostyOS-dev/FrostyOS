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

#ifndef _FRAME_TABLE_HPP
#define _FRAME_TABLE_HPP

#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#include "MemoryMap.hpp"

enum class FrameState : uint8_t {
    Unmanaged = 0,
    Free,
    Kernel,
    Anon,
    Backed,
    PageTable,
    Reserved,
    AnonKernel
};

constexpr unsigned int FRAME_STATE_COUNT = 8;

#ifdef __x86_64__
constexpr uint64_t FRAME_PAGE_SHIFT = 12;
constexpr uint64_t FRAME_CHUNK_SHIFT = 9;
constexpr uint64_t FRAME_CHUNK_PAGES = 3; // 512 * 24 = 3 * 4096
#endif /* __x86_64__ */

constexpr uint64_t FRAME_CHUNK_FRAMES = UINT64_C(1) << FRAME_CHUNK_SHIFT;

struct FrameDesc {
    uint64_t owner;
    uint64_t aux;
    uint64_t word;
};

static_assert(sizeof(FrameDesc) == 24);
static_assert(FRAME_CHUNK_FRAMES * sizeof(FrameDesc) == FRAME_CHUNK_PAGES << FRAME_PAGE_SHIFT);

namespace FrameBits {
    constexpr uint64_t STATE_MASK = 0x7; // bits 0-2

    // flags: bits 3-12
    constexpr uint64_t FLAG_DIRTY      = UINT64_C(1) << 3;
    constexpr uint64_t FLAG_REFERENCED = UINT64_C(1) << 4;
    constexpr uint64_t FLAG_BUSY       = UINT64_C(1) << 5;
    constexpr uint64_t FLAG_LOCKED     = UINT64_C(1) << 6;
    constexpr uint64_t FLAG_WIRED      = UINT64_C(1) << 7;
    constexpr uint64_t FLAG_UPTODATE   = UINT64_C(1) << 8;
    constexpr uint64_t FLAG_IOERROR    = UINT64_C(1) << 9;
    constexpr uint64_t FLAG_NOSAVE     = UINT64_C(1) << 10;
    constexpr uint64_t FLAG_RUN_HEAD   = UINT64_C(1) << 11;
    constexpr uint64_t FLAG_RUN_TAIL   = UINT64_C(1) << 12;
    constexpr uint64_t FLAGS_MASK       = 0x1FF8;

    // refCount: bits 13-38
    constexpr uint32_t REF_SHIFT = 13;
    constexpr uint32_t REF_BITS = 26;
    constexpr uint64_t REF_ONE = UINT64_C(1) << REF_SHIFT;
    constexpr uint64_t REF_MAX = (UINT64_C(1) << REF_BITS) - 1;
    constexpr uint64_t REF_MASK = REF_MAX << REF_SHIFT;

    // mapCount: bits 39-63
    constexpr uint32_t MAP_SHIFT = 39;
    constexpr uint32_t MAP_BITS = 25;
    constexpr uint64_t MAP_ONE = UINT64_C(1) << MAP_SHIFT;
    constexpr uint64_t MAP_MAX = (UINT64_C(1) << MAP_BITS) - 1;
    constexpr uint64_t MAP_MASK = MAP_MAX << MAP_SHIFT;
}

struct FrameStats {
    uint64_t counts[FRAME_STATE_COUNT];
    uint64_t managed;
    uint64_t mapped;
    uint64_t orphans;
    uint64_t dirty;
    uint64_t chunks;
    uint64_t tableBytes;
};

extern FrameDesc** g_frameChunks;
extern uint64_t g_frameChunkCount;
extern bool g_frameTableReady;

namespace FrameTable {
    bool Init(MemoryMapEntry** memoryMap, uint64_t memoryMapEntryCount);

    inline bool Ready() {
        return __atomic_load_n(&g_frameTableReady, __ATOMIC_ACQUIRE);
    }

    inline uint64_t LoadWord(const FrameDesc& d) {
        return __atomic_load_n(&d.word, __ATOMIC_ACQUIRE);
    }

    inline FrameState StateOf(uint64_t word) {
        return static_cast<FrameState>(word & FrameBits::STATE_MASK);
    }

    inline uint32_t RefOf(uint64_t word) {
        return static_cast<uint32_t>((word & FrameBits::REF_MASK) >> FrameBits::REF_SHIFT);
    }

    inline uint32_t MapOf(uint64_t word) {
        return static_cast<uint32_t>((word & FrameBits::MAP_MASK) >> FrameBits::MAP_SHIFT);
    }

    inline FrameState GetState(const FrameDesc& d) { return StateOf(LoadWord(d)); }
    inline uint32_t GetRefCount(const FrameDesc& d) { return RefOf(LoadWord(d)); }
    inline uint32_t GetMapCount(const FrameDesc& d) { return MapOf(LoadWord(d)); }
    inline bool HasFlag(const FrameDesc& d, uint64_t flag) { return (LoadWord(d) & flag) != 0; }

    inline void SetFlag(FrameDesc& d, uint64_t flag) {
        __atomic_fetch_or(&d.word, flag, __ATOMIC_ACQ_REL);
    }

    inline void ClearFlag(FrameDesc& d, uint64_t flag) {
        __atomic_fetch_and(&d.word, ~flag, __ATOMIC_ACQ_REL);
    }

    inline bool TestAndSetFlag(FrameDesc& d, uint64_t flag) {
        return (__atomic_fetch_or(&d.word, flag, __ATOMIC_ACQ_REL) & flag) == 0;
    }

    uint32_t RefInc(FrameDesc& d);
    uint32_t RefDec(FrameDesc& d);
    uint32_t MapInc(FrameDesc& d);
    uint32_t MapDec(FrameDesc& d);

    inline FrameDesc* Lookup(uint64_t phys) {
        uint64_t pfn = phys >> FRAME_PAGE_SHIFT;
        uint64_t chunk = pfn >> FRAME_CHUNK_SHIFT;
        if (chunk >= g_frameChunkCount)
            return nullptr;
        FrameDesc* base = g_frameChunks[chunk];
        if (base == nullptr)
            return nullptr;
        FrameDesc* d = &base[pfn & (FRAME_CHUNK_FRAMES - 1)];
        return StateOf(LoadWord(*d)) == FrameState::Unmanaged ? nullptr : d;
    }

    inline FrameDesc& Get(uint64_t phys) {
        FrameDesc* d = Lookup(phys);
        assert(d != nullptr);
        return *d;
    }

    FrameState Transition(FrameDesc& d, FrameState state, uint32_t refCount = 0, uint64_t* oldWord = nullptr);

    void Claim(uint64_t phys, FrameState state, uint64_t owner, uint64_t aux, uint32_t refCount);

    void OnAllocate(uint64_t phys, uint64_t count);
    void OnFree(uint64_t phys, uint64_t count);
    void OnReclaim(uint64_t phys, uint64_t count);

    void GetStats(FrameStats* out);
    uint64_t CountState(FrameState state);
    void Dump(fd_t fd);
    bool SelfTest(fd_t fd, MemoryMapEntry** memoryMap, uint64_t memoryMapEntryCount);
}

#endif /* _FRAME_TABLE_HPP */