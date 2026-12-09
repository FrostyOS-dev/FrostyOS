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

#include "Heap.hpp"
#include "PageIndex.hpp"
#include "PageMapper.hpp"
#include "Pager.hpp"
#include "PagingUtil.hpp"
#include "PMM.hpp"
#include "VMM.hpp"
#include "VMRegionAllocator.hpp"

#include <new>
#include <spinlock.h>
#include <stdint.h>
#include <stdlib.h>
#include <util.h>

#include <DataStructures/AVLTree.hpp>

namespace VMM {

    KMemCache* g_memObjCache;
    KMemCache* g_anonCache;
    KMemCache* g_entryCache;

    static int InitMemObj(void* obj, void*, int) {
        new (obj) MemoryObject();
        return 0;
    }

    static void DestroyMemObj(void* obj, void*) {
        static_cast<MemoryObject*>(obj)->~MemoryObject();
    }

    static int InitAnon(void* obj, void*, int) {
        new (obj) Anon();
        return 0;
    }

    static int InitEntry(void* obj, void*, int) {
        new (obj) MapEntry();
        return 0;
    }

    static inline Protection WithoutWrite(Protection p) {
        return static_cast<Protection>(static_cast<uint8_t>(p) & ~static_cast<uint8_t>(Protection::WRITE));
    }

    static inline bool isLessOrEqualProt(Protection a, Protection b) {
        uint64_t aProt = static_cast<uint64_t>(a);
        uint64_t bProt = static_cast<uint64_t>(b);
        constexpr uint64_t read = static_cast<uint64_t>(Protection::READ);
        constexpr uint64_t write = static_cast<uint64_t>(Protection::WRITE);
        constexpr uint64_t execute = static_cast<uint64_t>(Protection::EXECUTE);
        if (aProt == bProt)
            return true;
        if ((aProt & read) > (bProt & read))
            return false;
        if ((aProt & write) > (bProt & write))
            return false;
        if ((aProt & execute) > (bProt & execute))
            return false;
        return true;
    }

    static inline FrameDesc& FD(uint64_t phys) {
        return g_frameTable[phys >> PAGE_SIZE_SHIFT];
    }

    static inline Anon* SlotToAnon(uint64_t slot) {
        return reinterpret_cast<Anon*>(slot);
    }

    static inline uint64_t AnonToSlot(Anon* a) {
        return reinterpret_cast<uint64_t>(a);
    }

    static inline void AnonRef(Anon* a) {
        __atomic_fetch_add(&a->refCount, 1, __ATOMIC_ACQ_REL);
    }

    static inline bool AnonIsShared(const Anon* a) {
        return __atomic_load_n(&a->refCount, __ATOMIC_ACQUIRE) > 1;
    }

    static void AnonUnref(Anon* a) {
        if (__atomic_sub_fetch(&a->refCount, 1, __ATOMIC_ACQ_REL) != 0)
            return;
        if (a->physAddr != 0) {
            __atomic_store_n(&FD(a->physAddr).refCount, 0, __ATOMIC_RELEASE);
            g_PMM->FreePage((void*)a->physAddr);
        }
        g_VMMHeap.CacheFree(g_anonCache, a);
    }

    void RefMemObj(MemoryObject* obj) {
        __atomic_fetch_add(&obj->refCount, 1, __ATOMIC_ACQ_REL);
    }

    bool UnrefMemObj(MemoryObject* obj) {
        if (__atomic_sub_fetch(&obj->refCount, 1, __ATOMIC_RELEASE) == 0) {
            __atomic_thread_fence(__ATOMIC_ACQUIRE);
            return true;
        }
        return false;
    }

    bool MemObjIsShared(MemoryObject* obj) {
        return __atomic_load_n(&obj->refCount, __ATOMIC_ACQUIRE) > 1;
    }

    static Anon* NewAnon(uint64_t copyFromPhys, bool zero) {
        Anon* a = static_cast<Anon*>(g_VMMHeap.CacheAlloc(g_anonCache, 0));
        if (a == nullptr)
            return nullptr;
        void* frame = g_PMM->AllocatePage();
        if (frame == nullptr) {
            g_VMMHeap.CacheFree(g_anonCache, a);
            return nullptr;
        }
        if (copyFromPhys != 0)
            memcpy(to_HHDM(frame), to_HHDM((void*)copyFromPhys), PAGE_SIZE);
        else if (zero)
            memset(to_HHDM(frame), 0, PAGE_SIZE);
        a->physAddr = (uint64_t)frame;
        a->refCount = 1;
        a->reserved = 0;
        __atomic_store_n(&FD(a->physAddr).refCount, 1, __ATOMIC_RELEASE);
        return a;
    }

    static void ReleaseSlot(MemoryObject* o, uint64_t slot) {
        if (slot == 0)
            return;
        if (o->kind == ObjectKind::Anon)
            AnonUnref(SlotToAnon(slot));
        else if (o->pager != nullptr) // use the pager when available
            o->pager->FreePage((void*)slot);
        else
            g_PMM->FreePage((void*)slot);
    }

    // lock is held, refCount == 0
    static void DestroyMemoryObject(MemoryObject* obj) {
        assert(obj->attached.Empty());
        obj->pages.Drain([&](uint64_t, uint64_t slot) -> void {
            ReleaseSlot(obj, slot);
        });
        obj->lock.Unlock();
        g_VMMHeap.CacheFree(g_memObjCache, obj);
    }

    static void DestroyUnpublishedMemoryObject(MemoryObject* obj) {
        obj->lock.Lock();
        DestroyMemoryObject(obj);
    }

    static inline MapEntry* CreateEntry() {
        MapEntry* e = static_cast<MapEntry*>(g_VMMHeap.CacheAlloc(g_entryCache, 0));
        if (e != nullptr) {
            e->anonOffset = 0;
            e->objectOffset = 0;
            e->mapper = nullptr;
            e->attach.prev = nullptr;
            e->attach.next = nullptr;
            e->flags.pagerRef = false;
        }
        return e;
    }

    static inline void FreeEntry(MapEntry* e) {
        g_VMMHeap.CacheFree(g_entryCache, e);
    }

    static inline void AttachEntry(MapEntry* e, MemoryObject* obj) {
        obj->attached.PushFront(&e->attach);
    }

    static inline void DetachEntry(MapEntry* e, MemoryObject* obj) {
        obj->attached.Remove(&e->attach);
    }

    static inline MapEntry* EntryFromAttach(ListNode* n) {
        return reinterpret_cast<MapEntry*>(reinterpret_cast<uint8_t*>(n) - offsetof(MapEntry, attach));
    }

    static inline void PagerAttach(MapEntry* e, MemoryObject* obj) {
        if (obj->pager == nullptr)
            return;
        e->flags.pagerRef = true;
        obj->pager->OnAttach(obj->pagerData);
    }

    bool InitCaches() {
        if (!PageIndex::InitCache())
            return false;
        g_memObjCache = g_VMMHeap.CacheCreate("VMM::MemoryObject", sizeof(MemoryObject), 8, InitMemObj, DestroyMemObj, nullptr, 0);
        if (g_memObjCache == nullptr)
            return false;
        g_anonCache = g_VMMHeap.CacheCreate("VMM::Anon", sizeof(Anon), 8, InitAnon, nullptr, nullptr, 0);
        if (g_anonCache == nullptr)
            return false;
        g_entryCache = g_VMMHeap.CacheCreate("VMM::MapEntry", sizeof(MapEntry), 8, InitEntry, nullptr, nullptr, 0);
        return g_entryCache != nullptr;
    }

    MemoryObject* CreateMemObj() {
        MemoryObject* obj = static_cast<MemoryObject*>(g_VMMHeap.CacheAlloc(g_memObjCache, 0));
        if(obj != nullptr) {
            obj->size = 0;
            obj->refCount = 0;
            obj->pager = nullptr;
            obj->pagerData = nullptr;
            obj->kind = ObjectKind::Backed; // anon map must be set explicitly
        }
        return obj;
    }

    VMM::VMM() : m_pageMapper(nullptr), m_vmRegionAllocator(nullptr), m_mapEntries() {

    }

    VMM::VMM(PageMapper* pageMapper, VMRegionAllocator* vmRegionAllocator) : m_pageMapper(pageMapper), m_vmRegionAllocator(vmRegionAllocator), m_mapEntries() {

    }

    VMM::~VMM() {

    }

    void VMM::Init(PageMapper* pageMapper, VMRegionAllocator* vmRegionAllocator) {
        m_pageMapper = pageMapper;
        m_vmRegionAllocator = vmRegionAllocator;
    }

    void VMM::Delete() {
        m_mapEntriesLock.Lock();
        m_mapEntries.Drain([&](MapEntry* e) -> void {
            ReleaseEntry(e, false);
        });
        m_mapEntriesLock.Unlock();
    }

    void* VMM::AllocateAnonPages(uint64_t count, AllocFlags flags) {
        return AllocateAnonPages(count, nullptr, flags);
    }

    void* VMM::AllocateAnonPages(uint64_t count, void* addr, AllocFlags allocFlags) {
        if (count == 0 || g_defaultPager == nullptr || !isLessOrEqualProt(allocFlags.protection, allocFlags.maxProtection))
            return nullptr;

        // Step 1: get a VM region. doing this first as it is more likely to fail (whilst still being quite unlikely), and easier to cleanup
        void* pages = nullptr;
        if (addr == nullptr)
            pages = m_vmRegionAllocator->AllocatePages(count);
        else {
            pages = m_vmRegionAllocator->AllocatePages(addr, count);
            if (pages == nullptr) {
                if (allocFlags.addrIsHint)
                    pages = m_vmRegionAllocator->AllocatePages(count);
                else if (allocFlags.replace) {
                    m_mapEntriesLock.Lock();
                    m_vmRegionAllocator->Lock();
                    bool rc = Internal_FreePages(addr, count, true, false);
                    m_mapEntriesLock.Unlock();
                    if (!rc) {
                        m_vmRegionAllocator->Unlock();
                        return nullptr;
                    }
                    pages = m_vmRegionAllocator->AllocatePages(addr, count, false);
                    m_vmRegionAllocator->Unlock();
                    if (pages == nullptr && allocFlags.addrIsHint)
                        pages = m_vmRegionAllocator->AllocatePages(count);
                }
            }
        }
        if (pages == nullptr)
            return nullptr;

        // Step 2: put together the anon map
        MemoryObject* anon = CreateMemObj();
        if (anon == nullptr) {
            m_vmRegionAllocator->FreePages(pages, count);
            return nullptr;
        }

        anon->size = count; // pages
        anon->refCount = 1;
        anon->kind = ObjectKind::Anon;

        MapEntry* entry = CreateEntry(); // allocate this now for easier error handling
        if (entry == nullptr) {
            g_VMMHeap.CacheFree(g_memObjCache, anon);
            m_vmRegionAllocator->FreePages(pages, count);
            return nullptr;
        }


        // Step 3: Allocate physical addresses if requested
        if (allocFlags.allocPhys) {
            bool ok = true;
            for (uint64_t i = 0; i < count && ok; i++) {
                Anon* a = NewAnon(0, allocFlags.zero);
                if (a == nullptr) {
                    ok = false;
                    break;
                }
                if (anon->pages.Insert(i * PAGE_SIZE, AnonToSlot(a)) != PageIndex::Result::Ok) {
                    AnonUnref(a);
                    ok = false;
                    break;
                }
            }
            if (!ok) {
                DestroyUnpublishedMemoryObject(anon);
                FreeEntry(entry);
                m_vmRegionAllocator->FreePages(pages, count);
                return nullptr;
            }
            for (uint64_t i = 0; i < count; i++)
                m_pageMapper->MapPage(((uint64_t)pages + i * PAGE_SIZE), SlotToAnon(anon->pages.Get(i * PAGE_SIZE))->physAddr, allocFlags.protection, allocFlags.user, allocFlags.cacheType);
        }

        // Step 4: Build the map entry
        entry->startVirt = (uint64_t)pages;
        entry->endVirt = (uint64_t)pages + count * PAGE_SIZE;
        entry->anon = anon; // offset 0
        entry->object = nullptr;
        entry->flags.protection = allocFlags.protection;
        entry->flags.maxProtection = allocFlags.maxProtection;
        entry->flags.cacheType = allocFlags.cacheType;
        entry->flags.user = allocFlags.user;
        entry->flags.needsCopy = false;
        entry->flags.isPrivate = allocFlags.isPrivate;
        entry->flags.zero = allocFlags.zero;
        entry->mapper = m_pageMapper;

        m_mapEntriesLock.Lock();
        m_mapEntries.Insert(entry, (uint64_t)pages);
        m_mapEntriesLock.Unlock();

        if (allocFlags.allocPhys)
            m_pageMapper->InvalidatePages((uint64_t)pages, count);

        return pages;
    }

    void* VMM::AllocateBackedPages(uint64_t count, MemoryObject* obj, uint64_t offset, void* addr, AllocFlags allocFlags) {
        if (count == 0 || obj == nullptr || !isLessOrEqualProt(allocFlags.protection, allocFlags.maxProtection))
            return nullptr;

        uint64_t page = offset >> PAGE_SIZE_SHIFT;
        if (page + count < page)
            return nullptr;

        // Step 1: get a VM region. doing this first as it is more likely to fail (whilst still being quite unlikely), and easier to cleanup
        void* pages = nullptr;
        if (addr == nullptr)
            pages = m_vmRegionAllocator->AllocatePages(count);
        else {
            pages = m_vmRegionAllocator->AllocatePages(addr, count);
            if (pages == nullptr) {
                if (allocFlags.addrIsHint)
                    pages = m_vmRegionAllocator->AllocatePages(count);
                else if (allocFlags.replace) {
                    m_mapEntriesLock.Lock();
                    m_vmRegionAllocator->Lock();
                    bool rc = Internal_FreePages(addr, count, true, false);
                    m_mapEntriesLock.Unlock();
                    if (!rc) {
                        m_vmRegionAllocator->Unlock();
                        return nullptr;
                    }
                    pages = m_vmRegionAllocator->AllocatePages(addr, count, false);
                    m_vmRegionAllocator->Unlock();
                    if (pages == nullptr && allocFlags.addrIsHint)
                        pages = m_vmRegionAllocator->AllocatePages(count);
                }
            }
        }
        if (pages == nullptr)
            return nullptr;

        // Step 2: Get a MapEntry
        MapEntry* entry = CreateEntry();
        if (entry == nullptr) {
            m_vmRegionAllocator->FreePages(pages, count);
            return nullptr;
        }

        // Step 3: Get an anonymous MemoryObject if it is a private mapping
        MemoryObject* anon = nullptr;

        if (allocFlags.isPrivate) {
            anon = CreateMemObj();
            if (anon == nullptr) {
                FreeEntry(entry);
                m_vmRegionAllocator->FreePages(pages, count);
                return nullptr;
            }

            anon->size = count; // pages
            anon->refCount = 1;
            anon->kind = ObjectKind::Anon;
        }

        // Step 4: Build the MapEntry
        entry->startVirt = (uint64_t)pages;
        entry->endVirt = entry->startVirt + count * PAGE_SIZE;
        entry->anon = anon;
        entry->object = obj;
        entry->objectOffset = offset;
        entry->flags.protection = allocFlags.protection;
        entry->flags.maxProtection = allocFlags.maxProtection;
        entry->flags.cacheType = allocFlags.cacheType;
        entry->flags.user = allocFlags.user;
        entry->flags.needsCopy = false;
        entry->flags.isPrivate = allocFlags.isPrivate;
        entry->flags.zero = false;
        entry->mapper = m_pageMapper;

        // Step 5: Allocate physical addresses if requested
        obj->lock.Lock();
        if (allocFlags.allocPhys) {
            for (uint64_t i = 0; i < count; i++) {
                if (page + i >= obj->size)
                    break;
                uint64_t phys = 0;
                if (!obj->pager->GetPage(obj, offset + i * PAGE_SIZE, &phys, false)) {
                    obj->lock.Unlock();
                    if (i > 0) { // don't leave the pages mapped before this one pointing into a region we are about to give back
                        m_pageMapper->UnmapPages((uint64_t)pages, i);
                        m_pageMapper->InvalidatePages((uint64_t)pages, i, true);
                    }
                    if (allocFlags.isPrivate)
                        DestroyUnpublishedMemoryObject(anon);
                    FreeEntry(entry);
                    m_vmRegionAllocator->FreePages(pages, count);
                    return nullptr;
                }
                m_pageMapper->MapPage(((uint64_t)pages + i * PAGE_SIZE), phys, WithoutWrite(allocFlags.protection), allocFlags.user, allocFlags.cacheType);
            }
        }

        RefMemObj(obj);
        AttachEntry(entry, obj);
        obj->lock.Unlock();
        PagerAttach(entry, obj);

        m_mapEntriesLock.Lock();
        m_mapEntries.Insert(entry, (uint64_t)pages);
        m_mapEntriesLock.Unlock();

        if (allocFlags.allocPhys)
            m_pageMapper->InvalidatePages((uint64_t)pages, count);

        return pages;
    }

    void* VMM::AllocMemObjAnonPages(uint64_t count, void* pagerData, uint64_t offset, AllocFlags flags, MemoryObject** objOut, DefaultPager* pager) {
        if (count == 0 || pagerData == nullptr || !isLessOrEqualProt(flags.protection, flags.maxProtection))
            return nullptr;

        // Step 1: get a VM region. doing this first as it is more likely to fail (whilst still being quite unlikely), and easier to cleanup
        void* pages = m_vmRegionAllocator->AllocatePages(count);
        if (pages == nullptr)
            return nullptr;

        // Step 2: put together the memory object
        bool createdObj = false;
        uint64_t oldSize = 0;
        MemoryObject* obj = nullptr;
        if (objOut != nullptr)
            obj = *objOut;
        if (obj == nullptr) {
            obj = CreateMemObj();
            if (obj == nullptr) {
                m_vmRegionAllocator->FreePages(pages, count);
                return nullptr;
            }
            createdObj = true;

            obj->pager = pager;
            obj->pagerData = pagerData;
            obj->size = count;
            obj->refCount = 1;
            obj->kind = ObjectKind::Backed;
            obj->lock.Lock();
        } else {
            RefMemObj(obj);
            obj->lock.Lock();
            oldSize = obj->size;
            obj->size += count;
        }

        MapEntry* entry = CreateEntry(); // allocate this now for easier error handling
        if (entry == nullptr) {
            if (!createdObj)
                obj->size = oldSize;
            if (UnrefMemObj(obj))
                DestroyMemoryObject(obj);
            else
                obj->lock.Unlock();
            m_vmRegionAllocator->FreePages(pages, count);
            return nullptr;
        }

        // Step 3: build the page list
        if (flags.allocPhys) {
            uint64_t done = 0;
            for (; done < count; done++) {
                void* frame = g_PMM->AllocatePage();
                if (frame == nullptr)
                    break;
                if (flags.zero)
                    memset(to_HHDM(frame), 0, PAGE_SIZE);
                if (obj->pages.Insert(offset + done * PAGE_SIZE, (uint64_t)frame) != PageIndex::Result::Ok) {
                    g_PMM->FreePage(frame);
                    break;
                }
                m_pageMapper->MapPage((uint64_t)pages + done * PAGE_SIZE, (uint64_t)frame, flags.protection, flags.user, flags.cacheType); // TODO: check failure
            }
            if (done != count) { // unwind what was built
                for (uint64_t j = 0; j < done; j++) {
                    m_pageMapper->UnmapPage((uint64_t)pages + j * PAGE_SIZE);
                    ReleaseSlot(obj, obj->pages.Remove(offset + j * PAGE_SIZE));
                }
                if (done > 0)
                    m_pageMapper->InvalidatePages((uint64_t)pages, done, true);
                FreeEntry(entry);
                if (!createdObj)
                    obj->size = oldSize;
                if (UnrefMemObj(obj))
                    DestroyMemoryObject(obj);
                else
                    obj->lock.Unlock();
                m_vmRegionAllocator->FreePages(pages, count);
                return nullptr;
            }
        }

        // Step 4: build the map entry
        entry->anon = nullptr;
        entry->object = obj;
        entry->objectOffset = offset;
        entry->startVirt = (uint64_t)pages;
        entry->endVirt = (uint64_t)pages + count * PAGE_SIZE;
        entry->flags.protection = flags.protection;
        entry->flags.maxProtection = flags.maxProtection;
        entry->flags.cacheType = flags.cacheType;
        entry->flags.user = flags.user;
        entry->flags.needsCopy = false;
        entry->flags.isPrivate = flags.isPrivate;
        entry->flags.zero = flags.zero;
        entry->mapper = m_pageMapper;
        AttachEntry(entry, obj);

        obj->lock.Unlock();

        m_mapEntriesLock.Lock();
        m_mapEntries.Insert(entry, (uint64_t)pages);
        m_mapEntriesLock.Unlock();

        if (objOut != nullptr)
            *objOut = obj;

        if (flags.allocPhys)
            m_pageMapper->InvalidatePages((uint64_t)pages, count);

        return pages;
    }

    bool VMM::FreePages(void* virtAddr, uint64_t count, bool multipleRegions) {
        return Internal_FreePages(virtAddr, count, multipleRegions, true);
    }

    bool VMM::RemapPages(void* virtAddr, uint64_t totalCount, Protection prot, bool user, CacheType cacheType, bool multipleRegions) {
        uint64_t virt = reinterpret_cast<uint64_t>(virtAddr);

        bool full = false;
        if (totalCount == 0) {
            full = true;
            totalCount = 1;
            if (multipleRegions)
                return false;
        }
        
        if (m_vmRegionAllocator == nullptr || virt < m_vmRegionAllocator->GetStart() || (virt + totalCount * PAGE_SIZE) > m_vmRegionAllocator->GetEnd())
            return false; // outside the region
        
        bool first = true;
        uint64_t currentCount = 0;
        bool shootdown = false;

        while (currentCount < totalCount) {
            m_mapEntriesLock.Lock();

            uint64_t count = 1;
            if (first && !multipleRegions)
                count = totalCount;

            MapEntry* entry = full ? m_mapEntries.Find(virt) : m_mapEntries.FindLE(virt);
            if (entry == nullptr || (full && entry->startVirt != virt) || (!full && entry->endVirt < virt + count * PAGE_SIZE)) {
                m_mapEntriesLock.Unlock();
                return false;
            }

            if (!isLessOrEqualProt(prot, entry->flags.maxProtection)) {
                m_mapEntriesLock.Unlock();
                return false;
            }

            if (!first && multipleRegions)
                count = MIN((entry->endVirt - entry->startVirt) >> PAGE_SIZE_SHIFT, totalCount - currentCount);

            if (!full && (entry->startVirt != virt || entry->endVirt != virt + count * PAGE_SIZE)) {
                uint64_t start = entry->startVirt;
                uint64_t end = entry->endVirt;
                bool needLower = entry->startVirt < virt;
                bool needUpper = entry->endVirt > virt + count * PAGE_SIZE;
                MapEntry* spares[2] = {needLower ? CreateEntry() : nullptr, needUpper ? CreateEntry() : nullptr,};
                if ((needLower && spares[0] == nullptr) || (needUpper && spares[1] == nullptr)) {
                    m_mapEntriesLock.Unlock();
                    return false;
                }
                if (needLower) {
                    MapEntry* newEntry = SplitMapEntry(entry, (virt - entry->startVirt) >> PAGE_SIZE_SHIFT, spares[0]);
                    m_mapEntries.Insert(newEntry, newEntry->startVirt);
                    entry = newEntry;
                }
                if (needUpper) {
                    MapEntry* newEntry = SplitMapEntry(entry, count, spares[1]);
                    m_mapEntries.Insert(newEntry, newEntry->startVirt);
                }
                bool rc = m_vmRegionAllocator->ResizeAllocatedRegion((void*)start, (end - start) >> PAGE_SIZE_SHIFT, (void*)virt, count);
                assert(rc);
            } else if (full)
                count = (entry->endVirt - entry->startVirt) >> PAGE_SIZE_SHIFT;

            MemoryObject* anon = entry->anon;
            MemoryObject* obj = entry->object;

            const uint64_t len = entry->endVirt - entry->startVirt;

            if (anon != nullptr) {
                anon->lock.Lock();
                if (obj != nullptr)
                    obj->lock.Lock();

                const bool priv = entry->flags.isPrivate;
                const bool needsCopy = entry->flags.needsCopy;
                const Protection roProt = WithoutWrite(prot);

                anon->pages.ForEachFrom([&](uint64_t off, uint64_t slot) -> bool {
                    if (off >= entry->anonOffset + len)
                        return false;
                    bool ro = priv && (needsCopy || AnonIsShared(SlotToAnon(slot)));
                    m_pageMapper->RemapPage(entry->startVirt + (off - entry->anonOffset), ro ? roProt : prot, user, cacheType);
                    return true;
                }, entry->anonOffset);

                if (obj != nullptr) {
                    obj->pages.ForEachFrom([&](uint64_t off, uint64_t) -> bool {
                        if (off >= entry->objectOffset + len)
                            return false;
                        uint64_t rel = off - entry->objectOffset;
                        if (anon->pages.Get(entry->anonOffset + rel) != 0)
                            return true;
                        m_pageMapper->RemapPage(entry->startVirt + rel, priv ? roProt : prot, user, cacheType);
                        return true;
                    }, entry->objectOffset);
                    obj->lock.Unlock();
                }

                anon->lock.Unlock();
            } else if (obj != nullptr) {
                obj->lock.Lock();
                obj->pages.ForEachFrom([&](uint64_t offset, uint64_t) -> bool {
                    if (offset >= entry->objectOffset + len)
                        return false;
                    m_pageMapper->RemapPage(virt + offset - entry->objectOffset, prot, user, cacheType);
                    return true;
                }, entry->objectOffset);
                obj->lock.Unlock();
            }

            Protection oldProt = entry->flags.protection;
            bool wasUser = entry->flags.user;

            entry->flags.protection = prot;
            entry->flags.user = user;

            m_mapEntriesLock.Unlock(); // need to hold the lock for the whole function to ensure it can't be unmapped on us part way through

            shootdown |= (user ^ wasUser ) || !isLessOrEqualProt(oldProt, prot);

            currentCount += count;
            first = false;
            virt += count * PAGE_SIZE;
        }

        m_pageMapper->InvalidatePages((uint64_t)virtAddr, totalCount, shootdown);
        return true;
    }

    bool VMM::MapPages(void* virtAddr, uint64_t count) {
        m_mapEntriesLock.Lock();

        MapEntry* entry = m_mapEntries.FindLE((uint64_t)virtAddr);
        if (entry == nullptr || entry->endVirt <= (uint64_t)virtAddr || ((uint64_t)virtAddr + count * PAGE_SIZE) > entry->endVirt || entry->anon == nullptr) {
            m_mapEntriesLock.Unlock();
            return false;
        }
        MemoryObject* anon = entry->anon;

        anon->lock.Lock();

        uint64_t first = ((uint64_t)virtAddr - entry->startVirt) >> PAGE_SIZE_SHIFT;
        for (uint64_t i = first; i < first + count; i++) {
            Anon* a = NewAnon(0, entry->flags.zero);
            if (a == nullptr) {
                anon->lock.Unlock();
                m_mapEntriesLock.Unlock();
                return false;
            }
            PageIndex::Result r = anon->pages.Insert(entry->anonOffset + i * PAGE_SIZE, AnonToSlot(a));
            if (r != PageIndex::Result::Ok) {
                AnonUnref(a);
                if (r == PageIndex::Result::NoMem) {
                    anon->lock.Unlock();
                    m_mapEntriesLock.Unlock();
                    return false;
                }
                continue;
            }
            m_pageMapper->MapPage(entry->startVirt + i * PAGE_SIZE, a->physAddr, entry->flags.protection, entry->flags.user, entry->flags.cacheType);
        }

        anon->lock.Unlock();
        
        m_mapEntriesLock.Unlock();
        
        m_pageMapper->InvalidatePages((uint64_t)virtAddr, count, false); // Not a permission reduction, shootdown is not required
        return true;
    }

    static bool FaultMatchesProt(Protection prot, PageFaultCode c) {
        switch (prot) {
        case Protection::READ:
            return !c.write && !c.execute;
            break;
        case Protection::WRITE:
            return c.write && !c.execute;
            break;
        case Protection::EXECUTE:
            return c.execute;
            break;
        case Protection::READ_WRITE:
            return !c.execute;
            break;
        case Protection::READ_EXECUTE:
            return !c.write;
            break;
        case Protection::READ_WRITE_EXECUTE:
            return true;
            break;
        }
        return false;
    }

    bool VMM::HandlePageFault(PageFaultCode code, uint64_t virtAddr, bool* busError) {
        if (busError != nullptr)
            *busError = false;
        if (m_vmRegionAllocator == nullptr || virtAddr < m_vmRegionAllocator->GetStart() || virtAddr >= m_vmRegionAllocator->GetEnd())
            return false; // outside the region

        m_mapEntriesLock.Lock();
        MapEntry* entry = m_mapEntries.FindLE(virtAddr);
        if (entry == nullptr || virtAddr >= entry->endVirt || (entry->anon == nullptr && entry->object == nullptr) || !FaultMatchesProt(entry->flags.protection, code)) {
            m_mapEntriesLock.Unlock();
            return false;
        }

        if (code.write && entry->flags.needsCopy && !ResolveNeedsCopy(entry)) {
            m_mapEntriesLock.Unlock();
            return false;
        }

        MemoryObject* anon = entry->anon;
        MemoryObject* obj = entry->object;
        virtAddr = ALIGN_DOWN(virtAddr, PAGE_SIZE);
        const uint64_t rel = virtAddr - entry->startVirt;
        const uint64_t anonKey = entry->anonOffset + rel;
        uint64_t objKey = entry->objectOffset + rel;
        const Protection prot = entry->flags.protection;
        const CacheType cacheType = entry->flags.cacheType;
        const bool user = entry->flags.user;
        const bool zero = entry->flags.zero;
        const bool isPrivate = entry->flags.isPrivate;
        const bool needsCopy = entry->flags.needsCopy;

        // Lock handoff
        if (anon != nullptr)
            anon->lock.Lock();
        if (obj != nullptr)
            obj->lock.Lock();
        m_mapEntriesLock.Unlock();

        bool result = false;
        bool bus = false;

        if (obj != nullptr && (objKey >> PAGE_SIZE_SHIFT) >= obj->size)
            bus = true;
        else if (anon == nullptr) {
            uint64_t phys = 0;
            if (!obj->pager->GetPage(obj, objKey, &phys, code.write))
                bus = true;
            else
                result = code.present ? m_pageMapper->RemapPage(virtAddr, prot, user, cacheType)
                                      : m_pageMapper->MapPage(virtAddr, phys, prot, user, cacheType);
        } else {
            const uint64_t slot = anon->pages.Get(anonKey);
            if (slot != 0) {
                Anon* ap = SlotToAnon(slot);
                const bool needsCow = isPrivate && (needsCopy || AnonIsShared(ap));
                if (code.write && needsCow) {
                    Anon* na = NewAnon(ap->physAddr, false);
                    if (na != nullptr) {
                        const bool replaced = m_pageMapper->GetPhysicalAddr(virtAddr) != 0;
                        if (m_pageMapper->MapPage(virtAddr, na->physAddr, prot, user, cacheType)) {
                            anon->pages.Replace(anonKey, AnonToSlot(na));
                            if (replaced)
                                m_pageMapper->InvalidatePages(virtAddr, 1, true);
                            AnonUnref(ap);
                            result = true;
                        } else
                            AnonUnref(na);
                    }
                } else {
                    const bool replaced = m_pageMapper->GetPhysicalAddr(virtAddr) != 0;
                    const Protection mp = needsCow ? WithoutWrite(prot) : prot;
                    result = code.present ? m_pageMapper->RemapPage(virtAddr, mp, user, cacheType)
                                          : m_pageMapper->MapPage(virtAddr, ap->physAddr, mp, user, cacheType);
                    if (replaced)
                        m_pageMapper->InvalidatePages(virtAddr, 1, true);
                }
            } else if (obj != nullptr) {
                uint64_t phys = 0;
                if (!obj->pager->GetPage(obj, objKey, &phys, code.write))
                    bus = true;
                else if (code.write) {
                    Anon* na = NewAnon(phys, false);
                    if (na != nullptr) {
                        if (anon->pages.Insert(anonKey, AnonToSlot(na)) != PageIndex::Result::Ok)
                            AnonUnref(na);
                        else {
                            const bool replaced = m_pageMapper->GetPhysicalAddr(virtAddr) != 0;
                            if (m_pageMapper->MapPage(virtAddr, na->physAddr, prot, user, cacheType)) {
                                if (replaced)
                                    m_pageMapper->InvalidatePages(virtAddr, 1, true);
                                result = true;
                            } else {
                                anon->pages.Remove(anonKey);
                                AnonUnref(na);
                            }
                        }
                    }
                } else {
                    const bool replaced = m_pageMapper->GetPhysicalAddr(virtAddr) != 0;
                    result = m_pageMapper->MapPage(virtAddr, phys, WithoutWrite(prot), user, cacheType);
                    if (replaced)
                        m_pageMapper->InvalidatePages(virtAddr, 1, true);
                }
            } else {
                Anon* na = NewAnon(0, zero);
                if (na != nullptr) {
                    if (anon->pages.Insert(anonKey, AnonToSlot(na)) != PageIndex::Result::Ok)
                        AnonUnref(na);
                    else {
                        const Protection mp = (isPrivate && needsCopy) ? WithoutWrite(prot) : prot;
                        const bool replaced = m_pageMapper->GetPhysicalAddr(virtAddr) != 0;
                        if (m_pageMapper->MapPage(virtAddr, na->physAddr, mp, user, cacheType)) {
                            if (replaced)
                                m_pageMapper->InvalidatePages(virtAddr, 1, true);
                            result = true;
                        } else {
                            anon->pages.Remove(anonKey);
                            AnonUnref(na);
                        }
                    }
                }
            }
        }

        if (obj != nullptr)
            obj->lock.Unlock();
        if (anon != nullptr)
            anon->lock.Unlock();
        if (busError != nullptr)
            *busError = bus;
        return result;
    }

    bool VMM::PrepareAccess(const void* addr, size_t size, bool write, bool user) {
        if (size == 0)
            return true;
        if (!ValidateAccess(addr, size, write ? Protection::WRITE : Protection::READ, user))
            return false;

        uint64_t end = (uint64_t)addr + size;
        for (uint64_t virt = ALIGN_DOWN((uint64_t)addr, PAGE_SIZE); virt < end; virt += PAGE_SIZE) {
            if (PageIsReady(virt, write))
                continue;
            // Simulate a page fault to force the memory to be paged in
            PageFaultCode code = { .present = false, .write = write, .user = user, .execute = false };
            if (!HandlePageFault(code, virt))
                return false;
        }
        return true;
    }

    bool VMM::ValidateRead(const void* addr, size_t size, bool user) {
        return ValidateAccess(addr, size, Protection::READ, user);
    }

    bool VMM::ValidateWrite(const void* addr, size_t size, bool user) {
        return ValidateAccess(addr, size, Protection::WRITE, user);
    }

    bool VMM::CopyStringFromUser(char* kernelDst, const void* userSrc, size_t maxSize, size_t* outSize, bool user) {
        uint64_t virtAddr = reinterpret_cast<uint64_t>(userSrc);
        size_t totalCopied = 0;

        if (maxSize == 0) {
            if (outSize != nullptr)
                *outSize = 0;
            return false;
        }

        m_mapEntriesLock.Lock();

        while (totalCopied < maxSize) {
            MapEntry* entry = m_mapEntries.FindLE(virtAddr);
            if (entry == nullptr) {
                m_mapEntriesLock.Unlock();
                if (outSize != nullptr)
                    *outSize = totalCopied;
                return false; // Unmapped memory hit
            }

            Protection prot = entry->flags.protection;

            // Verify bounds and READ permissions
            if (virtAddr < entry->startVirt || virtAddr >= entry->endVirt || (user && !entry->flags.user) || (static_cast<uint8_t>(prot) & static_cast<uint8_t>(Protection::READ)) == 0) {
                m_mapEntriesLock.Unlock();
                if (outSize != nullptr)
                    *outSize = totalCopied;
                return false; // Access violation
            }

            uint64_t pageIndex = (virtAddr - entry->startVirt) >> PAGE_SIZE_SHIFT;
            uint64_t pageOffset = virtAddr & (PAGE_SIZE - 1);
            size_t bytesInPage = PAGE_SIZE - pageOffset;
            size_t bytesInRegion = entry->endVirt - virtAddr;
            size_t bytesToProcess = MIN(bytesInPage, MIN(bytesInRegion, maxSize - totalCopied));

            if (entry->object != nullptr) {
                MemoryObject* o = entry->object;
                o->lock.Lock();
                const bool pastEOF = ((entry->objectOffset + pageIndex * PAGE_SIZE) >> PAGE_SIZE_SHIFT) >= o->size;
                o->lock.Unlock();
                if (pastEOF) {
                    m_mapEntriesLock.Unlock();
                    if (outSize != nullptr)
                        *outSize = totalCopied;
                    return false;
                }
            }

            const char* srcHHDM = nullptr;
            bool isZeroPage = false;
            MemoryObject* held = nullptr;

            // Step 1: Resolve HHDM pointer or demand-zero state
            if (entry->anon != nullptr) {
                MemoryObject* anon = entry->anon;
                anon->lock.Lock();
                uint64_t slot = anon->pages.Get(pageIndex * PAGE_SIZE + entry->anonOffset);
                if (slot != 0 && SlotToAnon(slot)->physAddr != 0) {
                    srcHHDM = reinterpret_cast<const char*>(to_HHDM(SlotToAnon(slot)->physAddr)) + pageOffset;
                    held = anon;
                } else
                    anon->lock.Unlock();

                if (srcHHDM == nullptr && entry->object != nullptr) { // private file page not yet copied
                    MemoryObject* obj = entry->object;
                    obj->lock.Lock();
                    uint64_t phys = obj->pages.Get(entry->objectOffset + pageIndex * PAGE_SIZE);
                    if (phys != 0) {
                        srcHHDM = reinterpret_cast<const char*>(to_HHDM(phys)) + pageOffset;
                        held = obj;
                    } else
                        obj->lock.Unlock();
                }
                if (srcHHDM == nullptr && entry->flags.zero)
                    isZeroPage = true;
            } else if (entry->object != nullptr) {
                MemoryObject* obj = entry->object;
                obj->lock.Lock();
                uint64_t phys = obj->pages.Get(entry->objectOffset + pageIndex * PAGE_SIZE);
                if (phys != 0) {
                    srcHHDM = reinterpret_cast<const char*>(to_HHDM(phys)) + pageOffset;
                    held = obj;
                } else {
                    if (entry->flags.zero)
                        isZeroPage = true;
                    obj->lock.Unlock();
                }
            }

            // Step 2: Handle unpopulated file-backed pages safely
            if (srcHHDM == nullptr && !isZeroPage) {
                // Memory is mapped but frame isn't in RAM yet (e.g., pager needs to load it).
                // Unlock m_mapEntries, trigger Page Fault to bring frame into RAM, then retry.
                m_mapEntriesLock.Unlock();
                PageFaultCode code = { .present = false, .write = false, .user = user, .execute = false };
                if (!HandlePageFault(code, virtAddr)) {
                    if (outSize != nullptr)
                        *outSize = totalCopied;
                    return false; // Pager failed to load page
                }
                m_mapEntriesLock.Lock();
                continue; // Retry this address now that it's paged in
            }

            // Step 3: Copy & scan bytes
            if (isZeroPage) {
                // Demand-zero page: first byte is '\0'
                kernelDst[totalCopied] = '\0';
                m_mapEntriesLock.Unlock();
                if (outSize != nullptr)
                    *outSize = totalCopied + 1;
                return true; // Successfully found null terminator!
            }

            for (size_t i = 0; i < bytesToProcess; ++i) {
                char c = srcHHDM[i];
                kernelDst[totalCopied] = c;
                totalCopied++;

                if (c == '\0') {
                    if (held != nullptr)
                        held->lock.Unlock();
                    m_mapEntriesLock.Unlock();
                    if (outSize != nullptr)
                        *outSize = totalCopied;
                    return true; // Null terminator reached
                }
            }

            if (held != nullptr)
                held->lock.Unlock();

            virtAddr += bytesToProcess;
        }

        m_mapEntriesLock.Unlock();

        // Reached maxSize without seeing '\0'
        if (outSize != nullptr)
            *outSize = totalCopied;
        return false;
    }

    bool VMM::Fork(VMM* other) {
        other->m_mapEntriesLock.Lock();
        m_mapEntriesLock.Lock();
        bool success = true;
        other->m_mapEntries.ForEach([&](uint64_t virt, MapEntry* e) -> bool {
            MapEntry* c = CreateEntry();
            if (c == nullptr) {
                success = false;
                return false;
            }

            c->startVirt = e->startVirt;
            c->endVirt = e->endVirt;
            c->anon = e->anon;
            c->anonOffset = e->anonOffset;
            c->object = e->object;
            c->objectOffset = e->objectOffset;

            if (e->anon != nullptr)
                RefMemObj(e->anon);

            if (e->object != nullptr)
                RefMemObj(e->object);

            if (e->anon != nullptr && e->flags.isPrivate) {
                e->flags.needsCopy = true;
                if ((static_cast<uint8_t>(e->flags.protection) & static_cast<uint8_t>(Protection::WRITE))) {
                    Protection ro = WithoutWrite(e->flags.protection);
                    uint64_t lo = UINT64_MAX;
                    uint64_t hi = 0;
                    e->anon->lock.Lock();
                    e->anon->pages.ForEachFrom([&](uint64_t off, uint64_t) -> bool {
                        if (off >= e->anonOffset + (e->endVirt - e->startVirt))
                            return false;
                        uint64_t rel = off - e->anonOffset;
                        other->m_pageMapper->RemapPage(e->startVirt + rel, ro, e->flags.user, e->flags.cacheType);
                        if ((rel >> PAGE_SIZE_SHIFT) < lo)
                            lo = rel >> PAGE_SIZE_SHIFT;
                        if ((rel >> PAGE_SIZE_SHIFT) > hi)
                            hi = rel >> PAGE_SIZE_SHIFT;
                        return true;
                    }, e->anonOffset);
                    e->anon->lock.Unlock();
                    if (lo != UINT64_MAX)
                        other->m_pageMapper->InvalidatePages(e->startVirt + (lo << PAGE_SIZE_SHIFT), hi - lo + 1, true);
                }
            }

            c->flags = e->flags;
            c->mapper = m_pageMapper;

            if (c->object != nullptr) {
                c->object->lock.Lock();
                AttachEntry(c, c->object);
                c->object->lock.Unlock();
                if (c->flags.pagerRef)
                    c->object->pager->OnAttach(c->object->pagerData);
            }
            m_mapEntries.Insert(c, c->startVirt);
            return true;
        });
        m_mapEntriesLock.Unlock();
        other->m_mapEntriesLock.Unlock();
        return success;
    }

    PageMapper* VMM::GetPageMapper() {
        return m_pageMapper;
    }

    VMRegionAllocator* VMM::GetAllocator() {
        return m_vmRegionAllocator;
    }

    void VMM::DumpRegions(fd_t fd) {
        fprintf(fd, "\nMap Entries:\n");
        m_mapEntriesLock.Lock();
        m_mapEntries.ForEach([fd](uint64_t key, MapEntry* entry) -> bool {
            fprintf(fd, "Entry: %lx-%lx, offset = %lx, anonMap = %p, memoryObject = %p, Flags:\n\tprot = %x\n\tcacheType = %x\n\tuser = %s, needsCopy = %s, isPrivate = %s, zero = %s\n", entry->startVirt, entry->endVirt, entry->objectOffset, entry->anon, entry->object, entry->flags.protection, entry->flags.cacheType, entry->flags.user ? "true" : "false", entry->flags.needsCopy ? "true" : "false", entry->flags.isPrivate ? "true" : "false", entry->flags.zero ? "true" : "false");
            if (entry->anon != nullptr) {
                MemoryObject* anon = entry->anon;
                anon->lock.Lock();
                fprintf(fd, "Anon MemoryObject: size = %lx refCount = %lu\n", anon->size, anon->refCount);
                anon->lock.Unlock();
            }
            if (entry->object != nullptr) {
                MemoryObject* obj = entry->object;
                obj->lock.Lock();
                fprintf(fd, "MemoryObject: size = %lx, refCount = %lu, pager = %p, pagerData = %p\n", obj->size, obj->refCount, obj->pager, obj->pagerData);
                obj->lock.Unlock();
            }
            fputc(fd, '\n');
            return true;
        });
        m_mapEntriesLock.Unlock();
        fputc(fd, '\n');
    }

    MapEntry* VMM::SplitMapEntry(MapEntry* entry, uint64_t lowerPages, MapEntry* spare) {
        MemoryObject* obj = entry->object;
        if (obj != nullptr)
            obj->lock.Lock();

        spare->startVirt = entry->startVirt + lowerPages * PAGE_SIZE;
        spare->endVirt = entry->endVirt;
        spare->flags = entry->flags;
        spare->mapper = entry->mapper;

        if (entry->anon != nullptr) {
            spare->anonOffset = entry->anonOffset + lowerPages * PAGE_SIZE;
            spare->anon = entry->anon;
            RefMemObj(spare->anon);
        } else
            spare->anon = nullptr;
        if (entry->object != nullptr) {
            spare->objectOffset = entry->objectOffset + lowerPages * PAGE_SIZE;
            spare->object = entry->object;
            RefMemObj(spare->object);
            AttachEntry(spare, obj);
        } else
            spare->object = nullptr;

        entry->endVirt = spare->startVirt;

        if (obj != nullptr) {
            obj->lock.Unlock();
            if (spare->flags.pagerRef)
                obj->pager->OnAttach(obj->pagerData);
        }
        return spare;
    }

    bool VMM::Internal_FreePages(void* virtAddr, uint64_t totalCount, bool multipleRegions, bool lock) {
        uint64_t virt = reinterpret_cast<uint64_t>(virtAddr);

        bool full = false;
        if (totalCount == 0) {
            full = true;
            totalCount = 1;
            if (multipleRegions)
                return false;
        }

        if (m_vmRegionAllocator == nullptr || virt < m_vmRegionAllocator->GetStart() || (virt + totalCount * PAGE_SIZE) > m_vmRegionAllocator->GetEnd())
            return false; // outside the region

        bool first = true;
        uint64_t currentCount = 0;

        while (currentCount < totalCount) {
            if (lock)
                m_mapEntriesLock.Lock();

            uint64_t count = 1;
            if (first && !multipleRegions)
                count = totalCount;

            MapEntry* entry = full ? m_mapEntries.Find(virt) : m_mapEntries.FindLE(virt);
            if (entry == nullptr || (full && entry->startVirt != virt) || (!full && entry->endVirt < virt + count * PAGE_SIZE)) {
                if (lock)
                    m_mapEntriesLock.Unlock();
                return false;
            }

            if (!first && multipleRegions)
                count = MIN((entry->endVirt - entry->startVirt) >> PAGE_SIZE_SHIFT, totalCount - currentCount);

            if (!full && (entry->startVirt != virt || entry->endVirt != virt + count * PAGE_SIZE)) {
                bool needLower = entry->startVirt < virt;
                bool needUpper = entry->endVirt > virt + count * PAGE_SIZE;
                MapEntry* spares[2] = {needLower ? CreateEntry() : nullptr, needUpper ? CreateEntry() : nullptr,};
                if ((needLower && spares[0] == nullptr) || (needUpper && spares[1] == nullptr)) {
                    if (lock)
                        m_mapEntriesLock.Unlock();
                    return false;
                }
                if (needLower)
                    entry = SplitMapEntry(entry, (virt - entry->startVirt) >> PAGE_SIZE_SHIFT, spares[0]);
                else
                    m_mapEntries.Remove(entry);
                if (needUpper) {
                    MapEntry* newEntry = SplitMapEntry(entry, count, spares[1]);
                    m_mapEntries.Insert(newEntry, newEntry->startVirt);
                }
            } else {
                if (full)
                    count = (entry->endVirt - entry->startVirt) >> PAGE_SIZE_SHIFT;
                m_mapEntries.Remove(entry);
            }

            if (lock)
                m_mapEntriesLock.Unlock();

            ReleaseEntry(entry, true);

            m_vmRegionAllocator->FreePages(reinterpret_cast<void*>(virt), count, full, lock);

            first = false;
            currentCount += count;
            virt += count * PAGE_SIZE;
        }

        return true;
    }

    bool VMM::ValidateAccess(const void* addr, size_t size, Protection need, bool user) {
        uint64_t virt = (uint64_t)addr;
        if (size == 0)
            return true;
        if (size > UINT64_MAX - virt)
            return false;
        uint64_t end = virt + size;
        uint8_t needBits = static_cast<uint8_t>(need);

        m_mapEntriesLock.Lock();
        bool ok = true;
        while (virt < end) {
            MapEntry* e = m_mapEntries.FindLE(virt);
            if (e == nullptr || virt >= e->endVirt || (user && !e->flags.user) || (static_cast<uint8_t>(e->flags.protection) & needBits) != needBits) {
                ok = false;
                break;
            }
            virt = e->endVirt;
        }
        m_mapEntriesLock.Unlock();
        return ok;
    }

    bool VMM::PageIsReady(uint64_t virt, bool write) {
        m_mapEntriesLock.Lock();
        MapEntry* e = m_mapEntries.FindLE(virt);
        if (e == nullptr || virt >= e->endVirt) {
            m_mapEntriesLock.Unlock();
            return false;
        }
        uint64_t rel = virt - e->startVirt;

        if (e->object != nullptr) {
            e->object->lock.Lock();
            const bool pastEOF = ((e->objectOffset + rel) >> PAGE_SIZE_SHIFT) >= e->object->size;
            e->object->lock.Unlock();
            if (pastEOF) {
                m_mapEntriesLock.Unlock();
                return false;
            }
        }

        bool ready = false;

        if (e->anon != nullptr) {
            e->anon->lock.Lock();
            uint64_t slot = e->anon->pages.Get(e->anonOffset + rel);
            Anon* a = SlotToAnon(slot);
            ready = slot != 0 && a->physAddr != 0 && (!write || !(e->flags.isPrivate && (e->flags.needsCopy || AnonIsShared(a))));
            e->anon->lock.Unlock();
        }

        if (!ready && e->object != nullptr && (e->anon == nullptr || !write)) {
            e->object->lock.Lock();
            ready = e->object->pages.Get(e->objectOffset + rel) != 0;
            e->object->lock.Unlock();
        }
        m_mapEntriesLock.Unlock();
        return ready;
    }

    bool VMM::ResolveNeedsCopy(MapEntry* e) {
        MemoryObject* old = e->anon;
        if (old == nullptr || !MemObjIsShared(old)) {
            e->flags.needsCopy = false;
            return true;
        }

        const uint64_t len = e->endVirt - e->startVirt;
        MemoryObject* fresh = CreateMemObj();
        if (fresh == nullptr)
            return false;
        fresh->size = len >> PAGE_SIZE_SHIFT;
        fresh->refCount = 1;
        fresh->kind = ObjectKind::Anon;

        bool ok = true;
        old->lock.Lock();
        old->pages.ForEachFrom([&](uint64_t off, uint64_t slot) -> bool {
            if (off >= e->anonOffset + len)
                return false;
            AnonRef(SlotToAnon(slot));
            if (fresh->pages.Insert(off - e->anonOffset, slot) != PageIndex::Result::Ok) {
                AnonUnref(SlotToAnon(slot));
                ok = false;
                return false;
            }
            return true;
        }, e->anonOffset);
        old->lock.Unlock();

        if (!ok) {
            DestroyUnpublishedMemoryObject(fresh);
            return false;
        }

        e->anon = fresh;
        e->anonOffset = 0;
        e->flags.needsCopy = false;

        old->lock.Lock();
        if (UnrefMemObj(old))
            DestroyMemoryObject(old);
        else
            old->lock.Unlock();
        return true;
    }

    void VMM::ReleaseEntry(MapEntry* e, bool invalidate) {
        const uint64_t len = e->endVirt - e->startVirt;
        const bool exclusive = e->flags.isPrivate && !e->flags.needsCopy;
        MemoryObject* anon = e->anon;
        MemoryObject* obj = e->object;

        DefaultPager* hookPager = nullptr;
        void* hookData = nullptr;
        if (obj != nullptr && e->flags.pagerRef) {
            hookPager = obj->pager;
            hookData = obj->pagerData;
        }

        uint64_t lo = UINT64_MAX;
        uint64_t hi = 0;
        auto unmap = [&](uint64_t rel) {
            uint64_t idx = rel >> PAGE_SIZE_SHIFT;
            if (idx < lo)
                lo = idx;
            if (idx > hi)
                hi = idx;
            m_pageMapper->UnmapPage(e->startVirt + rel);
        };

        if (anon != nullptr) {
            anon->lock.Lock();
            anon->pages.ForEachFrom([&](uint64_t off, uint64_t) -> bool {
                if (off >= e->anonOffset + len)
                    return false;
                unmap(off - e->anonOffset);
                return true;
            }, e->anonOffset);
            anon->lock.Unlock();
        }
        if (obj != nullptr) {
            obj->lock.Lock();
            obj->pages.ForEachFrom([&](uint64_t off, uint64_t) -> bool {
                if (off >= e->objectOffset + len)
                    return false;
                unmap(off - e->objectOffset);
                return true;
            }, e->objectOffset);
            obj->lock.Unlock();
        }
        if (invalidate && lo != UINT64_MAX)
            m_pageMapper->InvalidatePages(e->startVirt + (lo << PAGE_SIZE_SHIFT), hi - lo + 1, true);

        if (anon != nullptr) {
            anon->lock.Lock();
            if (exclusive) {
                anon->pages.ForEachFrom([&](uint64_t off, uint64_t slot) -> bool {
                    if (off >= e->anonOffset + len)
                        return false;
                    anon->pages.Remove(off);
                    ReleaseSlot(anon, slot);
                    return true;
                }, e->anonOffset);
            }
            if (UnrefMemObj(anon))
                DestroyMemoryObject(anon);
            else
                anon->lock.Unlock();
        }
        if (obj != nullptr) {
            obj->lock.Lock();
            DetachEntry(e, obj);
            if (UnrefMemObj(obj))
                DestroyMemoryObject(obj);
            else
                obj->lock.Unlock();
        }
        FreeEntry(e);

        if (hookPager != nullptr)
            hookPager->OnDetach(hookData);
    }


    void ReleaseMemoryObject(MemoryObject* obj) {
        if (UnrefMemObj(obj))
            DestroyUnpublishedMemoryObject(obj);
    }

    void TruncateMemoryObject(MemoryObject* obj, uint64_t newSizePages) {
        assert(obj->kind == ObjectKind::Backed);
        const uint64_t cutoff = newSizePages << PAGE_SIZE_SHIFT;

        obj->lock.Lock();
        if (newSizePages >= obj->size) {
            obj->size = newSizePages;
            obj->lock.Unlock();
            return;
        }
        obj->size = newSizePages;

        for (ListNode* n = obj->attached.head; n != nullptr; n = n->next) {
            MapEntry* e = EntryFromAttach(n);
            const uint64_t len = e->endVirt - e->startVirt;
            if (e->objectOffset + len <= cutoff)
                continue;

            const uint64_t fromOff = e->objectOffset > cutoff ? e->objectOffset : cutoff;
            const uint64_t va = e->startVirt + (fromOff - e->objectOffset);
            const uint64_t pages = (e->endVirt - va) >> PAGE_SIZE_SHIFT;

            e->mapper->UnmapRange(va, pages);
            e->mapper->InvalidatePages(va, pages, true);
            e->mapper->ReclaimTables(va, pages);
        }
        obj->lock.Unlock();

        uint64_t frames[256];
        uint64_t from = cutoff;
        while (true) {
            size_t count = 0;
            uint64_t off = 0;
            uint64_t slot = 0;
            obj->lock.Lock();
            while (count < 256 && obj->pages.FindGE(from, &off, &slot)) {
                obj->pages.Remove(off);
                frames[count++] = slot;
                from = off + PAGE_SIZE;
            }
            obj->lock.Unlock();

            for (size_t i = 0; i < count; i++)
                ReleaseSlot(obj, frames[i]);
            if (count < 256)
                break;
        }
    }
}