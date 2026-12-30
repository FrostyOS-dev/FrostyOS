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

#ifndef _HAL_DEVICE_HPP
#define _HAL_DEVICE_HPP

#include <errno.h>
#include <stddef.h>
#include <stdint.h>

#include <Memory/VMM.hpp>

#include <Scheduling/Process.hpp>

#include "DeviceManager.hpp"

class Device {
public:
    Device() {}
    virtual ~Device() {}

    virtual int Init(DeviceManager::DeviceInfo* info) { return -ENOTSUP; }

    virtual int Open(int flags, const Credential& cred) { return -ENOTSUP; }
    virtual int Close(int flags, const Credential& cred) { return -ENOTSUP; }
    virtual int Read(void* out, size_t size, int flags, uint64_t offset, size_t* bytesRead, const Credential& cred) { return -ENOTSUP; }
    virtual int Write(const void* in, size_t size, int flags, uint64_t offset, size_t* bytesWritten, const Credential& cred) { return -ENOTSUP; }
    virtual int Mmap(uint64_t offset, size_t size, VMM::MemoryObject** obj, const Credential& cred) { return -ENOTSUP; }
    virtual int Munmap() { return -ENOTSUP; }
    virtual int Ioctl(size_t op, void* arg, int* result, Process* proc, const Credential& cred) { return -ENOTSUP; }
    virtual int Isatty() { return -ENOTTY; }

    // Per-open-file-description variants. priv is whatever OpenFile stored for this description, and is passed back to every other call on it.
    virtual int OpenFile(int flags, const Credential& cred, void** priv) {
        *priv = nullptr;
        return 0;
    }
    virtual int CloseFile(void* priv, int flags, const Credential& cred) { return 0; }
    virtual int ReadFile(void* priv, void* out, size_t size, int flags, uint64_t offset, size_t* bytesRead, const Credential& cred) { return Read(out, size, flags, offset, bytesRead, cred); }
    virtual int WriteFile(void* priv, const void* in, size_t size, int flags, uint64_t offset, size_t* bytesWritten, const Credential& cred) { return Write(in, size, flags, offset, bytesWritten, cred); }
    virtual int IoctlFile(void* priv, size_t op, void* arg, int* result, Process* proc, const Credential& cred) { return Ioctl(op, arg, result, proc, cred); }
    virtual EventWaitQueue* GetPollQueueFile(void* priv, uint32_t events) { return GetPollQueue(events); }
    virtual uint32_t PollReadyFile(void* priv, uint32_t events) { return PollReady(events); }

    virtual int MmapFile(void* priv, uint64_t offset, size_t size, VMM::MemoryObject** obj, const Credential& cred) {
        int rc = Mmap(offset, size, obj, cred);
        if (rc >= 0)
            VMM::RefMemObj(*obj);
        return rc;
    }

    virtual EventWaitQueue* GetPollQueue(uint32_t events) { return nullptr; }
    virtual uint32_t PollReady(uint32_t events) { return events & (POLLIN | POLLRDNORM | POLLOUT | POLLWRNORM); }

    virtual void Retain() {}
    virtual void Release() {}
};

#endif /* _HAL_DEVICE_HPP */
