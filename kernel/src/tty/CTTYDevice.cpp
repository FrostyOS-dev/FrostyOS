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
#include "JobControl.hpp"
#include "TTY.hpp"

#include <errno.h>
#include <stddef.h>

#include <fs/VFS.hpp>

#include <HAL/drivers/DeviceManager.hpp>

#include <Scheduling/Thread.hpp>

namespace {
    struct CTTYFile {
        TTYRef tty;
        void* inner = nullptr;
    };
}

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

int CTTYDevice::Open(int flags, const Credential& cred) {
    return JobControl::GetCTTY(CurrentProcess()) ? ESUCCESS : -ENXIO;
}

int CTTYDevice::Close(int flags, const Credential& cred) {
    return ESUCCESS;
}

int CTTYDevice::Mmap(uint64_t offset, size_t size, VMM::MemoryObject** obj, const Credential& cred) {
    return -ENODEV;
}

int CTTYDevice::Isatty() {
    return 0;
}

int CTTYDevice::OpenFile(int flags, const Credential& cred, void** priv) {
    *priv = nullptr;

    TTYRef tty = JobControl::GetCTTY(CurrentProcess());
    if (!tty)
        return -ENXIO;

    CTTYFile* cf = new CTTYFile;
    if (cf == nullptr)
        return -ENOMEM;

    int rc = tty->OpenFile(flags | O_NOCTTY, cred, &cf->inner);
    if (rc < 0) {
        delete cf;
        return rc;
    }

    cf->tty = static_cast<TTYRef&&>(tty);
    *priv = cf;
    return ESUCCESS;
}

int CTTYDevice::CloseFile(void* priv, int flags, const Credential& cred) {
    CTTYFile* cf = static_cast<CTTYFile*>(priv);
    if (cf == nullptr)
        return ESUCCESS;
    int rc = cf->tty->CloseFile(cf->inner, flags, cred);
    delete cf;
    return rc;
}

int CTTYDevice::ReadFile(void* priv, void* out, size_t size, int flags, uint64_t offset, size_t* bytesRead, const Credential& cred) {
    CTTYFile* cf = static_cast<CTTYFile*>(priv);
    if (cf == nullptr)
        return -ENXIO;
    return cf->tty->ReadFile(cf->inner, out, size, flags, offset, bytesRead, cred);
}

int CTTYDevice::WriteFile(void* priv, const void* in, size_t size, int flags, uint64_t offset, size_t* bytesWritten, const Credential& cred) {
    CTTYFile* cf = static_cast<CTTYFile*>(priv);
    if (cf == nullptr)
        return -ENXIO;
    return cf->tty->WriteFile(cf->inner, in, size, flags, offset, bytesWritten, cred);
}

int CTTYDevice::IoctlFile(void* priv, size_t op, void* arg, int* result, Process* proc, const Credential& cred) {
    CTTYFile* cf = static_cast<CTTYFile*>(priv);
    if (cf == nullptr)
        return -ENXIO;
    return cf->tty->IoctlFile(cf->inner, op, arg, result, proc, cred);
}

EventWaitQueue* CTTYDevice::GetPollQueueFile(void* priv, uint32_t events) {
    CTTYFile* cf = static_cast<CTTYFile*>(priv);
    return cf != nullptr ? cf->tty->GetPollQueueFile(cf->inner, events) : nullptr;
}

uint32_t CTTYDevice::PollReadyFile(void* priv, uint32_t events) {
    CTTYFile* cf = static_cast<CTTYFile*>(priv);
    return cf != nullptr ? cf->tty->PollReadyFile(cf->inner, events) : (POLLERR | POLLHUP);
}

Process* CTTYDevice::CurrentProcess() {
    Thread* t = Thread::GetCurrentThread();
    return t != nullptr ? t->GetParent() : nullptr;
}
