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

#include "DeviceManager.hpp"
#include "VMTestDevice.hpp"

#include <errno.h>
#include <stdint.h>
#include <string.h>
#include <util.h>

#include <fs/VFS.hpp>

#include <frostyos/asm/vmtest.h>

#include <Memory/FrameTable.hpp>
#include <Memory/PagingUtil.hpp>
#include <Memory/PMM.hpp>
#include <Memory/VMCounters.hpp>
#include <Memory/VMSelfTest.hpp>

#include <SystemCalls/SystemCall.hpp>

static_assert(FRAME_STATE_COUNT <= VMT_FS_COUNT);
static_assert(static_cast<int>(FrameState::Free) == VMT_FS_FREE);
static_assert(static_cast<int>(FrameState::Backed) == VMT_FS_BACKED);
static_assert(static_cast<int>(FrameState::Reserved) == VMT_FS_RESERVED);
static_assert(static_cast<int>(FrameState::AnonKernel) == VMT_FS_ANON_KERNEL);

void VMTestDevice::Create() {
    if (g_DeviceManager == nullptr)
        return;

    VMTestDevice* d = new VMTestDevice;
    if (d == nullptr)
        return;
    
    g_DeviceManager->AddDevice(d);
}

int VMTestDevice::Init(DeviceManager::DeviceInfo* info) {
    m_info = info;

    if (info->manager == nullptr)
        return -EINVAL;

    DeviceManager::CreateParams params{};
    params.info = info;
    params.name = "vmtest";
    params.type = FS::VType::CHR;
    return info->manager->CreateRootItem(params);
}

int VMTestDevice::OpenFile(int flags, const Credential& cred, void** priv) {
    *priv = nullptr;
    if (cred.euid != 0)
        return -EPERM;

    Balloon* b = new Balloon;
    if (b == nullptr)
        return -ENOMEM;
    b->head = 0;
    b->count = 0;
    *priv = b;
    return 0;
}

int VMTestDevice::CloseFile(void* priv, int flags, const Credential& cred) {
    Balloon* b = static_cast<Balloon*>(priv);
    if (b == nullptr)
        return 0;

    b->lock.Lock();
    Deflate(b, b->count);
    b->lock.Unlock();
    delete b;
    return 0;
}

int VMTestDevice::ReadFile(void* priv, void* out, size_t size, int flags, uint64_t offset, size_t* bytesRead, const Credential& cred) {
    *bytesRead = 0;
    return -EINVAL;
}

int VMTestDevice::WriteFile(void* priv, const void* in, size_t size, int flags, uint64_t offset, size_t* bytesWritten, const Credential& cred) {
    *bytesWritten = 0;
    return -EINVAL;
}

int VMTestDevice::IoctlFile(void* priv, size_t op, void* arg, int* result, Process* proc, const Credential& cred) {
    Balloon* b = static_cast<Balloon*>(priv);
    
    switch (op) {
    case VMT_GET_STATS:
        if (arg == nullptr)
            return EFAULT;
        VMTStats stats;
        FillStats(&stats);
        if (!UserWrite(arg, &stats, sizeof(stats), proc))
            return EFAULT;
        *result = 0;
        return 0;
    case VMT_RESET_COUNTERS:
        VMM::ResetCounters(g_PMM->GetFreePageCount());
        *result = 0;
        return 0;
    case VMT_BALLOON: {
        if (b == nullptr)
            return EBADF;
        int64_t delta = static_cast<int64_t>(reinterpret_cast<intptr_t>(arg));
        uint64_t moved;
        b->lock.Lock();
        if (delta > 0)
            moved = Inflate(b, static_cast<uint64_t>(delta));
        else if (delta < 0)
            moved = Deflate(b, delta == INT64_MIN ? UINT64_MAX : static_cast<uint64_t>(-delta));
        else
            moved = b->count;
        b->lock.Unlock();
        *result = moved > 0x7FFFFFFF ? 0x7FFFFFFF : static_cast<int>(moved);
        return 0;
    }
    case VMT_SELFTEST: {
        int rc = VMM::RunSelfTest(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(arg)));
        if (rc < 0)
            return EINVAL;
        *result = rc;
        return 0;
    }
    default:
        return ENOTTY;
    }
}

uint64_t VMTestDevice::Inflate(Balloon* b, uint64_t pages) {
    uint64_t taken = 0;
    while (taken < pages) {
        if (g_PMM->GetFreePageCount() <= BALLOON_FLOOR_PAGES)
            break;
        void* page = g_PMM->AllocatePage();
        if (page == nullptr)
            break;
        *static_cast<uint64_t*>(to_HHDM(page)) = b->head;
        b->head = reinterpret_cast<uint64_t>(page);
        b->count++;
        taken++;
    }
    __atomic_fetch_add(&VMM::g_balloonPages, taken, __ATOMIC_RELAXED);
    return taken;
}

uint64_t VMTestDevice::Deflate(Balloon* b, uint64_t pages) {
    uint64_t freed = 0;
    while (freed < pages && b->head != 0) {
        uint64_t page = b->head;
        b->head = *static_cast<uint64_t*>(to_HHDM(reinterpret_cast<void*>(page)));
        g_PMM->FreePage(reinterpret_cast<void*>(page));
        b->count--;
        freed++;
    }
    __atomic_fetch_sub(&VMM::g_balloonPages, freed, __ATOMIC_RELAXED);
    return freed;
}

void VMTestDevice::FillStats(VMTStats* out) {
    memset(out, 0, sizeof(*out));

    FrameStats fs;
    FrameTable::GetStats(&fs);
    for (uint32_t s = 0; s < FRAME_STATE_COUNT; s++)
        out->frameCounts[s] = fs.counts[s];
    out->managedFrames = fs.managed;
    out->mappedFrames = fs.mapped;
    out->orphanFrames = fs.orphans;
    out->dirtyFlagged = fs.dirty;

    out->pmmFreePages = g_PMM->GetFreePageCount();
    out->pmmTotalPages = g_PMM->GetTotalPageCount();
    out->balloonPages = __atomic_load_n(&VMM::g_balloonPages, __ATOMIC_RELAXED);
    out->balloonFloor = BALLOON_FLOOR_PAGES;
    out->wmMin = 0;
    out->wmLow = 0;
    out->wmHigh = 0;

    VMM::SnapshotCounters(&out->counters);
}
