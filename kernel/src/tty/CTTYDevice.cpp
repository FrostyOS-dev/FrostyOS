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

#include "CTTYDevice.hpp"
#include "TTY.hpp"

#include <errno.h>
#include <stddef.h>
#include <stdio.h>

#include <fs/VFS.hpp>

#include <HAL/drivers/DeviceManager.hpp>

CTTYDevice* CTTYDevice::Create() {
    if (g_DeviceManager == nullptr)
        return nullptr;
    CTTYDevice* dev = new CTTYDevice;
    if (dev == nullptr || 0 > g_DeviceManager->AddDevice(dev)) {
        if (dev != nullptr)
            delete dev;
        return nullptr;
    }
    return dev;
}

int CTTYDevice::Init(DeviceManager::DeviceInfo* info) {
    m_info = info;

    DeviceManager::CreateParams params{};
    params.info = m_info;
    params.name = "tty";
    params.type = FS::VType::CHR;
    return g_DeviceManager->CreateRootItem(params);
}

#define CTTY_CALL_WRAPPER(name, ...) { TTY* tty = GetCTTY(); if (tty == nullptr) return -ENXIO; return tty->name(__VA_ARGS__); }

int CTTYDevice::Open(int flags, const Credential& cred) {
    CTTY_CALL_WRAPPER(Open, flags, cred);
}

int CTTYDevice::Close(int flags, const Credential& cred) {
    return 0;
}

int CTTYDevice::Read(void* out, size_t size, int flags, uint64_t offset, size_t* bytesRead, const Credential& cred) {
    CTTY_CALL_WRAPPER(Read, out, size, flags, offset, bytesRead, cred);
}

int CTTYDevice::Write(const void* in, size_t size, int flags, uint64_t offset, size_t* bytesWritten, const Credential& cred) {
    CTTY_CALL_WRAPPER(Write, in, size, flags, offset, bytesWritten, cred);
}

int CTTYDevice::Mmap(uint64_t offset, size_t size, VMM::MemoryObject** obj, const Credential& cred) {
    return -ENODEV;
}

int CTTYDevice::Munmap() {
    return -ENOTSUP;
}

int CTTYDevice::Ioctl(size_t op, void* arg, int* result, Process* proc, const Credential& cred) {
    TTY* tty = GetCTTY();
    if (tty == nullptr)
        return ENXIO;
    return tty->Ioctl(op, arg, result, proc, cred);
}

int CTTYDevice::Isatty() {
    CTTY_CALL_WRAPPER(Isatty);
}

EventWaitQueue* CTTYDevice::GetPollQueue(uint32_t events) {
    TTY* tty = GetCTTY();
    if (tty == nullptr)
        return nullptr;
    return tty->GetPollQueue(events);
}

uint32_t CTTYDevice::PollReady(uint32_t events) {
    TTY* tty = GetCTTY();
    if (tty == nullptr)
        return POLLERR;
    return tty->PollReady(events);
}

TTY* CTTYDevice::GetCTTY() {
    Process* proc = Thread::GetCurrentThread()->GetParent();
    if (proc == nullptr)
        return nullptr;
    return proc->GetControllingTTY();
}
