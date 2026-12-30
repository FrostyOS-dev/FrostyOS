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

#ifndef _FILE_DESCRIPTOR_HPP
#define _FILE_DESCRIPTOR_HPP

#include <stddef.h>
#include <stdint.h>

#include <Memory/VMM.hpp>

#include <Scheduling/Event.hpp>
#include <Scheduling/Mutex.hpp>
#include <Scheduling/Process.hpp>

enum class FDType {
    File,
    Directory,
    Pipe,
    Socket,
    Invalid
};

enum class FDOffsetStart {
    START,
    END,
    CURRENT
};

namespace FS {
    class VNode;
    struct Dentry;
}

class Pipe;

class Process;

namespace Net {
    class Socket;
}

class FileDescriptor {
public:
    FileDescriptor();
    FileDescriptor(Process* proc, FDType type, FS::VNode* vnode);
    FileDescriptor(Process* proc, Pipe* pipe, bool writeEnd);
    FileDescriptor(Process* proc, Net::Socket* socket);
    ~FileDescriptor();

    void Init(Process* proc, FDType type, FS::VNode* vnode);

    int Open(int flags);
    bool isOpen() const;

    int Read(void* buf, size_t count, size_t* realCount);
    int Read(void* buf, size_t count, int64_t offset, size_t* realCount, bool setOffset);

    int Write(const void* buf, size_t count, size_t* realCount);
    int Write(const void* buf, size_t count, int64_t offset, size_t* realCount, bool setOffset);

    int Seek(int64_t offset, FDOffsetStart whence, int64_t* realOffset);

    int GetDents(FS::Dentry* buf, size_t count, size_t* realCount);

    int Ioctl(uint64_t op, void* arg, int* result, Process* currentProc);

    int MapFile(void* hint, size_t length, VMM::Protection prot, VMM::Protection maxProt, int mapFlags, bool user, uint64_t offset, void** addr, VMM::VMM* vmm);

    EventWaitQueue* GetPollQueue(uint32_t events);
    uint32_t PollReady(uint32_t events);

    int GetFlags();
    int GetFlagsAndAccess();
    int SetFlags(int flags);

    void* GetDevicePriv() const;

    FDType GetType() const;
    FS::VNode* GetVNode();
    Net::Socket* GetSocket();

    const Credential& GetCred() const { return m_cred; }

    void Ref();
    void Unref();

private:
    bool IsDevice();

    Process* m_proc; // only used by Open()
    FDType m_type;

    size_t m_offset;
    bool m_open;

    FS::VNode* m_vnode;

    Mutex m_mutex;
    uint64_t m_refCount;

    Credential m_cred;
    int m_flags;
    bool m_canRead;
    bool m_canWrite;

    Pipe* m_pipe;
    bool m_pipeWriteEnd;

    Net::Socket* m_socket;

    void* m_devPriv;
    bool m_devOpened;
};

#endif /* _FILE_DESCRIPTOR_HPP */