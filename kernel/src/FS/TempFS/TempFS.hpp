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

#ifndef _TEMPFS_HPP
#define _TEMPFS_HPP

#include <stdint.h>

#include <DataStructures/LinkedList.hpp>

#include <Memory/VMM.hpp>

#include <Scheduling/Process.hpp>

#include "TempFSPager.hpp"

#include "../VFS.hpp"

namespace FS {
    class TempFS : public VFS {
    public:
        TempFS();
        virtual ~TempFS() override;

        virtual int Mount(VNode* nodeCovered, int flags, void* backing, const Credential& cred) override;
        virtual int Unmount() override;
        virtual int StatFS() override;
        virtual int Sync() override;

        virtual FSType GetType() override;

        TempFSPager* GetPager();

    private:
        TempFSPager m_pager;
    };

    class TempFSVNode;

    struct TempFSDirEntry {
        char* name;
        size_t nameLen;
        TempFSVNode* node;
        TempFSVNode* dir;
        TempFSDirEntry* nextLink;
    };

    class TempFSVNode : public VNode {
    public:
        TempFSVNode(VFS* vfs);
        virtual ~TempFSVNode() override;

        virtual int Open(int flags, const Credential& cred) override;
        virtual int Close(int flags, const Credential& cred) override;
        virtual int Read(void* out, size_t size, int flags, uint64_t offset, size_t* bytesRead, const Credential& cred) override;
        virtual int Write(const void* in, size_t size, int flags, uint64_t offset, size_t* bytesWritten, const Credential& cred) override;
        virtual int Lookup(const char* name, size_t nameLen, VNode** out, const Credential& cred) override;
        virtual int Create(VNode* parent, const char* name, size_t nameLen, VAttr* attr, const Credential& cred) override; // Verifying that a child vnode with the same name doesn't already exist is up to the caller.
        virtual int GetAttr(VAttr* out) override;
        virtual int SetAttr(const VAttr& attr) override;
        virtual int GetDents(Dentry* buffer, size_t count, uint64_t offset, size_t* readCount) override;
        virtual int Link(VNode* target, const char* name, size_t nameLen, const Credential& cred) override;
        virtual int Unlink(VNode* child, const char* name, size_t nameLen, const Credential& cred) override;
        virtual int Symlink(const char* path, size_t pathLen, const Credential& cred) override;
        virtual int ReadLink(char* buffer, size_t size, const Credential& cred) override;
        virtual int Mmap(uint64_t offset, size_t size, VMM::MemoryObject** obj, const Credential& cred) override;
        virtual int Munmap() override;
        virtual int Resize(uint64_t newSize, const Credential& cred) override;
        virtual int Rename(VNode* child, const char* oldName, size_t oldNameLen, VNode* newParent, const char* newName, size_t newNameLen, VNode* replaced, const Credential& cred) override;
        virtual int GetName(char* buf, size_t size, size_t* realSize) override; // copy the null-terminated name into buf
        virtual int Ioctl(size_t op, void* arg, int* result, Process* proc, const Credential& cred) override;
        virtual bool HasChildren() override;

        VMM::Protection GetDefaultProt() const;

    private:
        void SyncObjSize(uint64_t minPages);

        bool EnsureMemObj();
        uint64_t CountResidentPages();

        TempFSDirEntry* FindEntry(const char* name, size_t nameLen);
        void AttachEntry(TempFSDirEntry* entry, TempFSVNode* node);
        void DetachEntry(TempFSDirEntry* entry);
        void DropEntry(TempFSDirEntry* entry, const timespec& now);

        void SetPrimaryDir(TempFSVNode* dir);

        TempFSDirEntry* m_links;

        char* m_linkDest;
        size_t m_linkLen;

        VMM::MemoryObject* m_memObj;
        VMM::Protection m_defaultProt;

        LinkedList::RearInsertLinkedList<TempFSDirEntry> m_children;
    };
}

#endif /* _TEMPFS_HPP */