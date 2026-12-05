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

#include <assert.h>
#include <stdint.h>
#include <string.h>
#include <util.h>

namespace VMM {
    constexpr uint32_t PI_BITS = 6;
    constexpr uint32_t PI_FANOUT = 1u << PI_BITS;

    struct PageIndexNode {
        uint64_t bitmap;
        uint64_t entry[PI_FANOUT];
    };

    namespace {
        constexpr uint32_t MAX_HEIGHT = 9; // 52 bits of page index, 6 * 9 = 54
        constexpr uint64_t MAX_INDEX = UINT64_MAX >> PAGE_SIZE_SHIFT;

        KMemCache* g_nodeCache = nullptr;

        int InitNode(void* obj, void*, int) {
            memset(obj, 0, sizeof(PageIndexNode));
            return 0;
        }

        PageIndexNode* AllocNode() {
            PageIndexNode* n = static_cast<PageIndexNode*>(g_VMMHeap.CacheAlloc(g_nodeCache, 0));
            if (n != nullptr)
                memset(n, 0, sizeof(PageIndexNode));
            return n;
        }

        void FreeNode(PageIndexNode* n) {
            g_VMMHeap.CacheFree(g_nodeCache, n);
        }

        inline PageIndexNode* Child(PageIndexNode* n, uint32_t d) {
            return reinterpret_cast<PageIndexNode*>(n->entry[d]);
        }

        inline uint32_t Digit(uint64_t idx, uint32_t level) {
            return (idx >> (PI_BITS * (level - 1))) & (PI_FANOUT - 1);
        }

        inline uint64_t Capacity(uint32_t height) {
            return height >= MAX_HEIGHT ? UINT64_MAX : (uint64_t)1 << (PI_BITS * height);
        }

        bool FindFrom(PageIndexNode* n, uint32_t level, uint64_t base, uint64_t idx, uint64_t* outIdx, uint64_t* outVal) {
            const uint32_t shift = PI_BITS * (level - 1);
            uint32_t start = 0;
            if (idx > base)
                start = (uint32_t)((idx - base) >> shift);
            uint64_t mask = n->bitmap & (UINT64_MAX << start);
            while (mask != 0) {
                uint32_t d = __builtin_ctzll(mask);
                uint64_t childBase = base + ((uint64_t)d << shift);
                if (level == 1) {
                    *outIdx = childBase;
                    *outVal = n->entry[d];
                    return true;
                }
                if (FindFrom(Child(n, d), level - 1, childBase, idx, outIdx, outVal))
                    return true;
                mask &= mask - 1;
            }
            return false;
        }

        void DrainNode(PageIndexNode* n, uint32_t level, uint64_t base, FunctionRef<void (uint64_t, uint64_t)> cb) {
            const uint32_t shift = PI_BITS * (level - 1);
            uint64_t mask = n->bitmap;
            while (mask != 0) {
                uint32_t d = __builtin_ctzll(mask);
                mask &= mask - 1;
                uint64_t childBase = base + ((uint64_t)d << shift);
                if (level == 1)
                    cb(childBase << PAGE_SIZE_SHIFT, n->entry[d]);
                else
                    DrainNode(Child(n, d), level - 1, childBase, cb);
            }
            FreeNode(n);
        }
    }

    PageIndex::PageIndex() : m_root(nullptr), m_height(0) {

    }

    PageIndex::~PageIndex() {
        assert(m_root == nullptr);
    }

    uint64_t PageIndex::Get(uint64_t offset) {
        const uint64_t idx = offset >> PAGE_SIZE_SHIFT;
        if (m_root == nullptr || idx >= Capacity(m_height))
            return 0;
        PageIndexNode* n = m_root;
        for (uint32_t level = m_height; level > 1; level--) {
            uint32_t d = Digit(idx, level);
            if (!((n->bitmap >> d) & 1))
                return 0;
            n = Child(n, d);
        }
        uint32_t d = Digit(idx, 1);
        return ((n->bitmap >> d) & 1) ? n->entry[d] : 0;
    }

    PageIndex::Result PageIndex::Set(uint64_t offset, uint64_t value, bool allowReplace, uint64_t* old) {
        assert(value != 0);
        const uint64_t idx = offset >> PAGE_SIZE_SHIFT;
        if (old != nullptr)
            *old = 0;

        if (m_root == nullptr) {
            uint32_t h = 1;
            while (h < MAX_HEIGHT && idx >= Capacity(h))
                h++;
            m_root = AllocNode();
            if (m_root == nullptr)
                return Result::NoMem;
            m_height = h;
        } else {
            while (idx >= Capacity(m_height)) {
                PageIndexNode* r = AllocNode();
                if (r == nullptr)
                    return Result::NoMem;
                r->entry[0] = reinterpret_cast<uint64_t>(m_root);
                r->bitmap = 1;
                m_root = r;
                m_height++;
            }
        }

        PageIndexNode* n = m_root;
        PageIndexNode* createdParent = nullptr;
        uint32_t createdDigit = 0;
        for (uint32_t level = m_height; level > 1; level--) {
            uint32_t d = Digit(idx, level);
            if (!((n->bitmap >> d) & 1)) {
                PageIndexNode* c = AllocNode();
                if (c == nullptr) { // clean up
                    if (createdParent != nullptr) {
                        PageIndexNode* chain = Child(createdParent, createdDigit);
                        createdParent->bitmap &= ~((uint64_t)1 << createdDigit);
                        createdParent->entry[createdDigit] = 0;
                        while (chain != nullptr) {
                            PageIndexNode* next = chain->bitmap != 0 ? Child(chain, __builtin_ctzll(chain->bitmap)) : nullptr;
                            FreeNode(chain);
                            chain = next;
                        }
                    }

                    if (m_root != nullptr && m_root->bitmap == 0) {
                        FreeNode(m_root);
                        m_root = nullptr;
                        m_height = 0;
                    }
                    return Result::NoMem;
                }

                if (createdParent == nullptr) {
                    createdParent = n;
                    createdDigit = d;
                }
                n->entry[d] = reinterpret_cast<uint64_t>(c);
                n->bitmap |= (uint64_t)1 << d;
            }
            n = Child(n, d);
        }

        uint32_t d = Digit(idx, 1);
        if ((n->bitmap >> d) & 1) {
            if (!allowReplace)
                return Result::Exists;
            if (old != nullptr)
                *old = n->entry[d];
        } else
            n->bitmap |= (uint64_t)1 << d;
        n->entry[d] = value;
        return Result::Ok;
    }

    PageIndex::Result PageIndex::Insert(uint64_t offset, uint64_t value) {
        return Set(offset, value, false, nullptr);
    }

    PageIndex::Result PageIndex::Replace(uint64_t offset, uint64_t value, uint64_t* old) {
        return Set(offset, value, true, old);
    }

    uint64_t PageIndex::Remove(uint64_t offset) {
        const uint64_t idx = offset >> PAGE_SIZE_SHIFT;
        if (m_root == nullptr || idx >= Capacity(m_height))
            return 0;

        PageIndexNode* path[MAX_HEIGHT + 1];
        PageIndexNode* n = m_root;
        for (uint32_t level = m_height; level > 1; level--) {
            path[level] = n;
            uint32_t d = Digit(idx, level);
            if (((n->bitmap >> d) & 1) == 0)
                return 0;
            n = Child(n, d);
        }
        path[1] = n;
        uint32_t d = Digit(idx, 1);
        if (((n->bitmap >> d) & 1) == 0)
            return 0;
        uint64_t old = n->entry[d];
        n->entry[d] = 0;
        n->bitmap &= ~((uint64_t)1 << d);

        for (uint32_t level = 1; level <= m_height && path[level]->bitmap == 0; level++) {
            FreeNode(path[level]);
            if (level == m_height) {
                m_root = nullptr;
                m_height = 0;
                return old;
            }
            uint32_t pd = Digit(idx, level + 1);
            path[level + 1]->entry[pd] = 0;
            path[level + 1]->bitmap &= ~((uint64_t)1 << pd);
        }

        while (m_height > 1 && m_root->bitmap == 1) {
            PageIndexNode* child = Child(m_root, 0);
            FreeNode(m_root);
            m_root = child;
            m_height--;
        }
        return old;
    }

    bool PageIndex::FindGE(uint64_t offset, uint64_t* foundOffset, uint64_t* value) {
        if (m_root == nullptr)
            return false;
        uint64_t idx = offset >> PAGE_SIZE_SHIFT;
        if (offset & (PAGE_SIZE - 1)) {
            if (idx >= MAX_INDEX)
                return false;
            idx++; // round up
        }
        if (idx >= Capacity(m_height))
            return false;
        uint64_t foundIdx = 0;
        uint64_t foundVal = 0;
        if (!FindFrom(m_root, m_height, 0, idx, &foundIdx, &foundVal))
            return false;
        if (foundOffset != nullptr)
            *foundOffset = foundIdx << PAGE_SIZE_SHIFT;
        if (value != nullptr)
            *value = foundVal;
        return true;
    }

    void PageIndex::ForEachFrom(FunctionRef<bool (uint64_t offset, uint64_t value)> cb, uint64_t startOffset) {
        uint64_t next = startOffset;
        uint64_t off = 0;
        uint64_t val = 0;

        while (FindGE(next, &off, &val)) {
            if (!cb(off, val))
                return;
            if ((off >> PAGE_SIZE_SHIFT) >= MAX_INDEX)
                return;
            next = off + PAGE_SIZE;
        }
    }

    void PageIndex::ForEach(FunctionRef<bool (uint64_t offset, uint64_t value)> cb) {
        ForEachFrom(cb, 0);
    }

    void PageIndex::Drain(FunctionRef<void (uint64_t offset, uint64_t value)> cb) {
        PageIndexNode* root = m_root;
        uint32_t height = m_height;
        m_root = nullptr;
        m_height = 0;
        if (root != nullptr)
            DrainNode(root, height, 0, cb);
    }

    bool PageIndex::IsEmpty() const {
        return m_root == nullptr;
    }

    bool PageIndex::InitCache() {
        g_nodeCache = g_VMMHeap.CacheCreate("VMM::PageIndexNode", sizeof(PageIndexNode), 8, InitNode, nullptr, nullptr, 0);
        return g_nodeCache != nullptr;
    }


}