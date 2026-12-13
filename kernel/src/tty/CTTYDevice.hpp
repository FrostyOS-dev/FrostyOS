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

#ifndef _TTY_CTTY_DEVICE_HPP
#define _TTY_CTTY_DEVICE_HPP

#include <stddef.h>
#include <stdio.h>

#include <HAL/drivers/Device.hpp>

class TTY;

class CTTYDevice : public Device {
public:
    CTTYDevice() = default;
    ~CTTYDevice() = default;

    static CTTYDevice* Create();

    int Init(DeviceManager::DeviceInfo* info) override;

    int Open(int flags, const Credential& cred) override;
    int Close(int flags, const Credential& cred) override;
    int Read(void* out, size_t size, int flags, uint64_t offset, size_t* bytesRead, const Credential& cred) override;
    int Write(const void* in, size_t size, int flags, uint64_t offset, size_t* bytesWritten, const Credential& cred) override;
    int Mmap(uint64_t offset, size_t size, VMM::MemoryObject** obj, const Credential& cred) override;
    int Munmap() override;
    int Ioctl(size_t op, void* arg, int* result, Process* proc, const Credential& cred) override;
    int Isatty() override;

    virtual EventWaitQueue* GetPollQueue(uint32_t events) override;
    virtual uint32_t PollReady(uint32_t events) override;

private:
    static TTY* GetCTTY();

    DeviceManager::DeviceInfo* m_info;
};

#endif /* _TTY_CTTY_DEVICE_HPP */