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
#include "ObjectPages.hpp"
#include "Pager.hpp"
#include "PMM.hpp"
#include "VMM.hpp"

#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <util.h>

#include <HAL/HAL.hpp>
#include <HAL/Processor.hpp>

namespace VMM {
    PageIndex::Result ObjInsertFrame(MemoryObject* obj, uint64_t offset, uint64_t phys, uint64_t initialFlags) {
        PageIndex::Result r = obj->pages.Insert(offset, phys);
        if (r != PageIndex::Result::Ok)
            return r;
        if (FrameTable::Lookup(phys) != nullptr) {
            FrameTable::Claim(phys, FrameState::Backed, reinterpret_cast<uint64_t>(obj), offset, 1);
            if (initialFlags != 0)
                FrameTable::SetFlag(FrameTable::Get(phys), initialFlags);
        }
        return r;
    }

    uint64_t ObjTakeSlot(MemoryObject* obj, uint64_t offset) {
        uint64_t phys = obj->pages.Remove(offset);
        if (phys != 0)
            ObjDetachFrame(obj, phys);
        return phys;
    }

    void ObjDetachFrame(MemoryObject* obj, uint64_t phys) {
        FrameDesc* d = FrameTable::Lookup(phys);
        if (d == nullptr) {
            if (obj->pager != nullptr)
                obj->pager->FreePage(reinterpret_cast<void*>(phys));
            return;
        }

        int irq = Processor::DisableInterrupts();
        while (!FrameTable::TestAndSetFlag(*d, FrameBits::FLAG_LOCKED))
            PAUSE();
        __atomic_store_n(&d->owner, 0, __ATOMIC_RELEASE);
        __atomic_store_n(&d->aux, 0, __ATOMIC_RELEASE);
        FrameTable::ClearFlag(*d, FrameBits::FLAG_LOCKED);
        Processor::EnableInterrupts(irq);
    }

    void ObjRemoveFrame(MemoryObject* obj, uint64_t offset) {
        uint64_t phys = ObjTakeSlot(obj, offset);
        if (phys != 0)
            FramePut(phys);
    }

    void FrameGet(uint64_t phys) {
        FrameDesc* d = FrameTable::Lookup(phys);
        if (d == nullptr)
            return;
        uint32_t n = FrameTable::RefInc(*d);
        assert(n > 1);
        (void)n;
    }

    void FramePut(uint64_t phys) {
        FrameDesc* d = FrameTable::Lookup(phys);
        if (d == nullptr)
            return;
        if (FrameTable::RefDec(*d) != 0)
            return;
        if (FrameTable::GetMapCount(*d) != 0)
            PANIC("FramePut: last reference dropped on a frame that is still mapped");
        g_PMM->FreePage(reinterpret_cast<void*>(phys));
    }

    int PinPage(MemoryObject* obj, uint64_t offset, uint32_t flags, PagePin* out) {
        out->phys = 0;
        out->obj = nullptr;
        out->flags = 0;
        out->counted = false;
        assert(obj->kind == ObjectKind::Backed);
        offset = ALIGN_DOWN(offset, PAGE_SIZE);

        obj->lock.Lock();
        if ((offset >> PAGE_SIZE_SHIFT) >= obj->size) {
            obj->lock.Unlock();
            return -EFAULT;
        }
        uint64_t phys = obj->pages.Get(offset);
        if (phys == 0) {
            if ((flags & PIN_CREATE) == 0) {
                obj->lock.Unlock();
                return -ENOENT;
            }
            if (obj->pager == nullptr || !obj->pager->GetPage(obj, offset, &phys, (flags & PIN_WRITE) != 0)) {
                obj->lock.Unlock();
                return -ENOMEM;
            }
        }
        FrameDesc* d = FrameTable::Lookup(phys);
        if (d != nullptr) {
            FrameTable::RefInc(*d);
            FrameTable::SetFlag(*d, FrameBits::FLAG_REFERENCED);
        }
        RefMemObj(obj);
        obj->lock.Unlock();

        out->phys = phys;
        out->obj = obj;
        out->flags = flags;
        out->counted = d != nullptr;
        return 0;
    }

    void UnpinPage(PagePin* pin, bool dirtied) {
        if (pin->obj == nullptr)
            return;
        (void)dirtied;
        if (pin->counted)
            FramePut(pin->phys);
        ReleaseMemoryObject(pin->obj);
        pin->obj = nullptr;
        pin->phys = 0;
        pin->counted = false;
    }
}
