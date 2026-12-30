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

#ifndef _FS_DEVTEMPFS_HPP
#define _FS_DEVTEMPFS_HPP

#include <stdint.h>

#include <DataStructures/LinkedList.hpp>

#include <Memory/VMM.hpp>

#include <Scheduling/Process.hpp>

#include "../VFS.hpp"

class Device;

namespace FS {
    class DevTempFS : public VFS {
    public:
        DevTempFS();
        virtual ~DevTempFS() override;

        virtual int Mount(VNode* nodeCovered, int flags, void* backing, const Credential& cred) override;
        virtual int Unmount() override;
        virtual int StatFS() override;
        virtual int Sync() override;

        virtual FSType GetType() override;
    };

    class DevTempFSVNode : public VNode {
    public:
        DevTempFSVNode(VFS* vfs, Device* dev);
        virtual ~DevTempFSVNode() override;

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
        virtual int RemoveChild(VNode* child) override;
        virtual int Symlink(const char* path, size_t pathLen, const Credential& cred) override;
        virtual int ReadLink(char* buffer, size_t size, const Credential& cred) override;
        virtual int Mmap(uint64_t offset, size_t size, VMM::MemoryObject** obj, const Credential& cred) override;
        virtual int Munmap() override;
        virtual int Resize(uint64_t newSize, const Credential& cred) override;
        virtual int Rename(VNode* child, const char* oldName, size_t oldNameLen, VNode* newParent, const char* newName, size_t newNameLen, VNode* replaced, const Credential& cred) override;
        virtual int GetName(char* buf, size_t size, size_t* realSize) override; // copy the null-terminated name into buf
        virtual int Ioctl(size_t op, void* arg, int* result, Process* proc, const Credential& cred) override;
        virtual int Isatty() override;
        virtual bool HasChildren() override;

        virtual EventWaitQueue* GetPollQueue(uint32_t events) override;
        virtual uint32_t PollReady(uint32_t events) override;

        virtual int OpenDescription(int flags, const Credential& cred, void** priv) override;
        virtual int CloseDescription(void* priv, int flags, const Credential& cred) override;
        virtual int ReadDescription(void* priv, void* out, size_t size, int flags, uint64_t offset, size_t* bytesRead, const Credential& cred) override;
        virtual int WriteDescription(void* priv, const void* in, size_t size, int flags, uint64_t offset, size_t* bytesWritten, const Credential& cred) override;
        virtual int MmapDescription(void* priv, uint64_t offset, size_t size, VMM::MemoryObject** obj, const Credential& cred) override;
        virtual int IoctlDescription(void* priv, size_t op, void* arg, int* result, Process* proc, const Credential& cred) override;
        virtual EventWaitQueue* GetPollQueueDescription(void* priv, uint32_t events) override;
        virtual uint32_t PollReadyDescription(void* priv, uint32_t events) override;

        void SetDevice(Device* dev);
        Device* GetDevice();

    private:
        char* m_name;
        size_t m_nameLen;

        char* m_linkDest;
        size_t m_linkLen;

        Device* m_dev;

        LinkedList::RearInsertLinkedList<DevTempFSVNode> m_children;
    };
}

#endif /* _FS_DEVTEMPFS_HPP */