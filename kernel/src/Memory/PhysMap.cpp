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

#include "ObjectPages.hpp"
#include "PageIndex.hpp"
#include "Pager.hpp"
#include "PhysMap.hpp"
#include "VMM.hpp"

#include <stdint.h>
#include <util.h>

namespace VMM {
    namespace {
        class PhysRangePager final : public DefaultPager {
        public:
            void* AllocatePage() override {
                return nullptr;
            }

            bool GetPage(MemoryObject* obj, uint64_t offset, uint64_t* outPhys, bool write) override {
                (void)write;
                offset = ALIGN_DOWN(offset, PAGE_SIZE);
                if ((offset >> PAGE_SIZE_SHIFT) >= obj->size)
                    return false;

                PhysMapping* mapping = static_cast<PhysMapping*>(obj->pagerData);
                if (mapping == nullptr || mapping->phys == 0)
                    return false;

                uint64_t phys = obj->pages.Get(offset);
                if (phys == 0) {
                    phys = mapping->phys + offset;
                    if (ObjInsertFrame(obj, offset, phys) != PageIndex::Result::Ok)
                        return false;
                }
                *outPhys = phys;
                return true;
            }

            void FreePage(void* page) override {
                (void)page;
            }
        };

        PhysRangePager g_physRangePager;
    }

    void* MapPhysical(uint64_t phys, uint64_t size, CacheType cache, PhysMapping* mapping) {
        if (mapping == nullptr || phys == 0 || size == 0 || phys + size < phys || g_KVMM == nullptr)
            return nullptr;

        const uint64_t misalign = phys & (PAGE_SIZE - 1);
        const uint64_t pages = DIV_ROUNDUP(size + misalign, PAGE_SIZE);

        MemoryObject* obj = CreateMemObj();
        if (obj == nullptr)
            return nullptr;

        *mapping = PhysMapping{};
        mapping->phys = phys - misalign;
        mapping->size = pages << PAGE_SIZE_SHIFT;

        obj->pager = &g_physRangePager;
        obj->pagerData = mapping;
        obj->size = pages;
        obj->refCount = 1;
        obj->kind = ObjectKind::Backed;
        obj->defaultCache = cache;

        AllocFlags flags = {
            .protection = Protection::READ_WRITE,
            .cacheType = cache,
            .user = false,
            .isPrivate = false,
            .zero = false,
            .allocPhys = true,
            .addrIsHint = false,
            .replace = false,
            .maxProtection = Protection::READ_WRITE
        };

        void* virt = g_KVMM->AllocateBackedPages(pages, obj, 0, nullptr, flags);
        if (virt == nullptr) {
            ReleaseMemoryObject(obj);
            *mapping = PhysMapping{};
            return nullptr;
        }

        mapping->virt = virt;
        mapping->obj = obj;
        return static_cast<uint8_t*>(virt) + misalign;
    }

    void UnmapPhysical(PhysMapping* mapping) {
        if (mapping == nullptr)
            return;
        if (mapping->virt != nullptr)
            g_KVMM->FreePages(mapping->virt);
        if (mapping->obj != nullptr)
            ReleaseMemoryObject(mapping->obj);
        *mapping = PhysMapping{};
    }
}