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

#include "TempFS.hpp"
#include "TempFSPager.hpp"

#include <errno.h>
#include <spinlock.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <util.h>

#include <DataStructures/AVLTree.hpp>

#include <Memory/ObjectPages.hpp>
#include <Memory/PageMapper.hpp>
#include <Memory/PagingUtil.hpp>
#include <Memory/VMM.hpp>

#include <HAL/Time.hpp>

#include "../VFS.hpp"

#define ROOT_DIR_MODE 0755

namespace FS {

    TempFS::TempFS() : m_pager() {
    }

    TempFS::~TempFS() {
    }

    int TempFS::Mount(VNode* nodeCovered, int flags, void* backing, const Credential& cred) {
        timespec time = HAL_GetUnixEpochTime();
        VAttr attr = {VType::DIR, ROOT_DIR_MODE, cred.euid, cred.egid, FSType::TempFS, GetInodeNum(), 2, 0, PAGE_SIZE, time, time, time, 0};

        TempFSVNode* root = new TempFSVNode(this);
        int rc = root->Create(nullptr, nullptr, 0, &attr, cred);
        if (rc < 0) {
            delete root;
            return rc;
        }

        RefVNode(root);

        m_root = root;
        m_nodeCovered = nodeCovered;
        m_next = nullptr;
        m_flags = 0;

        return ESUCCESS;
    }

    int TempFS::Unmount() {
        return -ENOSYS;
    }

    int TempFS::StatFS() {
        return -ENOSYS;
    }

    int TempFS::Sync() {
        return -ENOSYS;
    }

    FSType TempFS::GetType() {
        return FSType::TempFS;
    }

    TempFSPager* TempFS::GetPager() {
        return &m_pager;
    }

    static TempFSDirEntry* NewEntry(const char* name, size_t nameLen) {
        TempFSDirEntry* entry = new TempFSDirEntry{nullptr, nameLen, nullptr, nullptr, nullptr};
        if (entry == nullptr)
            return nullptr;

        entry->name = new char[nameLen + 1];
        if (entry->name == nullptr) {
            delete entry;
            return nullptr;
        }

        memcpy(entry->name, name, nameLen);
        entry->name[nameLen] = '\0';
        return entry;
    }

    static void FreeEntry(TempFSDirEntry* entry) {
        delete[] entry->name;
        delete entry;
    }

    TempFSVNode::TempFSVNode(VFS* vfs) : VNode(vfs), m_links(nullptr), m_linkDest(nullptr), m_linkLen(0), m_memObj(nullptr), m_defaultProt(VMM::Protection::READ_WRITE), m_children() {
    }

    TempFSVNode::~TempFSVNode() {
        assert(m_children.getCount() == 0 && "directory freed while it still has children");
        assert(m_links == nullptr && "vnode freed while it still has a name");
        if (m_memObj != nullptr)
            VMM::ReleaseMemoryObject(m_memObj);
        delete[] m_linkDest;
        UnrefVNode(m_parent);
    }

    int TempFSVNode::Open(int flags, const Credential& cred) {
        return ESUCCESS;
    }

    int TempFSVNode::Close(int flags, const Credential& cred) {
        return ESUCCESS;
    }

    int TempFSVNode::Read(void* out, size_t size, int flags, uint64_t offset, size_t* bytesRead, const Credential& cred) {
        *bytesRead = 0;
        if (offset >= m_attr.size)
            return ESUCCESS;
        if (size > m_attr.size - offset)
            size = m_attr.size - offset;

        size_t done = 0;
        while (done < size) {
            uint64_t pos = offset + done;
            uint64_t pageOff = pos % PAGE_SIZE;
            size_t chunk = MIN((uint64_t)(size - done), (uint64_t)PAGE_SIZE - pageOff);
            VMM::PagePin pin;
            int rc = m_memObj != nullptr ? VMM::PinPage(m_memObj, pos, 0, &pin) : -ENOENT;
            if (rc == 0) {
                memcpy((uint8_t*)out + done, (uint8_t*)VMM::PinAddress(pin) + pageOff, chunk);
                VMM::UnpinPage(&pin);
            } else if (rc == -ENOENT || rc == -EFAULT)
                memset((uint8_t*)out + done, 0, chunk); // hole
            else {
                *bytesRead = done;
                return done > 0 ? ESUCCESS : rc;
            }
            done += chunk;
        }
        *bytesRead = done;
        return ESUCCESS;
    }

    int TempFSVNode::Write(const void* in, size_t size, int flags, uint64_t offset, size_t* bytesWritten, const Credential& cred) {
        *bytesWritten = 0;
        if (offset + size < offset || offset + size > (uint64_t)INT64_MAX)
            return -EFBIG;

        if (!EnsureMemObj())
            return -ENOMEM;

        if (offset > m_attr.size)
            static_cast<TempFS*>(m_vfs)->GetPager()->ZeroRange(m_memObj, m_attr.size, offset);
        SyncObjSize((offset + size + PAGE_SIZE - 1) >> PAGE_SIZE_SHIFT);

        int rc = ESUCCESS;
        size_t done = 0;
        while (done < size) {
            uint64_t pos = offset + done;
            uint64_t pageOff = pos % PAGE_SIZE;
            size_t chunk = MIN((uint64_t)(size - done), (uint64_t)PAGE_SIZE - pageOff);
            VMM::PagePin pin;
            rc = VMM::PinPage(m_memObj, pos, VMM::PIN_CREATE | VMM::PIN_WRITE, &pin);
            if (rc != 0)
                break;
            memcpy((uint8_t*)VMM::PinAddress(pin) + pageOff, (const uint8_t*)in + done, chunk);
            VMM::UnpinPage(&pin, true);
            done += chunk;
        }

        if (offset + done > m_attr.size)
            m_attr.size = offset + done;
        VMM::TruncateMemoryObject(m_memObj, DIV_ROUNDUP(m_attr.size, PAGE_SIZE));
        *bytesWritten = done;
        return done > 0 ? ESUCCESS : rc;
    }

    int TempFSVNode::Lookup(const char* name, size_t nameLen, VNode** out, const Credential& cred) {
        if (name == nullptr || nameLen == 0)
            return -EINVAL;

        TempFSDirEntry* entry = FindEntry(name, nameLen);
        if (entry == nullptr)
            return -ENOENT;

        *out = entry->node;
        return ESUCCESS;
    }

    int TempFSVNode::Create(VNode* parent, const char* name, size_t nameLen, VAttr* attr, const Credential& cred) {
        if ((parent != nullptr && (name == nullptr || nameLen == 0)) || attr == nullptr)
            return -EINVAL;

        TempFSDirEntry* entry = nullptr;
        if (parent != nullptr) {
            entry = NewEntry(name, nameLen);
            if (entry == nullptr)
                return -ENOMEM;
        }

        VAttr tempAttr = *attr;
        tempAttr.size = 0;
        tempAttr.fsBlockSize = PAGE_SIZE;
        memcpy(&m_attr, &tempAttr, sizeof(VAttr));

        m_vfsMounted = nullptr;
        m_refCount = 1; // directory entry's reference

        if (parent != nullptr) {
            TempFSVNode* dir = static_cast<TempFSVNode*>(parent);
            dir->AttachEntry(entry, this);
            dir->m_attr.ctime = attr->mtime;
            dir->m_attr.mtime = attr->mtime;
        }

        return ESUCCESS;
    }

    int TempFSVNode::GetAttr(VAttr* out) {
        if (out == nullptr)
            return -EINVAL;
        memcpy(out, &m_attr, sizeof(VAttr));
        out->blocks = CountResidentPages();
        return ESUCCESS;
    }

    int TempFSVNode::SetAttr(const VAttr& attr) {
        memcpy(&m_attr, &attr, sizeof(VAttr));
        return ESUCCESS;
    }

    int TempFSVNode::GetDents(Dentry* buffer, size_t count, uint64_t offset, size_t* readCount) {
        m_children.lock();
        if (offset >= m_children.getCount()) {
            m_children.unlock();
            *readCount = 0;
            return ESUCCESS;
        }
        
        size_t read = 0;
        m_children.Enumerate([&](TempFSDirEntry* entry, uint64_t i) -> bool {
            if (offset + count == i)
                return false;

            const VAttr& attr = entry->node->m_attr;
            buffer[read] = {attr.inode, static_cast<int64_t>(read), sizeof(Dentry), VFS_GetPosixType(attr.type), ""};
            memcpy(&buffer[read].name, entry->name, entry->nameLen);
            buffer[read].name[entry->nameLen] = 0;

            read++;

            return true;
        }, offset);

        m_children.unlock();
        *readCount = read;
        return 0;
    }

    int TempFSVNode::Link(VNode* target, const char* name, size_t nameLen, const Credential& cred) {
        if (target == nullptr || name == nullptr || nameLen == 0)
            return -EINVAL;

        TempFSVNode* node = static_cast<TempFSVNode*>(target);
        TempFSDirEntry* entry = NewEntry(name, nameLen);
        if (entry == nullptr)
            return -ENOMEM;

        RefVNode(node);
        AttachEntry(entry, node);

        timespec now = HAL_GetUnixEpochTime();
        node->m_attr.nlinks++;
        node->m_attr.ctime = now;
        m_attr.ctime = now;
        m_attr.mtime = now;
        return ESUCCESS;
    }

    int TempFSVNode::Unlink(VNode* child, const char* name, size_t nameLen, const Credential& cred) {
        if (child == nullptr || name == nullptr || nameLen == 0)
            return -EINVAL;

        TempFSDirEntry* entry = FindEntry(name, nameLen);
        if (entry == nullptr || entry->node != child)
            return -ENOENT;

        timespec now = HAL_GetUnixEpochTime();
        DropEntry(entry, now);
        m_attr.ctime = now;
        m_attr.mtime = now;
        return ESUCCESS;
    }

    int TempFSVNode::Symlink(const char* path, size_t pathLen, const Credential& cred) {
        m_linkDest = new char[pathLen + 1];
        strncpy(m_linkDest, path, pathLen);
        m_linkDest[pathLen] = '\0';
        m_linkLen = pathLen;
        return ESUCCESS;
    }

    int TempFSVNode::ReadLink(char* buffer, size_t size, const Credential& cred) {
        if (size <= m_linkLen)
            return -ENAMETOOLONG;
        strncpy(buffer, m_linkDest, m_linkLen);
        buffer[m_linkLen] = '\0';
        return ESUCCESS;
    }

    int TempFSVNode::Mmap(uint64_t offset, size_t size, VMM::MemoryObject** obj, const Credential& cred) {
        if (obj == nullptr || size == 0 || (offset & (PAGE_SIZE - 1)) != 0 || (size & (PAGE_SIZE - 1)) != 0)
            return -EINVAL;
        if (offset + size < offset)
            return -EFBIG;

        if (!EnsureMemObj())
            return -ENOMEM;

        *obj = m_memObj;
        return ESUCCESS;
    }

    int TempFSVNode::Munmap() {
        return -ENOSYS;
    }

    int TempFSVNode::Resize(uint64_t newSize, const Credential& cred) {
        if (newSize > (int64_t)INT64_MAX)
            return -EFBIG;

        uint64_t oldSize = m_attr.size;
        if (newSize == oldSize)
            return ESUCCESS;

        VMM::MemoryObject* obj = m_memObj;
        TempFSPager* pager = static_cast<TempFS*>(m_vfs)->GetPager();

        if (newSize > oldSize) {
            if (obj != nullptr)
                pager->ZeroRange(obj, oldSize, newSize);
            m_attr.size = newSize;
            SyncObjSize(0);
            return ESUCCESS;
        }

        uint64_t newPages = DIV_ROUNDUP(newSize, PAGE_SIZE);
        m_attr.size = newSize;
        if (obj == nullptr)
            return ESUCCESS;

        pager->ZeroRange(obj, newSize, newPages << PAGE_SIZE_SHIFT);

        VMM::TruncateMemoryObject(obj, newPages);
        return ESUCCESS;
    }

    int TempFSVNode::Rename(VNode* child, const char* oldName, size_t oldNameLen, VNode* newParent, const char* newName, size_t newNameLen, VNode* replaced, const Credential& cred) {
        if (child == nullptr || oldName == nullptr || oldNameLen == 0 || newParent == nullptr || newName == nullptr || newNameLen == 0)
            return -EINVAL;

        TempFSVNode* node = static_cast<TempFSVNode*>(child);
        TempFSVNode* dest = static_cast<TempFSVNode*>(newParent);

        TempFSDirEntry* entry = FindEntry(oldName, oldNameLen);
        if (entry == nullptr || entry->node != node)
            return -ENOENT;

        TempFSDirEntry* replacedEntry = nullptr;
        if (replaced != nullptr) {
            replacedEntry = dest->FindEntry(newName, newNameLen);
            if (replacedEntry == nullptr || replacedEntry->node != replaced)
                return -ENOENT;
        }

        char* nameCopy = new char[newNameLen + 1];
        if (nameCopy == nullptr)
            return -ENOMEM;

        memcpy(nameCopy, newName, newNameLen);
        nameCopy[newNameLen] = '\0';

        timespec now = HAL_GetUnixEpochTime();

        if (replacedEntry != nullptr)
            dest->DropEntry(replacedEntry, now);

        if (dest != this)
            DetachEntry(entry);

        delete[] entry->name;
        entry->name = nameCopy;
        entry->nameLen = newNameLen;

        if (dest != this)
            dest->AttachEntry(entry, node);

        node->m_attr.ctime = now;
        m_attr.ctime = now;
        m_attr.mtime = now;
        dest->m_attr.ctime = now;
        dest->m_attr.mtime = now;
        return ESUCCESS;
    }

    int TempFSVNode::GetName(char* buf, size_t size, size_t* realSize) {
        if (m_links == nullptr)
            return -ENOENT;
        if (size <= m_links->nameLen)
            return -ERANGE;
        memcpy(buf, m_links->name, m_links->nameLen);
        *realSize = m_links->nameLen;
        return ESUCCESS;
    }

    int TempFSVNode::Ioctl(size_t op, void* arg, int* result, Process* proc, const Credential& cred) {
        return ENOTTY;
    }

    bool TempFSVNode::HasChildren() {
        return m_children.getCount() != 0;
    }

    VMM::Protection TempFSVNode::GetDefaultProt() const {
        return m_defaultProt;
    }

    void TempFSVNode::SyncObjSize(uint64_t minPages) {
        if (m_memObj == nullptr)
            return;
        uint64_t pages = (m_attr.size + PAGE_SIZE - 1) >> PAGE_SIZE_SHIFT;
        if (minPages > pages)
            pages = minPages;
        m_memObj->lock.Lock();
        m_memObj->size = pages;
        m_memObj->lock.Unlock();
    }

    bool TempFSVNode::EnsureMemObj() {
        if (m_memObj != nullptr)
            return true;

        VMM::MemoryObject* obj = VMM::CreateMemObj();
        if (obj == nullptr)
            return false;

        obj->pager = static_cast<TempFS*>(m_vfs)->GetPager();
        obj->pagerData = this;
        obj->size = (m_attr.size + PAGE_SIZE - 1) >> PAGE_SIZE_SHIFT;
        obj->refCount = 1;
        obj->kind = VMM::ObjectKind::Backed;
        m_memObj = obj;
        return true;
    }

    uint64_t TempFSVNode::CountResidentPages() {
        if (m_memObj == nullptr)
            return 0;
        uint64_t count = 0;
        m_memObj->lock.Lock();
        m_memObj->pages.ForEach([&](uint64_t, uint64_t) -> bool {
            count++;
            return true;
        });
        m_memObj->lock.Unlock();
        return count;
    }

    TempFSDirEntry* TempFSVNode::FindEntry(const char* name, size_t nameLen) {
        TempFSDirEntry* entry = nullptr;

        m_children.lock();
        m_children.Enumerate([&](TempFSDirEntry* e) -> bool {
            if (e->nameLen == nameLen && 0 == memcmp(e->name, name, nameLen)) {
                entry = e;
                return false;
            }

            return true;
        });
        m_children.unlock();

        return entry;
    }

    void TempFSVNode::AttachEntry(TempFSDirEntry* entry, TempFSVNode* node) {
        entry->node = node;
        entry->dir = this;

        if (node->m_links == nullptr) {
            entry->nextLink = nullptr;
            node->m_links = entry;
            node->SetPrimaryDir(this);
        } else {
            entry->nextLink = node->m_links->nextLink;
            node->m_links->nextLink = entry;
        }

        m_children.lock();
        m_children.insert(entry);
        m_children.unlock();
    }

    void TempFSVNode::DetachEntry(TempFSDirEntry* entry) {
        m_children.lock();
        m_children.remove(entry);
        m_children.unlock();

        TempFSVNode* node = entry->node;
        TempFSDirEntry** link = &node->m_links;
        while (*link != entry)
            link = &(*link)->nextLink;
        *link = entry->nextLink;

        if (node->m_links != nullptr)
            node->SetPrimaryDir(node->m_links->dir);
    }

    void TempFSVNode::DropEntry(TempFSDirEntry* entry, const timespec& now) {
        TempFSVNode* node = entry->node;
        DetachEntry(entry);
        FreeEntry(entry);

        if (node->m_attr.type == VType::DIR)
            node->m_attr.nlinks = 0;
        else
            node->m_attr.nlinks--;
        node->m_attr.ctime = now;

        UnrefVNode(node);
    }

    void TempFSVNode::SetPrimaryDir(TempFSVNode* dir) {
        if (m_parent == dir)
            return;
        VNode* old = m_parent;
        RefVNode(dir);
        m_parent = dir;
        UnrefVNode(old);
    }
}
