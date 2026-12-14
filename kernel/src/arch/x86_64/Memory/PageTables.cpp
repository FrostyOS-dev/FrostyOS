/*
Copyright (©) 2024-2026  Frosty515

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

#include "PageTables.hpp"
#include "PagingUtil.hpp"

#include <assert.h>
#include <stdint.h>
#include <string.h>
#include <util.h>

#include <Memory/FrameTable.hpp>
#include <Memory/PagingUtil.hpp>
#include <Memory/PMM.hpp>

namespace {
    constexpr uint64_t PTE_PRESENT  = UINT64_C(1) << 0;
    constexpr uint64_t PTE_ACCESSED = UINT64_C(1) << 5;
    constexpr uint64_t PTE_DIRTY    = UINT64_C(1) << 6;
    constexpr uint64_t PTE_ADDR     = 0x000F'FFFF'FFFF'F000;

    inline FrameDesc* CountedFrame(uint64_t phys) {
        FrameDesc* d = FrameTable::Lookup(phys);
        if (d == nullptr)
            return nullptr;
        FrameState s = FrameTable::GetState(*d);
        return (s == FrameState::Anon || s == FrameState::Backed) ? d : nullptr;
    }

    inline void FoldBits(FrameDesc* d, uint64_t pte) {
        if (d == nullptr)
            return;
        if ((pte & PTE_ACCESSED) != 0)
            FrameTable::SetFlag(*d, FrameBits::FLAG_REFERENCED);
        if ((pte & PTE_DIRTY) != 0 && FrameTable::GetState(*d) == FrameState::Backed)
            FrameTable::SetFlag(*d, FrameBits::FLAG_DIRTY);
    }

    inline void NoteMapped(uint64_t phys) {
        FrameDesc* d = CountedFrame(phys);
        if (d != nullptr)
            FrameTable::MapInc(*d);
    }

    inline void NoteCleared(uint64_t oldPte) {
        FrameDesc* d = CountedFrame(oldPte & PTE_ADDR);
        if (d == nullptr)
            return;
        FoldBits(d, oldPte);
        FrameTable::MapDec(*d);
    }

    uint64_t* FindLeaf(void* pageTable, uint64_t va) {
        uint64_t levels = x86_64_Is5LevelPagingSupported() ? 5 : 4;
        for (uint64_t i = levels; i >= 2; i--) {
            uint64_t pageTableEntry = (uint64_t)pageTable + ((va >> (12 + (i - 1) * 9)) & 0x1FF) * 8;
            void* next = x86_64_GetNextPageTable((void*)pageTableEntry, i);
            if (next == nullptr)
                return nullptr;
            pageTable = to_HHDM(next);
        }
        return (uint64_t*)pageTable + ((va >> 12) & 0x1FF);
    }
}

void* x86_64_GetNextPageTable(void* pageTableEntry, uint64_t index) {
    if (index > 5 || index <= 1) {
        if (index < 1 || index > 5) {
            assert(false);
        }
        return nullptr;
    }

    if (pageTableEntry == nullptr)
        return nullptr;

    if (index == 5 && !x86_64_Is5LevelPagingSupported())
        return nullptr;

    if (index == 3 && ((x86_64_PML3Entry*)pageTableEntry)->PageSize == 1)
        return nullptr;

    if (index == 2 && ((x86_64_PML2Entry*)pageTableEntry)->PageSize == 1)
        return nullptr;


    // no need to cast to a specific entry as the important part of the structure is the same

    if (((x86_64_PML1Entry*)pageTableEntry)->Present == 0) // present bit
        return nullptr;

    uint64_t* entry = (uint64_t*)pageTableEntry;

    return (void*)(*entry & 0x000F'FFFF'FFFF'F000);
}

uint64_t x86_64_GetPhysicalAddress(void* pageTable, uint64_t virtualAddress) {
    uint64_t i = x86_64_Is5LevelPagingSupported() ? 5 : 4;

    while (pageTable != nullptr) {
        if (i < 1)
            return 0;
        uint64_t pageTableEntry = (uint64_t)pageTable + ((virtualAddress >> (12 + (i - 1) * 9)) & 0x1FF) * 8;
        if (i == 1) {
            uint64_t* entry = (uint64_t*)pageTableEntry;
            if ((*entry & 1) == 0)
                return 0; // not present
            return *entry & 0x000F'FFFF'FFFF'F000;
        }
        void* newPageTable = x86_64_GetNextPageTable((void*)pageTableEntry, i);
        if (newPageTable == nullptr) {
            if (i == 3 && ((x86_64_PML3Entry*)pageTableEntry)->PageSize == 1 && ((x86_64_PML3Entry*)pageTableEntry)->Present == 1) {
                uint64_t* entry = (uint64_t*)pageTableEntry;
                return *entry & 0x000F'FFFF'C000'0000;
            }

            if (i == 2 && ((x86_64_PML2Entry*)pageTableEntry)->PageSize == 1 && ((x86_64_PML2Entry*)pageTableEntry)->Present == 1) {
                uint64_t* entry = (uint64_t*)pageTableEntry;
                return *entry & 0x000F'FFFF'FFE0'0000;
            }

            return 0;
        }
        pageTable = to_HHDM(newPageTable);
        i--;
    }

    return 0;
}

void x86_64_MapPage(void* pageTable, uint64_t virtualAddress, uint64_t physicalAddress, uint32_t flags) {
    uint64_t i = x86_64_Is5LevelPagingSupported() ? 5 : 4;

    while (pageTable != nullptr) {
        if (i < 1)
            return;
        uint64_t pageTableEntry = (uint64_t)pageTable + ((virtualAddress >> (12 + (i - 1) * 9)) & 0x1FF) * 8;
        void* newPageTable = x86_64_GetNextPageTable((void*)pageTableEntry, i);
        if (newPageTable == nullptr) {
            // few options here: out of bounds index (not possible), 1 GiB page, 2 MiB page, 4 KiB page, or missing page table
            // if we have a 1 GiB page or 2 MiB page, we can't map a 4 KiB page
            if ((i == 3 && ((x86_64_PML3Entry*)pageTableEntry)->PageSize == 1 && ((x86_64_PML3Entry*)pageTableEntry)->Present == 1) || (i == 2 && ((x86_64_PML2Entry*)pageTableEntry)->PageSize == 1 && ((x86_64_PML2Entry*)pageTableEntry)->Present == 1))
                return;

            // if we have a 4KiB page, we can map it and exit
            if (i == 1) {
                uint64_t* entry = (uint64_t*)pageTableEntry;
                uint64_t newPte = (physicalAddress & PTE_ADDR) | (((uint64_t)flags & 0x0800'0000) << (52 - 16)) | ((uint64_t)flags & 0x0000'0FFF) | PTE_PRESENT;
                uint64_t old = __atomic_exchange_n(entry, newPte, __ATOMIC_ACQ_REL);
                if ((old & PTE_PRESENT) == 0)
                    NoteMapped(physicalAddress & PTE_ADDR);
                else if ((old & PTE_ADDR) != (physicalAddress & PTE_ADDR)) {
                    NoteCleared(old);
                    NoteMapped(physicalAddress & PTE_ADDR);
                } else
                    FoldBits(CountedFrame(old & PTE_ADDR), old);
                return;
            }

            // if we don't have a page table, we need to create one
            void* data = to_HHDM(g_PMM->AllocatePage());
            memset(data, 0, 4096);
            uint64_t* entry = (uint64_t*)pageTableEntry;
            *entry = (uint64_t)from_HHDM(data) | ((uint64_t)flags & 0x0000'0F67) | 1;
            newPageTable = data;
        }
        else {
            uint64_t* entry = (uint64_t*)pageTableEntry;
            uint64_t raw = *entry;
            raw = (raw & 0x000F'FFFF'FFFF'FFFF) | ((uint64_t)flags & 0x0000'0F67);
            *entry = raw;
            newPageTable = to_HHDM(newPageTable);
        }
        pageTable = newPageTable;
        i--;
    }
}

bool x86_64_RemapPage(void* pageTable, uint64_t virtualAddress, uint32_t flags) {
    uint64_t i = x86_64_Is5LevelPagingSupported() ? 5 : 4;

    while (pageTable != nullptr) {
        if (i < 1)
            return true;
        uint64_t pageTableEntry = (uint64_t)pageTable + ((virtualAddress >> (12 + (i - 1) * 9)) & 0x1FF) * 8;
        if (i == 1) {
            uint64_t* entry = (uint64_t*)pageTableEntry;
            uint64_t bits = (((uint64_t)flags & 0x0800'0000) << (52 - 16)) | ((uint64_t)flags & 0x0000'0FFF) | PTE_PRESENT;
            uint64_t old = __atomic_load_n(entry, __ATOMIC_ACQUIRE);
            uint64_t updated;
            do {
                if ((old & PTE_PRESENT) == 0)
                    return false; // never create a mapping from a non-present PTE
                updated = (old & (PTE_ADDR | PTE_ACCESSED | PTE_DIRTY)) | bits;
            } while (!__atomic_compare_exchange_n(entry, &old, updated, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE));
            return true;
        }
        void* newPageTable = x86_64_GetNextPageTable((void*)pageTableEntry, i);
        if (newPageTable == nullptr)
            return false;
        else {
            uint64_t* entry = (uint64_t*)pageTableEntry;
            uint64_t raw = *entry;
            raw = (raw & 0x000F'FFFF'FFFF'FFFF) | ((uint64_t)flags & 0x0000'0F67);
            *entry = raw;
        }
        pageTable = to_HHDM(newPageTable);
        i--;
    }
    return false; // pageTable should never be null
}

void x86_64_UnmapPage(void* pageTable, uint64_t virtualAddress) {
    uint64_t count = x86_64_Is5LevelPagingSupported() ? 5 : 4;
    uint64_t entryStack[4]; // highest level minus 1
    memset(entryStack, 0, sizeof(entryStack));

    for (int i = count; pageTable != nullptr; i--) {
        if (i < 1)
            return;
        uint64_t pageTableEntry = (uint64_t)pageTable + ((virtualAddress >> (12 + (i - 1) * 9)) & 0x1FF) * 8;
        if (i == 1) {
            uint64_t old = __atomic_exchange_n((uint64_t*)pageTableEntry, 0, __ATOMIC_ACQ_REL);
            if ((old & PTE_PRESENT) != 0)
                NoteCleared(old);
            break;
        }
        entryStack[i - 2] = pageTableEntry;
        void* newPageTable = x86_64_GetNextPageTable((void*)pageTableEntry, i);
        if (newPageTable == nullptr)
            return;
        pageTable = to_HHDM(newPageTable);
    }

    // loop through the stack and delete any empty page tables
    for (uint64_t i = 0; i < count - 1; i++) {
        uint64_t* entry = (uint64_t*)entryStack[i];
        if (entry == nullptr)
            return;
        uint64_t* table = (uint64_t*)to_HHDM(*entry & 0x000F'FFFF'FFFF'F000);
        for (uint64_t j = 0; j < 512; j++) {
            if (table[j] & 1)
                return;
        }
        g_PMM->FreePage(from_HHDM(table));
        *entry = 0;
    }
}

static inline uint64_t NextBoundary(uint64_t va, uint64_t span) {
    uint64_t next = ALIGN_DOWN(va, span) + span;
    return next > va ? next : UINT64_MAX;
}

uint64_t x86_64_UnmapRange(void* pageTable, uint64_t virtualAddress, uint64_t end) {
    uint64_t levels = x86_64_Is5LevelPagingSupported() ? 5 : 4;
    for (uint64_t i = levels; i >= 2; i--) {
        uint64_t pageTableEntry = (uint64_t)pageTable + ((virtualAddress >> (12 + (i - 1) * 9)) & 0x1FF) * 8;
        void* next = x86_64_GetNextPageTable((void*)pageTableEntry, i);
        if (next == nullptr) {
            uint64_t span = (uint64_t)1 << (12 + (i - 1) * 9);
            return NextBoundary(virtualAddress, span);
        }
        pageTable = to_HHDM(next);
    }

    uint64_t* pt = (uint64_t*)pageTable;
    uint64_t stop = MIN(end, NextBoundary(virtualAddress, 512 * PAGE_SIZE));
    for (; virtualAddress < stop; virtualAddress += PAGE_SIZE) {
        uint64_t old = __atomic_exchange_n(&pt[(virtualAddress >> 12) & 0x1FF], 0, __ATOMIC_ACQ_REL);
        if ((old & PTE_PRESENT) != 0)
            NoteCleared(old);
    }
    return stop;
}

void x86_64_ReclaimTables(void* pageTable, uint64_t virtualAddress) {
    uint64_t count = x86_64_Is5LevelPagingSupported() ? 5 : 4;
    uint64_t entryStack[4];
    memset(entryStack, 0, sizeof(entryStack));

    for (uint64_t i = count; i >= 2; i--) {
        uint64_t pageTableEntry = (uint64_t)pageTable + ((virtualAddress >> (12 + (i - 1) * 9)) & 0x1FF) * 8;
        void* next = x86_64_GetNextPageTable((void*)pageTableEntry, i);
        if (next == nullptr)
            break;
        entryStack[i - 2] = pageTableEntry;
        pageTable = to_HHDM(next);
    }

    for (uint64_t i = 0; i < count - 1; i++) {
        uint64_t* entry = (uint64_t*)entryStack[i];
        if (entry == nullptr)
            return;
        uint64_t* table = (uint64_t*)to_HHDM(*entry & 0x000F'FFFF'FFFF'F000);
        for (uint64_t j = 0; j < 512; j++) {
            if (table[j] & 1)
                return;
        }
        g_PMM->FreePage(from_HHDM(table));
        *entry = 0;
    }
}

bool x86_64_UnmapPageIfMaps(void* pageTable, uint64_t virtualAddress, uint64_t physicalAddress) {
    uint64_t* entry = FindLeaf(pageTable, virtualAddress);
    if (entry == nullptr)
        return false;
    uint64_t old = __atomic_load_n(entry, __ATOMIC_ACQUIRE);
    do {
        if ((old & PTE_PRESENT) == 0 || (old & PTE_ADDR) != (physicalAddress & PTE_ADDR))
            return false;
    } while (!__atomic_compare_exchange_n(entry, &old, 0, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE));
    NoteCleared(old);
    return true;
}

bool x86_64_TestClearAccessed(void* pageTable, uint64_t virtualAddress, uint64_t physicalAddress) {
    uint64_t* entry = FindLeaf(pageTable, virtualAddress);
    if (entry == nullptr)
        return false;
    uint64_t old = __atomic_load_n(entry, __ATOMIC_ACQUIRE);
    do {
        if ((old & PTE_PRESENT) == 0 || (old & PTE_ADDR) != (physicalAddress & PTE_ADDR) || (old & PTE_ACCESSED) == 0)
            return false;
    } while (!__atomic_compare_exchange_n(entry, &old, old & ~PTE_ACCESSED, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE));
    return true;
}

bool x86_64_CleanDirty(void* pageTable, uint64_t virtualAddress, uint64_t physicalAddress) {
    uint64_t* entry = FindLeaf(pageTable, virtualAddress);
    if (entry == nullptr)
        return false;
    uint64_t old = __atomic_load_n(entry, __ATOMIC_ACQUIRE);
    do {
        if ((old & PTE_PRESENT) == 0 || (old & PTE_ADDR) != (physicalAddress & PTE_ADDR) || (old & PTE_DIRTY) == 0)
            return false;
    } while (!__atomic_compare_exchange_n(entry, &old, old & ~PTE_DIRTY, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE));
    FoldBits(CountedFrame(old & PTE_ADDR), old & PTE_DIRTY);
    return true;
}

void x86_64_Map2MiBPage(void* pageTable, uint64_t virtualAddress, uint64_t physicalAddress, uint32_t flags) {
    uint64_t i = x86_64_Is5LevelPagingSupported() ? 5 : 4;

    while (pageTable != nullptr) {
        if (i < 2)
            return;
        uint64_t pageTableEntry = (uint64_t)pageTable + ((virtualAddress >> (12 + (i - 1) * 9)) & 0x1FF) * 8;
        void* newPageTable = x86_64_GetNextPageTable((void*)pageTableEntry, i);
        if (newPageTable == nullptr) {
            // few options here: out of bounds index (not possible), 1 GiB page, 2 MiB page, or missing page table
            // if we have a 1 GiB page we can't map a 2 MiB page
            if (i == 3 && ((x86_64_PML3Entry*)pageTableEntry)->PageSize == 1 && ((x86_64_PML3Entry*)pageTableEntry)->Present == 1)
                return;

            // if we have a 2 MiB page location, we can map it and exit
            if (i == 2) {
                uint64_t* entry = (uint64_t*)pageTableEntry;
                *entry = (physicalAddress & 0x000F'FFFF'FFE0'0000) | (((uint64_t)flags & 0x0800'0000) << (52 - 16)) | ((uint64_t)flags & 0x0000'1FFF) | 1 | (1 << 7);
                return;
            }

            // if we don't have a page table, we need to create one
            void* data = to_HHDM(g_PMM->AllocatePage());
            memset(data, 0, 4096);
            uint64_t* entry = (uint64_t*)pageTableEntry;
            *entry = (uint64_t)from_HHDM(data) | ((uint64_t)flags & 0x0000'0F67) | 1;
            newPageTable = data;
        }
        else {
            uint64_t* entry = (uint64_t*)pageTableEntry;
            uint64_t raw = *entry;
            raw = (raw & 0x000F'FFFF'FFFF'FFFF) | ((uint64_t)flags & 0x0000'0F67);
            *entry = raw;
            newPageTable = to_HHDM(newPageTable);
        }
        pageTable = newPageTable;
        i--;
    }
}

void x86_64_Remap2MiBPage(void* pageTable, uint64_t virtualAddress, uint32_t flags) {
    uint64_t i = x86_64_Is5LevelPagingSupported() ? 5 : 4;

    while (pageTable != nullptr) {
        if (i < 2)
            return;
        uint64_t pageTableEntry = (uint64_t)pageTable + ((virtualAddress >> (12 + (i - 1) * 9)) & 0x1FF) * 8;
        void* newPageTable = x86_64_GetNextPageTable((void*)pageTableEntry, i);
        if (newPageTable == nullptr) {
            if (i == 2) {
                uint64_t* entry = (uint64_t*)pageTableEntry;
                uint64_t raw_entry = *entry & 0x000F'FFFF'FFE0'0000;
                raw_entry |= (((uint64_t)flags & 0x0800'0000) << (52 - 16)) | ((uint64_t)flags & 0x0000'1FFF) | 1 | (1 << 7);
                *entry = raw_entry;
            }
            return;
        }
        else {
            uint64_t* entry = (uint64_t*)pageTableEntry;
            uint64_t raw = *entry;
            raw = (raw & 0x000F'FFFF'FFFF'FFFF) | ((uint64_t)flags & 0x0000'0F67);
            *entry = raw;
        }
        pageTable = to_HHDM(newPageTable);
        i--;
    }
}

void x86_64_Unmap2MiBPage(void* pageTable, uint64_t virtualAddress) {
    uint64_t i = x86_64_Is5LevelPagingSupported() ? 5 : 4;
    uint64_t entryStack[3]; // highest level minus 2

    while (pageTable != nullptr) {
        if (i < 2)
            return;
        uint64_t pageTableEntry = (uint64_t)pageTable + ((virtualAddress >> (12 + (i - 1) * 9)) & 0x1FF) * 8;
        if (i == 2) {
            uint64_t* entry = (uint64_t*)pageTableEntry;
            *entry = 0;
            break;
        }
        entryStack[i - 3] = pageTableEntry;
        void* newPageTable = x86_64_GetNextPageTable((void*)pageTableEntry, i);
        if (newPageTable == nullptr)
            return;
        pageTable = to_HHDM(newPageTable);
        i--;
    }

    // loop through the stack and delete any empty page tables
    for (uint64_t i = 0; i < 3; i++) {
        uint64_t* entry = (uint64_t*)entryStack[i];
        if (entry == nullptr)
            return;
        uint64_t* table = (uint64_t*)to_HHDM(*entry & 0x000F'FFFF'FFFF'F000);
        for (uint64_t j = 0; j < 512; j++) {
            if (table[j] & 1)
                return;
        }
        g_PMM->FreePage(from_HHDM(table));
        *entry = 0;
    }
}

void x86_64_Map1GiBPage(void* pageTable, uint64_t virtualAddress, uint64_t physicalAddress, uint32_t flags) {
    uint64_t i = x86_64_Is5LevelPagingSupported() ? 5 : 4;

    while (pageTable != nullptr) {
        if (i < 3)
            return;
        uint64_t pageTableEntry = (uint64_t)pageTable + ((virtualAddress >> (12 + (i - 1) * 9)) & 0x1FF) * 8;
        void* newPageTable = x86_64_GetNextPageTable((void*)pageTableEntry, i);
        if (newPageTable == nullptr) {
            // few options here: out of bounds index (not possible), 1 GiB page, or missing page table

            // if we have a 1 GiB page location, we can map it and exit
            if (i == 3) {
                uint64_t* entry = (uint64_t*)pageTableEntry;
                *entry = (physicalAddress & 0x000F'FFFF'C000'0000) | (((uint64_t)flags & 0x0800'0000) << (52 - 16)) | ((uint64_t)flags & 0x0000'1FFF) | 1 | (1 << 7);
                return;
            }

            // if we don't have a page table, we need to create one
            void* data = to_HHDM(g_PMM->AllocatePage());
            memset(data, 0, 4096);
            uint64_t* entry = (uint64_t*)pageTableEntry;
            *entry = (uint64_t)from_HHDM(data) | ((uint64_t)flags & 0x0000'0F67) | 1;
            newPageTable = data;
        }
        else {
            uint64_t* entry = (uint64_t*)pageTableEntry;
            uint64_t raw = *entry;
            raw = (raw & 0x000F'FFFF'FFFF'FFFF) | ((uint64_t)flags & 0x0000'0F67);
            *entry = raw;
            newPageTable = to_HHDM(newPageTable);
        }
        pageTable = newPageTable;
        i--;
    }
}

void x86_64_Remap1GiBPage(void* pageTable, uint64_t virtualAddress, uint64_t physicalAddress, uint32_t flags) {
    uint64_t i = x86_64_Is5LevelPagingSupported() ? 5 : 4;

    while (pageTable != nullptr) {
        if (i < 1)
            return;
        uint64_t pageTableEntry = (uint64_t)pageTable + ((virtualAddress >> (12 + (i - 1) * 9)) & 0x1FF) * 8;
        void* newPageTable = x86_64_GetNextPageTable((void*)pageTableEntry, i);
        if (newPageTable == nullptr) {
            if (i == 3) {
                uint64_t* entry = (uint64_t*)pageTableEntry;
                uint64_t raw_entry = *entry & 0x000F'FFFF'C000'0000;
                raw_entry |= (((uint64_t)flags & 0x0800'0000) << (52 - 16)) | ((uint64_t)flags & 0x0000'1FFF) | 1 | (1 << 7);
                *entry = raw_entry;
            }
            return;
        }
        else {
            uint64_t* entry = (uint64_t*)pageTableEntry;
            uint64_t raw = *entry;
            raw = (raw & 0x000F'FFFF'FFFF'FFFF) | ((uint64_t)flags & 0x0000'0F67);
            *entry = raw;
        }
        pageTable = to_HHDM(newPageTable);
        i--;
    }
}

void x86_64_Unmap1GiBPage(void* pageTable, uint64_t virtualAddress) {
    uint64_t i = x86_64_Is5LevelPagingSupported() ? 5 : 4;
    uint64_t entryStack[2]; // highest level minus 3

    while (pageTable != nullptr) {
        if (i < 3)
            return;
        uint64_t pageTableEntry = (uint64_t)pageTable + ((virtualAddress >> (12 + (i - 1) * 9)) & 0x1FF) * 8;
        if (i == 3) {
            uint64_t* entry = (uint64_t*)pageTableEntry;
            *entry = 0;
            break;
        }
        entryStack[i - 4] = pageTableEntry;
        void* newPageTable = x86_64_GetNextPageTable((void*)pageTableEntry, i);
        if (newPageTable == nullptr)
            return;
        pageTable = to_HHDM(newPageTable);
        i--;
    }

    // loop through the stack and delete any empty page tables
    for (uint64_t i = 0; i < 2; i++) {
        uint64_t* entry = (uint64_t*)entryStack[i];
        if (entry == nullptr)
            return;
        uint64_t* table = (uint64_t*)to_HHDM(*entry & 0x000F'FFFF'FFFF'F000);
        for (uint64_t j = 0; j < 512; j++) {
            if (table[j] & 1)
                return;
        }
        g_PMM->FreePage(from_HHDM(table));
        *entry = 0;
    }
}
