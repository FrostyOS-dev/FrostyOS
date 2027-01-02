/*
Copyright (©) 2026-2027  Frosty515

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

#ifndef _TTY_PTMX_DEVICE_HPP
#define _TTY_PTMX_DEVICE_HPP

#include <Spinlock.hpp>
#include <stddef.h>
#include <stdint.h>

#include <Drivers/Device.hpp>

#include "PTY.hpp"

class PTSDirDevice : public Device {
public:
    PTSDirDevice();
    ~PTSDirDevice() = default;

    static PTSDirDevice* Create();

    int Init(DeviceManager::DeviceInfo* info) override;

    int AllocIndex(uint32_t* out);
    void FreeIndex(uint32_t index);

    int AddNode(uint32_t index, PTYSlave* slave, const Credential& owner);
    int RemoveNode(uint32_t index);

private:
    DeviceManager::DeviceInfo* m_info;
    spinlock_t m_lock;
    uint64_t m_bitmap[(PTY_MAX_COUNT + 63) / 64];
};

class PTMXDevice : public Device {
public:
    PTMXDevice() = default;
    ~PTMXDevice() = default;

    static PTMXDevice* Create();

    int Init(DeviceManager::DeviceInfo* info) override;

    int Open(int flags, const Credential& cred) override;
    int Close(int flags, const Credential& cred) override;
    int Mmap(uint64_t offset, size_t size, VMM::MemoryObject** obj, const Credential& cred) override;
    int Isatty() override;

    int OpenFile(int flags, const Credential& cred, void** priv) override;
    int CloseFile(void* priv, int flags, const Credential& cred) override;
    int ReadFile(void* priv, void* out, size_t size, int flags, uint64_t offset, size_t* bytesRead, const Credential& cred) override;
    int WriteFile(void* priv, const void* in, size_t size, int flags, uint64_t offset, size_t* bytesWritten, const Credential& cred) override;
    int IoctlFile(void* priv, size_t op, void* arg, int* result, Process* proc, const Credential& cred) override;
    EventWaitQueue* GetPollQueueFile(void* priv, uint32_t events) override;
    uint32_t PollReadyFile(void* priv, uint32_t events) override;

private:
    DeviceManager::DeviceInfo* m_info = nullptr;
};

extern PTSDirDevice* g_PTSDir;
extern PTMXDevice* g_PTMX;

int PTY_Init();

#endif /* _TTY_PTMX_DEVICE_HPP */