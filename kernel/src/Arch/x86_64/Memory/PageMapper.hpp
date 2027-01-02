/*
Copyright (©) 2026-2027  Frosty515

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

#ifndef _x86_64_PAGE_MAPPER_HPP
#define _x86_64_PAGE_MAPPER_HPP

#include <Spinlock.hpp>
#include <stddef.h>
#include <stdint.h>

#include <Memory/PageMapper.hpp>

#include "../CPUMask.hpp"

class x86_64_PageMapper : public PageMapper {
public:
    x86_64_PageMapper();
    x86_64_PageMapper(void* pageTable);
    ~x86_64_PageMapper();

    bool MapPage(uint64_t virt, uint64_t phys, VMM::Protection prot, bool user, VMM::CacheType cacheType) override;
    bool MapPages(uint64_t virt, uint64_t phys, size_t count, VMM::Protection prot, bool user, VMM::CacheType cacheType) override;
    bool UnmapPage(uint64_t virt) override;
    bool UnmapPages(uint64_t virt, size_t count) override;
    bool RemapPage(uint64_t virt, VMM::Protection prot, bool user, VMM::CacheType cacheType) override;
    bool RemapPages(uint64_t virt, size_t count, VMM::Protection prot, bool user, VMM::CacheType cacheType) override;

    void UnmapRange(uint64_t virt, size_t count) override;
    void ReclaimTables(uint64_t virt, size_t count) override;

    bool UnmapPageIfMaps(uint64_t virt, uint64_t phys) override;
    bool TestClearAccessed(uint64_t virt, uint64_t phys) override;
    bool CleanDirty(uint64_t virt, uint64_t phys) override;

    uint64_t GetPhysicalAddr(uint64_t virt) override;

    void InvalidatePages(uint64_t virt, size_t count, bool shootdown) override;

    void SetPageTable(void* pageTable);
    void* GetPageTable() const override;

    void Create() override;
    void Delete() override;

    bool SwapToThis() override;

    static void Activate(x86_64_PageMapper* next, uint64_t root);

private:
    void WaitUntilInactive();

    void* m_pageTable;
    spinlock_t m_lock;

    bool m_hasMask;
    x86_64_CPUMask m_activeCPUs;
};

PageMapper* CreatePageMapper();

#endif /* _x86_64_PAGE_MAPPER_HPP */