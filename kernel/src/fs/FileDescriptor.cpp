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

#include "FileDescriptor.hpp"
#include "Pipe.hpp"
#include "VFS.hpp"

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include <asm/ioctls.h>

#include <Memory/VMM.hpp>

#include <Net/Socket.hpp>

#include <Scheduling/Mutex.hpp>

#include <SystemCalls/File.hpp>
#include <SystemCalls/SystemCall.hpp>

#include <tty/TTY.hpp>

FileDescriptor::FileDescriptor() : m_proc(nullptr), m_type(FDType::Invalid), m_offset(0), m_open(false), m_vnode(nullptr), m_refCount(1), m_cred(), m_flags(0), m_canRead(false), m_canWrite(false), m_pipe(nullptr), m_pipeWriteEnd(false), m_socket(nullptr), m_devPriv(nullptr), m_devOpened(false) {

}

FileDescriptor::FileDescriptor(Process* proc, FDType type, FS::VNode* vnode) : m_proc(proc), m_type(type), m_offset(0), m_open(false), m_vnode(vnode), m_refCount(1), m_cred(), m_flags(0), m_canRead(false), m_canWrite(false), m_pipe(nullptr), m_pipeWriteEnd(false), m_socket(nullptr), m_devPriv(nullptr), m_devOpened(false) {

}

FileDescriptor::FileDescriptor(Process* proc, Pipe* pipe, bool writeEnd) : m_proc(proc), m_type(FDType::Pipe), m_offset(0), m_open(false), m_vnode(nullptr), m_refCount(1), m_cred(), m_flags(0), m_canRead(false), m_canWrite(false), m_pipe(pipe), m_pipeWriteEnd(writeEnd), m_socket(nullptr), m_devPriv(nullptr), m_devOpened(false) {

}

FileDescriptor::FileDescriptor(Process* proc, Net::Socket* socket) : m_proc(proc), m_type(FDType::Socket), m_offset(0), m_open(false), m_vnode(nullptr), m_refCount(1), m_cred(), m_flags(0), m_canRead(false), m_canWrite(false), m_pipe(nullptr), m_pipeWriteEnd(false), m_socket(socket), m_devPriv(nullptr), m_devOpened(false) {

}

FileDescriptor::~FileDescriptor() {
    if (m_type == FDType::Socket && m_socket != nullptr) {
        m_socket->Close();
        m_socket->Unref();
        return;
    }
    if (m_vnode != nullptr && m_devOpened)
        m_vnode->CloseDescription(m_devPriv, m_flags, m_cred);
    if (m_vnode != nullptr)
        FS::VFS_Close(m_vnode, m_cred);
    if (m_pipe != nullptr) {
        m_pipe->CloseEnd(m_pipeWriteEnd);
        m_pipe->Unref();
    }
}

void FileDescriptor::Init(Process* proc, FDType type, FS::VNode* vnode) {

}

int FileDescriptor::Open(int flags) {
    m_mutex.Lock();
    if (m_proc == nullptr) {
        m_mutex.Unlock();
        return -EBADF;
    }

    switch (m_type) {
    case FDType::File:
        if (m_vnode == nullptr) {
            m_mutex.Unlock();
            return -EBADF;
        }
        break;
    case FDType::Directory:
        if (m_vnode == nullptr) {
            m_mutex.Unlock();
            return -EBADF;
        }
        break;
    case FDType::Pipe:
        if (m_pipe == nullptr) {
            m_mutex.Unlock();
            return -EBADF;
        }
        break;
    case FDType::Socket:
        if (m_socket == nullptr) {
            m_mutex.Unlock();
            return -EBADF;
        }
        break;
    case FDType::Invalid:
        m_mutex.Unlock();
        return -EBADF;
    }

    int acc = flags & O_ACCMODE;
    m_canRead = (acc == O_RDONLY || acc == O_RDWR);
    m_canWrite = (acc == O_WRONLY || acc == O_RDWR);

    // Creation-time flags and O_CLOEXEC aren't saved here
    m_flags = flags & ~O_OPEN_ONLY_FLAGS;

    m_offset = 0;
    m_cred = m_proc->GetCred();

    if (IsDevice()) {
        int rc = m_vnode->OpenDescription(flags, m_cred, &m_devPriv);
        if (rc < 0) {
            m_devPriv = nullptr;
            m_mutex.Unlock();
            return rc;
        }
        m_devOpened = true;
    }

    m_open = true;
    m_mutex.Unlock();
    return ESUCCESS;
}

bool FileDescriptor::isOpen() const {
    return m_open;
}

int FileDescriptor::Read(void* buf, size_t count, size_t* realCount) {
    return Read(buf, count, m_offset, realCount, true);
}

int FileDescriptor::Read(void* buf, size_t count, int64_t offset, size_t* realCount, bool setOffset) {
    if (buf == nullptr || realCount == nullptr || offset < 0)
        return -EINVAL;

    if (count == 0) {
        *realCount = 0;
        return ESUCCESS;
    }

    if (m_type == FDType::Pipe) { // pipes can't hold the mutex as they can block
        if (!m_open || !m_canRead)
            return -EBADF;
        return m_pipe->Read(buf, count, realCount, (GetFlags() & O_NONBLOCK) > 0);
    }

    if (m_type == FDType::Socket) {
        if (!m_open || !m_canRead)
            return -EBADF;
        Net::RecvParams p = { buf, count, nullptr, 0, (GetFlags() & O_NONBLOCK) > 0};
        Net::RecvResult r{};
        int rc = m_socket->Recv(p, &r);
        *realCount = r.bytes;
        return -rc;
    }

    if (IsDevice()) {
        if (!m_open || !m_canRead)
            return -EBADF;
        size_t n = 0;
        int rc = m_vnode->ReadDescription(m_devPriv, buf, count, GetFlags() & O_NONBLOCK, 0, &n, m_cred);
        *realCount = n;
        return rc;
    }

    m_mutex.Lock();

    if (!m_open) {
        m_mutex.Unlock();
        return -EBADF;
    }

    if (!m_canRead) {
        m_mutex.Unlock();
        return -EBADF;
    }

    int rc = -ENOSYS;

    switch(m_type) {
    case FDType::File: {
        if (m_vnode == nullptr) {
            m_mutex.Unlock();
            return -EBADF;
        }
        size_t bytesRead = 0;
        m_vnode->Lock();
        rc = m_vnode->Read(buf, count, GetFlags() & O_NONBLOCK, offset, &bytesRead, m_cred);
        m_vnode->Unlock();
        offset += bytesRead;
        *realCount = bytesRead;
        if (setOffset)
            m_offset = offset;
        break;
    }
    case FDType::Directory: {
        rc = -EBADF;
        break;
    }
    }

    m_mutex.Unlock();
    return rc;
}

int FileDescriptor::Write(const void* buf, size_t count, size_t* realCount) {
    return Write(buf, count, m_offset, realCount, true);
}

int FileDescriptor::Write(const void* buf, size_t count, int64_t offset, size_t* realCount, bool setOffset) {
    if (buf == nullptr || realCount == nullptr || offset < 0)
        return -EINVAL;

    if (count == 0) {
        *realCount = 0;
        return ESUCCESS;
    }

    if (m_type == FDType::Pipe) { // pipes can't hold the mutex as they can block
        if (!m_open || !m_canWrite)
            return -EBADF;
        return m_pipe->Write(buf, count, realCount, (GetFlags() & O_NONBLOCK) > 0);
    }

    if (m_type == FDType::Socket) {
        if (!m_open || !m_canWrite)
            return -EBADF;
        Net::SendParams p = {buf, count, nullptr, 0, (GetFlags() & O_NONBLOCK) > 0, false};
        size_t sent = 0;
        int rc = m_socket->Send(p, &sent);
        *realCount = sent;
        return -rc;
    }

    if (IsDevice()) {
        if (!m_open || !m_canWrite)
            return -EBADF;
        size_t n = 0;
        int rc = m_vnode->WriteDescription(m_devPriv, buf, count, GetFlags() & O_NONBLOCK, 0, &n, m_cred);
        *realCount = n;
        return rc;
    }

    m_mutex.Lock();

    if (!m_open) {
        m_mutex.Unlock();
        return -EBADF;
    }

    if (!m_canWrite) {
        m_mutex.Unlock();
        return -EBADF;
    }

    int rc = -ENOSYS;

    switch(m_type) {
    case FDType::File: {
        if (m_vnode == nullptr) {
            m_mutex.Unlock();
            return -EBADF;
        }
        bool append = (__atomic_load_n(&m_flags, __ATOMIC_ACQUIRE) & O_APPEND) > 0;
        m_vnode->Lock();
        size_t bytesWritten = 0;
        if (append && setOffset) {
            FS::VAttr attr;
            rc = m_vnode->GetAttr(&attr);
            if (rc < 0) {
                m_vnode->Unlock();
                break;
            }
            offset = attr.size;
        }
        rc = m_vnode->Write(buf, count, GetFlags() & O_NONBLOCK, offset, &bytesWritten, m_cred);
        if (bytesWritten > 0)
            FS::VFS_ClearSetID(m_vnode, m_cred);
        m_vnode->Unlock();
        if (setOffset)
            m_offset = offset + bytesWritten;
        *realCount = bytesWritten;
        break;
    }
    case FDType::Directory: {
        rc = -EBADF;
        break;
    }
    }

    m_mutex.Unlock();
    return rc;
}

int FileDescriptor::Seek(int64_t offset, FDOffsetStart whence, int64_t* realOffset) {
    if (realOffset == nullptr)
        return -EINVAL;

    if (m_type == FDType::Pipe || m_type == FDType::Socket)
        return -ESPIPE;

    m_mutex.Lock();

    if (!m_open) {
        m_mutex.Unlock();
        return -EBADF;
    }

    int rc = -ENOSYS;

    size_t endOffset = 0;
    size_t currentOffset = 0;

    switch (m_type) {
    case FDType::File: {
        if (m_vnode == nullptr) {
            rc = -EBADF;
            break;
        }
        FS::VAttr attr;
        m_vnode->Lock();
        rc = m_vnode->GetAttr(&attr);
        m_vnode->Unlock();
        if (rc < 0)
            break;
        endOffset = attr.size;
        currentOffset = m_offset;
        break;
    }
    case FDType::Directory: {
        rc = -EBADF;
        break;
    }
    }

    if (rc < 0) {
        m_mutex.Unlock();
        return rc;
    }

    uint64_t newOffset = 0;

    bool allowPastEnd = (m_type == FDType::File);
    uint64_t limit = allowPastEnd ? (uint64_t)INT64_MAX : endOffset;

    switch (whence) {
    case FDOffsetStart::START:
        if (offset < 0 || (uint64_t)offset > limit) {
            rc = -EINVAL;
            break;
        }
        newOffset = offset;
        break;
    case FDOffsetStart::END:
        if (endOffset == UINT64_MAX)
            break; // just ignore it
        if (offset < 0) {
            if ((uint64_t)(-offset) > endOffset) {
                rc = -EINVAL;
                break;
            }
        } else if (offset > 0 && (!allowPastEnd || (uint64_t)offset > limit - endOffset)) {
            rc = -EINVAL;
            break;
        }
        newOffset = endOffset + offset;
        break;
    case FDOffsetStart::CURRENT:
        if (currentOffset == UINT64_MAX)
            break; // ignore it
        if (offset < 0) {
            if ((uint64_t)(-offset) > currentOffset) {
                rc = -EINVAL;
                break;
            }
        } else if (offset > 0 && (currentOffset > limit || (uint64_t)offset > limit - currentOffset)) {
            rc = -EINVAL;
            break;
        }
        newOffset = currentOffset + offset;
        break;
    default:
        rc = -EINVAL;
        break;
    }

    if (rc < 0) {
        m_mutex.Unlock();
        return rc;
    }

    if (currentOffset != newOffset) {
        switch (m_type) {
        case FDType::File: {
            if (m_vnode == nullptr) {
                rc = -EBADF;
                break;
            }
            m_offset = newOffset;
            *realOffset = m_offset;
            rc = ESUCCESS;
            break;
        }
        case FDType::Directory: {
            rc = -EBADF;
            break;
        }
        }
    } else if (m_type == FDType::File)
        *realOffset = m_offset;

    m_mutex.Unlock();
    return rc;
}

int FileDescriptor::GetDents(FS::Dentry* buf, size_t count, size_t* realCount) {
    if (buf == nullptr || count == 0 || realCount == 0)
        return -EINVAL;

    m_mutex.Lock();

    if (!m_open) {
        m_mutex.Unlock();
        return -EBADF;
    }

    if (m_type != FDType::Directory) {
        m_mutex.Unlock();
        return -ENOTDIR;
    }

    size_t read = 0;
    m_vnode->Lock();
    int rc = m_vnode->GetDents(buf, count, m_offset, &read);
    m_vnode->Unlock();

    m_offset += read;
    m_mutex.Unlock();
    if (rc >= 0)
        *realCount = read;
    return rc;
}

int FileDescriptor::Ioctl(uint64_t op, void* arg, int* result, Process* currentProc) {
    if (op == FIONBIO) {
        int on;
        if (!UserRead(arg, &on, sizeof(on), currentProc))
            return EFAULT;
        int fl = GetFlags();
        SetFlags(on ? (fl | O_NONBLOCK) : (fl & ~O_NONBLOCK));
        *result = 0;
        return 0;
    }

    if (m_type == FDType::Socket) {
        if (!m_open || m_socket == nullptr)
            return EBADF;
        return m_socket->Ioctl(op, arg, result, currentProc);
    }

    if (IsDevice()) {
        if (!m_open)
            return EBADF;
        return m_vnode->IoctlDescription(m_devPriv, op, arg, result, currentProc, m_cred);
    }

    m_mutex.Lock();

    if (!m_open) {
        m_mutex.Unlock();
        return EBADF;
    }

    int rc;

    switch (m_type) {
    case FDType::File:
    case FDType::Directory:
        if (m_vnode == nullptr) {
            m_mutex.Unlock();
            return EBADF;
        }
        m_vnode->Lock();
        rc = m_vnode->Ioctl(op, arg, result, currentProc, m_cred);
        m_vnode->Unlock();
        break;
    default:
        rc = ENOTTY;
        break;
    }

    m_mutex.Unlock();
    return rc;
}

int FileDescriptor::MapFile(void* hint, size_t length, VMM::Protection prot, VMM::Protection maxProt, int mapFlags, bool user, uint64_t offset, void** addr, VMM::VMM* vmm) {
    if (!m_open || m_vnode == nullptr)
        return -EBADF;

    if (!IsDevice())
        return FS::VFS_MapFile(hint, length, prot, maxProt, mapFlags, user, m_vnode, offset, addr, vmm, m_cred);

    VMM::MemoryObject* obj = nullptr;
    int rc = m_vnode->MmapDescription(m_devPriv, offset, length, &obj, m_cred);
    if (rc < 0)
        return rc;

    rc = FS::VFS_MapObject(hint, length, prot, maxProt, mapFlags, user, obj, offset, addr, vmm);
    VMM::ReleaseMemoryObject(obj); // mapping holds its reference by now
    return rc;
}

EventWaitQueue* FileDescriptor::GetPollQueue(uint32_t events) {
    switch (m_type) {
    case FDType::File:
    case FDType::Directory:
        if (m_vnode == nullptr)
            return nullptr;
        return IsDevice() ? m_vnode->GetPollQueueDescription(m_devPriv, events) : m_vnode->GetPollQueue(events);
    case FDType::Pipe:
        return m_pipe != nullptr ? m_pipe->GetPollQueue() : nullptr;
    case FDType::Socket:
        return m_socket != nullptr ? m_socket->GetPollQueue(events) : nullptr;
    }
    return nullptr;
}

uint32_t FileDescriptor::PollReady(uint32_t events) {
    if (!m_open)
        return POLLNVAL;
    switch (m_type) {
    case FDType::File:
    case FDType::Directory:
        if (m_vnode == nullptr)
            return POLLNVAL;
        return IsDevice() ? m_vnode->PollReadyDescription(m_devPriv, events) : m_vnode->PollReady(events);
    case FDType::Pipe:
        return m_pipe != nullptr ? m_pipe->PollReady(m_pipeWriteEnd, events) : 0;
    case FDType::Socket:
        return m_socket != nullptr ? m_socket->PollReady(events) : 0;
    }
    return 0;
}

int FileDescriptor::GetFlags() {
    return __atomic_load_n(&m_flags, __ATOMIC_ACQUIRE);
}

int FileDescriptor::GetFlagsAndAccess() {
    int flags = GetFlags();
    if (m_canRead && m_canWrite)
        flags |= O_RDWR;
    else if (m_canWrite)
        flags |= O_WRONLY;
    else if (m_canRead)
        flags |= O_RDONLY;
    return flags;
}

int FileDescriptor::SetFlags(int flags) {
    int old = __atomic_load_n(&m_flags, __ATOMIC_RELAXED);
    int updated;
    do {
        updated = (old & ~O_SETFL_MASK) | (flags & (O_SETFL_MASK));
    } while (!__atomic_compare_exchange_n(&m_flags, &old, updated, false, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED));
    return ESUCCESS;
}

void* FileDescriptor::GetDevicePriv() const {
    return m_devOpened ? m_devPriv : nullptr;
}

FDType FileDescriptor::GetType() const {
    return m_type;
}

FS::VNode* FileDescriptor::GetVNode() {
    return m_vnode;
}

Net::Socket* FileDescriptor::GetSocket() {
    return m_socket;
}

void FileDescriptor::Ref() {
    __atomic_fetch_add(&m_refCount, 1, __ATOMIC_ACQ_REL);
}

void FileDescriptor::Unref() {
    if (__atomic_fetch_sub(&m_refCount, 1, __ATOMIC_ACQ_REL) == 1)
        delete this;
}

bool FileDescriptor::IsDevice() {
    return m_type == FDType::File && m_vnode != nullptr && m_vnode->GetType() == FS::VType::CHR;
}
