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

#include "PageMapper.hpp"
#include "PageTables.hpp"
#include "PagingInit.hpp"
#include "PagingUtil.hpp"
#include "PAT.hpp"

#include "../interrupts/NMI.hpp"

#include "../CPUTable.hpp"
#include "../Processor.hpp"

#include <spinlock.h>
#include <util.h>

#include <HAL/Processor.hpp>

#include <Memory/PageMapper.hpp>
#include <Memory/PagingUtil.hpp>
#include <Memory/PMM.hpp>
#include <Memory/VMM.hpp>

#include <Scheduling/Scheduler.hpp>

x86_64_PageMapper::x86_64_PageMapper() : m_pageTable(nullptr), m_lock(SPINLOCK_DEFAULT_VALUE), m_hasMask(false) {
    
}

x86_64_PageMapper::x86_64_PageMapper(void* pageTable) : m_pageTable(pageTable), m_lock(SPINLOCK_DEFAULT_VALUE), m_hasMask(false) {

}

x86_64_PageMapper::~x86_64_PageMapper() {

}

bool x86_64_PageMapper::MapPage(uint64_t virt, uint64_t phys, VMM::Protection prot, bool user, VMM::CacheType cacheType) {
    uint32_t flags = 1; // Present
    switch (prot) {
    case VMM::Protection::READ:
        flags |= 0x800'0000; // Read-only, No execute
        break;
    case VMM::Protection::READ_WRITE:
        flags |= 0x800'0002; // Read-write, No execute
        break;
    case VMM::Protection::READ_EXECUTE:
        flags |= 0; // Execute
        break;
    case VMM::Protection::READ_WRITE_EXECUTE:
        flags |= 2; // Read-write + execute
        break;
    default:
        return false; // Invalid protection
    }
    if (user)
        flags |= 4;
    x86_64_PATOffset offset = x86_64_PATOffset::Default;
    switch (cacheType) {
    case VMM::CacheType::UNCACHABLE:
        offset = x86_64_PATOffset::Uncachable;
        break;
    case VMM::CacheType::WRITE_BACK:
        offset = x86_64_PATOffset::WriteBack;
        break;
    case VMM::CacheType::WRITE_THROUGH:
        offset = x86_64_PATOffset::WriteThrough;
        break;
    case VMM::CacheType::WRITE_PROTECTED:
        offset = x86_64_PATOffset::WriteProtected;
        break;
    case VMM::CacheType::WRITE_COMBINING:
        offset = x86_64_PATOffset::WriteCombining;
        break;
    }
    flags |= x86_64_PAT_GetPageMappingFlags(offset);
    spinlock_acquire_int(&m_lock);
    x86_64_MapPage(m_pageTable, virt, phys, flags);
    spinlock_release_int(&m_lock);
    return true;
}

bool x86_64_PageMapper::MapPages(uint64_t virt, uint64_t phys, size_t count, VMM::Protection prot, bool user, VMM::CacheType cacheType) {
    for (size_t i = 0; i < count; i++) {
        if (!MapPage(virt + i * PAGE_SIZE, phys + i * PAGE_SIZE, prot, user, cacheType))
            return false;
    }
    return true;
}

bool x86_64_PageMapper::UnmapPage(uint64_t virt) {
    spinlock_acquire_int(&m_lock);
    x86_64_UnmapPage(m_pageTable, virt);
    spinlock_release_int(&m_lock);
    return true;
}

bool x86_64_PageMapper::UnmapPages(uint64_t virt, size_t count) {
    for (size_t i = 0; i < count; i++) {
        if (!UnmapPage(virt + i * PAGE_SIZE))
            return false;
    }
    return true;
}

bool x86_64_PageMapper::RemapPage(uint64_t virt, VMM::Protection prot, bool user, VMM::CacheType cacheType) {
    uint32_t flags = 1; // Present
    switch (prot) {
    case VMM::Protection::READ:
        flags |= 0x800'0000; // Read-only, No execute
        break;
    case VMM::Protection::READ_WRITE:
        flags |= 0x800'0002; // Read-write, No execute
        break;
    case VMM::Protection::READ_EXECUTE:
        flags |= 0; // Execute
        break;
    case VMM::Protection::READ_WRITE_EXECUTE:
        flags |= 2; // Read-write + execute
        break;
    default:
        return false; // Invalid protection
    }
    if (user)
        flags |= 4;
    x86_64_PATOffset offset = x86_64_PATOffset::Default;
    switch (cacheType) {
    case VMM::CacheType::UNCACHABLE:
        offset = x86_64_PATOffset::Uncachable;
        break;
    case VMM::CacheType::WRITE_BACK:
        offset = x86_64_PATOffset::WriteBack;
        break;
    case VMM::CacheType::WRITE_THROUGH:
        offset = x86_64_PATOffset::WriteThrough;
        break;
    case VMM::CacheType::WRITE_PROTECTED:
        offset = x86_64_PATOffset::WriteProtected;
        break;
    case VMM::CacheType::WRITE_COMBINING:
        offset = x86_64_PATOffset::WriteCombining;
        break;
    }
    flags |= x86_64_PAT_GetPageMappingFlags(offset);
    spinlock_acquire_int(&m_lock);
    bool rc = x86_64_RemapPage(m_pageTable, virt, flags);
    spinlock_release_int(&m_lock);
    return rc;
}

bool x86_64_PageMapper::RemapPages(uint64_t virt, size_t count, VMM::Protection prot, bool user, VMM::CacheType cacheType) {
    for (size_t i = 0; i < count; i++) {
        if (!RemapPage(virt + i * PAGE_SIZE, prot, user, cacheType))
            return false;
    }
    return true;
}

void x86_64_PageMapper::UnmapRange(uint64_t virt, size_t count) {
    uint64_t end = virt + count * PAGE_SIZE;
    while (virt < end) {
        spinlock_acquire_int(&m_lock);
        virt = x86_64_UnmapRange(m_pageTable, virt, end);
        spinlock_release_int(&m_lock);
    }
}

void x86_64_PageMapper::ReclaimTables(uint64_t virt, size_t count) {
    uint64_t end = virt + count * PAGE_SIZE;
    for (uint64_t v = ALIGN_DOWN(virt, 512 * PAGE_SIZE); v < end; v += 512 * PAGE_SIZE) {
        spinlock_acquire_int(&m_lock);
        x86_64_ReclaimTables(m_pageTable, v);
        spinlock_release_int(&m_lock);
    }
}

bool x86_64_PageMapper::UnmapPageIfMaps(uint64_t virt, uint64_t phys) {
    spinlock_acquire_int(&m_lock);
    bool rc = x86_64_UnmapPageIfMaps(m_pageTable, virt, phys);
    spinlock_release_int(&m_lock);
    return rc;
}

bool x86_64_PageMapper::TestClearAccessed(uint64_t virt, uint64_t phys) {
    spinlock_acquire_int(&m_lock);
    bool rc = x86_64_TestClearAccessed(m_pageTable, virt, phys);
    spinlock_release_int(&m_lock);
    return rc;
}

bool x86_64_PageMapper::CleanDirty(uint64_t virt, uint64_t phys) {
    spinlock_acquire_int(&m_lock);
    bool rc = x86_64_CleanDirty(m_pageTable, virt, phys);
    spinlock_release_int(&m_lock);
    return rc;
}

uint64_t x86_64_PageMapper::GetPhysicalAddr(uint64_t virt) {
    spinlock_acquire_int(&m_lock);
    uint64_t phys = x86_64_GetPhysicalAddress(m_pageTable, virt);
    spinlock_release_int(&m_lock);
    return phys;
}

void x86_64_PageMapper::InvalidatePages(uint64_t virt, size_t count, bool shootdown) {
    if (count == 0)
        return;

    int flags = Processor::DisableInterrupts();

    x86_64_InvalidatePages(virt, count * PAGE_SIZE);
    
    if (shootdown)
        x86_64_Shootdown::Perform(m_hasMask ? &m_activeCPUs : nullptr, virt, count);

    Processor::EnableInterrupts(flags);
}

void x86_64_PageMapper::SetPageTable(void* pageTable) {
    m_pageTable = pageTable;
}

void* x86_64_PageMapper::GetPageTable() const {
    return m_pageTable;
}

void x86_64_PageMapper::Create() {
    if (x86_64_CPUTable::IsReserved() && m_activeCPUs.Init(x86_64_CPUTable::Capacity()))
        m_hasMask = true;

    m_pageTable = to_HHDM(g_PMM->AllocatePage());
    void* kernelPageTable = ((x86_64_PageMapper*)g_KPageMapper)->m_pageTable;
    memcpy(m_pageTable, kernelPageTable, PAGE_SIZE);
}

void x86_64_PageMapper::Delete() {
    WaitUntilInactive();

    g_PMM->FreePage(from_HHDM(m_pageTable));
    m_pageTable = nullptr;
    m_hasMask = false;
    m_activeCPUs.Destroy();
}

bool x86_64_PageMapper::SwapToThis() {
    if (m_pageTable == nullptr)
        return false;

    int flags = Processor::DisableInterrupts();

    Scheduler::ProcessorState* state = GetCurrentProcessorState();
    Thread* thread = state != nullptr ? state->currentThread : nullptr;

    Activate(this, (uint64_t)from_HHDM(m_pageTable));
    if (thread != nullptr)
        thread->runMapper = this;

    Processor::EnableInterrupts(flags);
    return true;
}

void x86_64_PageMapper::Activate(x86_64_PageMapper* next, uint64_t root) {
    Scheduler::ProcessorState* state = GetCurrentProcessorState();

    if (next != nullptr && !next->m_hasMask)
        next = nullptr;

    x86_64_PageMapper* prev = static_cast<x86_64_PageMapper*>(state->activeMapper);
    const uint32_t cpu = static_cast<uint32_t>(state->id);

    if (next != nullptr && next != nullptr)
        next->m_activeCPUs.Set(cpu);

    uint64_t current;
    __asm__ volatile ("mov %%cr3, %0" : "=r"(current));
    if (current != root)
        x86_64_LoadCR3(root);

    if (next != prev) {
        state->activeMapper = next;
        if (prev != nullptr)
            prev->m_activeCPUs.Clear(cpu);
    }
}

#define PAGE_MAPPER_DELETE_SPIN_LIMIT (1UL << 28)

void x86_64_PageMapper::WaitUntilInactive() {
    if (!m_hasMask)
        return;

    uint64_t spins = 0;
    while (m_activeCPUs.Any()) {
        PAUSE();
        spins++;
        if (spins >= PAGE_MAPPER_DELETE_SPIN_LIMIT) {
            PANIC("x86_64_PageMapper::Delete() while the mapper is still loaded on a CPU");
        }
    }
}

PageMapper* CreatePageMapper() {
    x86_64_PageMapper* mapper = new x86_64_PageMapper;
    mapper->Create();
    return mapper;
}

// Following functions are from: Memory/VMRegionAllocator.hpp

void GetDefaultUserRegion(uint64_t* start, uint64_t* end) {
    if (start != nullptr)
        *start = USER_MEMORY_START;
    if (end != nullptr)
        *end = x86_64_Is5LevelPagingSupported() ? USER_MEMORY_END_5LVL : USER_MEMORY_END_4LVL;
}

bool IsInUserRegion(uint64_t addr) {
    return addr >= USER_MEMORY_START && addr <= (x86_64_Is5LevelPagingSupported() ? USER_MEMORY_END_5LVL : USER_MEMORY_END_4LVL);
}
