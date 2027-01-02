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

#include "PTMXDevice.hpp"
#include "PTY.hpp"

#include <errno.h>
#include <Spinlock.hpp>
#include <string.h>
#include <util.h>

#include <FS/VFS.hpp>

#include <Drivers/DeviceManager.hpp>

#include <SystemCalls/File.hpp>

PTSDirDevice* g_PTSDir = nullptr;
PTMXDevice* g_PTMX = nullptr;

static void IndexName(uint32_t index, char* buf, size_t size) {
    snprintf(buf, size, "%u", index);
}

PTSDirDevice::PTSDirDevice() : m_info(nullptr), m_lock(SPINLOCK_DEFAULT_VALUE), m_bitmap() {
}

PTSDirDevice* PTSDirDevice::Create() {
    if (g_DeviceManager == nullptr)
        return nullptr;
    PTSDirDevice* dev = new PTSDirDevice;
    if (dev == nullptr || 0 > g_DeviceManager->AddDevice(dev)) {
        if (dev != nullptr)
            delete dev;
        return nullptr;
    }
    g_PTSDir = dev;
    return dev;
}

int PTSDirDevice::Init(DeviceManager::DeviceInfo* info) {
    m_info = info;

    DeviceManager::CreateParams params{};
    params.info = m_info;
    params.name = "pts";
    params.type = FS::VType::DIR;
    params.mode = 0755;
    return g_DeviceManager->CreateRootItem(params);
}

int PTSDirDevice::AllocIndex(uint32_t* out) {
    spinlock_acquire(&m_lock);
    for (uint32_t i = 0; i < PTY_MAX_COUNT; i++) {
        uint64_t bit = UINT64_C(1) << (i % 64);
        if ((m_bitmap[i / 64] & bit) == 0) {
            m_bitmap[i / 64] |= bit;
            spinlock_release(&m_lock);
            *out = i;
            return ESUCCESS;
        }
    }
    spinlock_release(&m_lock);
    return -ENOSPC;
}

void PTSDirDevice::FreeIndex(uint32_t index) {
    if (index >= PTY_MAX_COUNT)
        return;
    spinlock_acquire(&m_lock);
    m_bitmap[index / 64] &= ~(UINT64_C(1) << (index % 64));
    spinlock_release(&m_lock);
}

int PTSDirDevice::AddNode(uint32_t index, PTYSlave* slave, const Credential& owner) {
    if (m_info == nullptr)
        return -ENODEV;

    char name[12];
    IndexName(index, name, sizeof(name));

    DeviceManager::CreateParams params{};
    params.info = m_info;
    params.name = name;
    params.type = FS::VType::CHR;
    params.mode = PTY_SLAVE_MODE;
    params.uid = owner.euid;
    params.gid = PTY_SLAVE_GID;
    return g_DeviceManager->CreateSubItemWithDevice(".", slave, params);
}

int PTSDirDevice::RemoveNode(uint32_t index) {
    if (m_info == nullptr)
        return -ENODEV;

    char name[12];
    IndexName(index, name, sizeof(name));
    return g_DeviceManager->RemoveSubItem(name, m_info);
}

PTMXDevice* PTMXDevice::Create() {
    if (g_DeviceManager == nullptr)
        return nullptr;
    PTMXDevice* dev = new PTMXDevice;
    if (dev == nullptr || 0 > g_DeviceManager->AddDevice(dev)) {
        if (dev != nullptr)
            delete dev;
        return nullptr;
    }
    g_PTMX = dev;
    return dev;
}

int PTMXDevice::Init(DeviceManager::DeviceInfo* info) {
    m_info = info;

    DeviceManager::CreateParams params{};
    params.info = m_info;
    params.name = "ptmx";
    params.type = FS::VType::CHR;
    params.mode = 0666;
    return g_DeviceManager->CreateRootItem(params);
}

int PTMXDevice::Open(int, const Credential&) {
    return ESUCCESS;
}

int PTMXDevice::Close(int, const Credential&) {
    return ESUCCESS;
}

int PTMXDevice::Mmap(uint64_t, size_t, VMM::MemoryObject**, const Credential&) {
    return -ENODEV;
}

int PTMXDevice::Isatty() {
    return 0;
}

int PTMXDevice::OpenFile(int, const Credential& cred, void** priv) {
    *priv = nullptr;
    PTYPair* pair = nullptr;
    int rc = PTYPair::Create(cred, &pair);
    if (rc < 0)
        return rc;
    *priv = pair;
    return ESUCCESS;
}

int PTMXDevice::CloseFile(void* priv, int, const Credential&) {
    PTYPair* pair = static_cast<PTYPair*>(priv);
    if (pair != nullptr)
        pair->MasterClose();
    return ESUCCESS;
}

int PTMXDevice::ReadFile(void* priv, void* out, size_t size, int flags, uint64_t, size_t* bytesRead, const Credential&) {
    PTYPair* pair = static_cast<PTYPair*>(priv);
    if (pair == nullptr)
        return -EIO;
    return pair->MasterRead(out, size, flags, bytesRead);
}

int PTMXDevice::WriteFile(void* priv, const void* in, size_t size, int flags, uint64_t, size_t* bytesWritten, const Credential&) {
    PTYPair* pair = static_cast<PTYPair*>(priv);
    if (pair == nullptr)
        return -EIO;
    return pair->MasterWrite(in, size, flags, bytesWritten);
}

int PTMXDevice::IoctlFile(void* priv, size_t op, void* arg, int* result, Process* proc, const Credential&) {
    PTYPair* pair = static_cast<PTYPair*>(priv);
    if (pair == nullptr)
        return EIO;
    int rc = pair->MasterIoctl(op, arg, result, proc);
    return rc < 0 ? -rc : rc;
}

EventWaitQueue* PTMXDevice::GetPollQueueFile(void* priv, uint32_t) {
    PTYPair* pair = static_cast<PTYPair*>(priv);
    return pair != nullptr ? pair->MasterPollQueue() : nullptr;
}

uint32_t PTMXDevice::PollReadyFile(void* priv, uint32_t events) {
    PTYPair* pair = static_cast<PTYPair*>(priv);
    return pair != nullptr ? pair->MasterPollReady(events) : (POLLERR | POLLHUP);
}

int PTY_Init() {
    if (PTSDirDevice::Create() == nullptr)
        return -ENOMEM;
    if (PTMXDevice::Create() == nullptr)
        return -ENOMEM;
    return ESUCCESS;
}
