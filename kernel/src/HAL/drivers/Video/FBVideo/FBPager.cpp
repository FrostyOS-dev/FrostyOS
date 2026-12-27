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

#include "FBDisplay.hpp"
#include "FBPager.hpp"

#include <stdint.h>
#include <util.h>

#include <Memory/ObjectPages.hpp>
#include <Memory/PageIndex.hpp>
#include <Memory/Pager.hpp>
#include <Memory/VMM.hpp>

namespace Video {

    FBDisplayPager::FBDisplayPager() {

    }

    FBDisplayPager::~FBDisplayPager() {

    }

    void* FBDisplayPager::AllocatePage() {
        return nullptr; // not a valid operation
    }

    bool FBDisplayPager::GetPage(VMM::MemoryObject* obj, uint64_t offset, uint64_t* outPhys, bool write) {
        (void)write;
        offset = ALIGN_DOWN(offset, PAGE_SIZE);
        if ((offset >> PAGE_SIZE_SHIFT) >= obj->size)
            return false;

        FBDisplay* display = static_cast<FBDisplay*>(obj->pagerData);
        if (display == nullptr)
            return false;

        uint64_t base = display->GetAperturePhys();
        if (base == 0)
            return false;

        uint64_t phys = obj->pages.Get(offset);
        if (phys == 0) {
            phys = base + offset;
            if (VMM::ObjInsertFrame(obj, offset, phys) != VMM::PageIndex::Result::Ok)
                return false;
        }
        *outPhys = phys;
        return true;
    }

    void FBDisplayPager::FreePage(void* page) {
        (void)page;
    }

    void FBDevPager::OnAttach(void* pagerData) {
        static_cast<FBDisplay*>(pagerData)->FBDevAttach();
    }

    void FBDevPager::OnDetach(void* pagerData) {
        static_cast<FBDisplay*>(pagerData)->FBDevDetach();
    }

    FBDevPager g_FBDevPager;
}
