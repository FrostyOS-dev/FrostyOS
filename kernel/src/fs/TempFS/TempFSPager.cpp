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

#include "TempFSPager.hpp"

#include <stdint.h>
#include <spinlock.h>
#include <string.h>
#include <util.h>

#include <DataStructures/AVLTree.hpp>

#include <Memory/Pager.hpp>
#include <Memory/PagingUtil.hpp>
#include <Memory/PMM.hpp>
#include <Memory/VMM.hpp>

namespace FS {

    TempFSPager::TempFSPager() {

    }

    TempFSPager::~TempFSPager() {

    }

    void* TempFSPager::AllocatePage() {
        void* phys = g_PMM->AllocatePage();
        if (phys == nullptr)
            return nullptr;
        memset(to_HHDM(phys), 0, PAGE_SIZE);
        return phys;
    }

    bool TempFSPager::GetPage(VMM::MemoryObject* obj, uint64_t offset, uint64_t* outPhys, bool write) {
        (void)write;
        if ((offset >> PAGE_SIZE_SHIFT) + 1 > obj->size)
            return false;
        uint64_t phys = obj->pages.Get(offset);
        if (phys == 0) {
            void* frame = AllocatePage();
            if (frame == nullptr)
                return false;
            if (obj->pages.Insert(offset, (uint64_t)frame) != VMM::PageIndex::Result::Ok) {
                FreePage(frame);
                return false;
            }
            phys = (uint64_t)frame;
        }
        *outPhys = phys;
        return true;
    }

    void TempFSPager::FreePage(void* page) {
        g_PMM->FreePage(page);
    }

    void TempFSPager::ZeroRange(VMM::MemoryObject* obj, uint64_t from, uint64_t to) {
        if (from >= to)
            return;
        obj->lock.Lock();
        obj->pages.ForEachFrom([&](uint64_t offset, uint64_t phys) -> bool {
            if (offset >= to)
                return false;
            uint64_t s = from > offset ? from - offset : 0;
            uint64_t e = (to - offset) < PAGE_SIZE ? to - offset : PAGE_SIZE;
            memset((uint8_t*)(to_HHDM(phys) + s), 0, e - s);
            return true;
        }, ALIGN_DOWN(from, PAGE_SIZE));
        obj->lock.Unlock();
    }

    void TempFSPager::DiscardPages(VMM::MemoryObject* obj, uint64_t fromOffset) {
        while (true) {
            obj->lock.Lock();
            uint64_t offset = 0;
            uint64_t phys = 0;
            if (!obj->pages.FindGE(fromOffset, &offset, &phys)) {
                obj->lock.Unlock();
                return;
            }
            obj->pages.Remove(offset);
            obj->lock.Unlock();

            FreePage((void*)phys);
        }
    }
}