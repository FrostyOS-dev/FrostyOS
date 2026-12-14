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

#ifndef _VMM_OBJECT_PAGES_HPP
#define _VMM_OBJECT_PAGES_HPP

#include <stdint.h>

#include "FrameTable.hpp"
#include "PageIndex.hpp"
#include "PagingUtil.hpp"
#include "VMM.hpp"

namespace VMM {
    PageIndex::Result ObjInsertFrame(MemoryObject* obj, uint64_t offset, uint64_t phys, uint64_t initialFlags = FrameBits::FLAG_UPTODATE);

    uint64_t ObjTakeSlot(MemoryObject* obj, uint64_t offset);
    void ObjDetachFrame(MemoryObject* obj, uint64_t phys);
    void ObjRemoveFrame(MemoryObject* obj, uint64_t offset);

    void FrameGet(uint64_t phys);
    void FramePut(uint64_t phys);

    enum PinFlags : uint32_t {
        PIN_CREATE = 1,
        PIN_WRITE =  2,
        PIN_NOWAIT = 4
    };

    struct PagePin {
        uint64_t phys;
        MemoryObject* obj;
        uint32_t flags;
        bool counted;
    };

    int PinPage(MemoryObject* obj, uint64_t offset, uint32_t flags, PagePin* out);
    void UnpinPage(PagePin* pin, bool dirtied = false);

    inline void* PinAddress(const PagePin& pin) {
        return to_HHDM(reinterpret_cast<void*>(pin.phys));
    }
}

#endif /* _VMM_OBJECT_PAGES_HPP */