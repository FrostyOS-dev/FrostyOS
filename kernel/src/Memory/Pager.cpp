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
#include "Pager.hpp"
#include "PagingUtil.hpp"
#include "PMM.hpp"
#include "VMM.hpp"

#include <stdint.h>
#include <string.h>
#include <util.h>

namespace VMM {
    DefaultPager::DefaultPager() {

    }

    DefaultPager::~DefaultPager() {

    }

    void* DefaultPager::AllocatePage() {
        return g_PMM->AllocatePage();
    }


    bool DefaultPager::GetPage(MemoryObject* obj, uint64_t offset, uint64_t* outPhys, bool write) {
        (void)write;
        if ((offset >> PAGE_SIZE_SHIFT) + 1 > obj->size)
            return false;
        uint64_t phys = obj->pages.Get(offset);
        if (phys == 0) {
            void* frame = AllocatePage();
            if (frame == nullptr)
                return false;
            memset(to_HHDM(frame), 0, PAGE_SIZE);
            if (ObjInsertFrame(obj, offset, (uint64_t)frame) != PageIndex::Result::Ok) {
                FreePage(frame);
                return false;
            }
            phys = (uint64_t)frame;
        }
        *outPhys = phys;
        return true;
    }

    void DefaultPager::FreePage(void* page) {
        g_PMM->FreePage(page);
    }

    void DefaultPager::OnAttach(void*) {        
    }

    void DefaultPager::OnDetach(void*) {        
    }

    DefaultPager* g_defaultPager = nullptr;
}