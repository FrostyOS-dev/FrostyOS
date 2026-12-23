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

#include "FBDisplay.hpp"
#include "FBVideoDevice.hpp"

#include "../Display.hpp"
#include "../VideoFS.hpp"

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <util.h>

#include <frostyos/asm/video.h>

#include <Graphics/Framebuffer.hpp>

#include <Memory/PagingUtil.hpp>
#include <Memory/VMM.hpp>

#include <SystemCalls/SystemCall.hpp>

namespace Video {
    FBDisplay::FBDisplay(uint64_t id) : Display(id), m_view(), m_configured(false), m_bootGeometry(), m_bootOffset(0), m_kernelMapping(nullptr), m_device(nullptr), m_memObj(nullptr), m_listeners(), m_listenerCount(0), m_userClaims(0) {

    }

    FBDisplay::~FBDisplay() {
        UnmapAperature();
    }

    int FBDisplay::Init() {
        m_info.cap = FOSV_DCAP_LINEAR_FB;
        m_info.modeCount = 1;
        if (m_configured) {
            UpdateModeInfo();
            memcpy(&m_info.nativeMode, &m_info.currentMode, sizeof(FOSV_VideoMode));
            m_modes = &m_info.currentMode;
        }
        return ESUCCESS;
    }

    int FBDisplay::Open(int flags) {
        return ESUCCESS;
    }

    int FBDisplay::Close(int flags) {
        return ESUCCESS;
    }

    int FBDisplay::Read(void* out, size_t size, int flags, uint64_t offset, size_t* bytesRead) {
        return -EINVAL;
    }

    int FBDisplay::Write(const void* in, size_t size, int flags, uint64_t offset, size_t* bytesWritten) {
        return -EINVAL;
    }

    int FBDisplay::Mmap(uint64_t offset, size_t size, VMM::MemoryObject** obj) {
        if (obj == nullptr || size == 0 || (offset & (PAGE_SIZE - 1)) > 0 || (size & (PAGE_SIZE - 1)) > 0)
            return -EINVAL;

        if (m_memObj == nullptr)
            return -ENODEV;

        const uint64_t first = offset >> PAGE_SIZE_SHIFT;
        const uint64_t count = size >> PAGE_SIZE_SHIFT;
        if (first + count < first || first + count > m_memObj->size)
            return -EINVAL;

        *obj = m_memObj;
        return ESUCCESS;
    }

    int FBDisplay::Munmap() {
        return -ENOSYS;
    }

    int FBDisplay::Ioctl(size_t op, void* arg, int* result, Process* proc) {
        switch (op) {
        case FOSV_GET_DISPLAY_INFO: {
            FOSV_DisplayInfo info;
            m_lock.Lock();
            info = m_info;
            m_lock.Unlock();
            if (!UserWrite(arg, &info, sizeof(FOSV_DisplayInfo), proc))
                return EFAULT;
            return ESUCCESS;
        }
        case FOSV_GET_DISPLAY_MODE: {
            FOSV_GetDisplayModeArg kArg;
            if (!UserRead(arg, &kArg, sizeof(FOSV_GetDisplayModeArg), proc))
                return EFAULT;

            m_lock.Lock();
            if (kArg.mode >= m_info.modeCount) {
                m_lock.Unlock();
                return EINVAL;
            }
            memcpy(&kArg.info, &m_modes[kArg.mode], sizeof(FOSV_VideoMode));
            m_lock.Unlock();

            if (!UserWrite(arg, &kArg, sizeof(FOSV_GetDisplayModeArg), proc))
                return EFAULT;
            return ESUCCESS;
        }
        case FOSV_SET_DISPLAY_MODE:
            return ENOTSUP;
        default:
            return EINVAL;
        }
    }

    int FBDisplay::Configure(const FrameBuffer& geometry, uint64_t physBase, uint64_t aperatureSize, uint64_t offset) {
        if (m_memObj != nullptr)
            return -EBUSY;

        if (physBase == 0 || aperatureSize == 0)
            return -EINVAL;

        uint64_t misalign = physBase & (PAGE_SIZE - 1);
        physBase -= misalign;
        offset += misalign;
        aperatureSize += misalign;

        uint64_t visible = geometry.pitch * geometry.height;
        if (offset > aperatureSize || visible > aperatureSize - offset)
            return -EINVAL;

        m_view.fb = geometry;
        m_view.physBase = physBase;
        m_view.aperatureSize = ALIGN_UP(aperatureSize, PAGE_SIZE);
        m_view.offset = offset;
        m_bootGeometry = geometry;
        m_bootOffset = offset;
        m_configured = true;
        return ESUCCESS;
    }

    int FBDisplay::SetFrameBuffer(const FrameBuffer* framebuffer) {
        if (framebuffer == nullptr || framebuffer->baseAddr == nullptr)
            return -EINVAL;
        uint64_t phys = from_HHDM((uint64_t)framebuffer->baseAddr);
        return Configure(*framebuffer, phys, framebuffer->pitch * framebuffer->height, 0);
    }

    int FBDisplay::MapAperature() {
        if (!m_configured || m_device == nullptr)
            return -ENODEV;
        if (m_memObj != nullptr)
            return ESUCCESS;
        if (VMM::g_KVMM == nullptr)
            return -EAGAIN;

        const uint64_t pages = m_view.aperatureSize >> PAGE_SIZE_SHIFT;

        VMM::MemoryObject* obj = VMM::CreateMemObj();
        if (obj == nullptr)
            return -ENOMEM;

        obj->pager = m_device->GetPager();
        obj->pagerData = this;
        obj->size = pages;
        obj->refCount = 1; // display's own reference
        obj->kind = VMM::ObjectKind::Backed;
        obj->defaultCache = VMM::CacheType::WRITE_COMBINING;

        VMM::AllocFlags flags = {
            .protection = VMM::Protection::READ_WRITE,
            .cacheType = VMM::CacheType::WRITE_COMBINING,
            .user = false,
            .isPrivate = false,
            .zero = false,
            .allocPhys = true,
            .addrIsHint = false,
            .replace = false,
            .maxProtection = VMM::Protection::READ_WRITE,
        };

        void* virt = VMM::g_KVMM->AllocateBackedPages(pages, obj, 0, nullptr, flags);
        if (virt == nullptr) {
            VMM::ReleaseMemoryObject(obj);
            return -ENOMEM;
        }

        // AllocateBackedPAges maps backed pages read-only, upgrade whole kernel mapping to writeable now.
        if (!VMM::g_KVMM->RemapPages(virt, 0, VMM::Protection::READ_WRITE, false, VMM::CacheType::WRITE_COMBINING)) {
            VMM::g_KVMM->FreePages(virt);
            VMM::ReleaseMemoryObject(obj);
            return -ENOMEM;
        }

        m_memObj = obj;
        m_kernelMapping = virt;
        m_view.fb.baseAddr = static_cast<uint8_t*>(virt) + m_view.offset;
        return ESUCCESS;
    }

    void FBDisplay::UnmapAperature() { // only safe before the display is published
        if (m_kernelMapping != nullptr) {
            VMM::g_KVMM->FreePages(m_kernelMapping);
            m_kernelMapping = nullptr;
        }
        if (m_memObj != nullptr) {
            VMM::ReleaseMemoryObject(m_memObj);
            m_memObj = nullptr;
        }
    }

    void FBDisplay::GetScanoutView(ScanoutView* out) const {
        m_lock.Lock();
        *out = m_view;
        m_lock.Unlock();
    }

    uint64_t FBDisplay::GetAperaturePhys() const {
        return m_configured ? m_view.physBase : 0;
    }

    uint64_t FBDisplay::GetAperatureSize() const {
        return m_configured ? m_view.aperatureSize : 0;
    }

    FrameBuffer* FBDisplay::GetFrameBuffer() {
        return m_configured ? &m_view.fb : nullptr;
    }

    int FBDisplay::AddScanoutListener(ScanoutListener* listener) {
        if (listener == nullptr)
            return -EINVAL;

        m_lock.Lock();
        for (size_t i = 0; i < m_listenerCount; i++) {
            if (m_listeners[i] == listener) {
                m_lock.Unlock();
                return -EEXIST;
            }
        }
        if (m_listenerCount >= MaxScanoutListeners) {
            m_lock.Unlock();
            return -ENOSPC;
        }
        m_listeners[m_listenerCount++] = listener;

        if (m_configured) {
            if (m_userClaims > 0)
                listener->ScanoutSuspend(this);
            listener->ScanoutResume(this, m_view);
        }

        m_lock.Unlock();
        return ESUCCESS;
    }

    int FBDisplay::RemoveScanoutListener(ScanoutListener* listener) {
        m_lock.Lock();
        for (size_t i = 0; i < m_listenerCount; i++) {
            if (m_listeners[i] == listener) {
                m_listeners[i] = m_listeners[--m_listenerCount];
                m_listeners[m_listenerCount] = nullptr;
                m_lock.Unlock();
                return ESUCCESS;
            }
        }
        m_lock.Unlock();
        return -ENOENT;
    }

    int FBDisplay::SetScanout(const FrameBuffer& geometry, uint64_t offset, bool testOnly, FrameBuffer* result) {
        if (geometry.width == 0 || geometry.height == 0)
            return -EINVAL;

        m_lock.Lock();
        if (!m_configured || m_view.fb.baseAddr == nullptr) {
            m_lock.Unlock();
            return -ENODEV;
        }

        FrameBuffer next = geometry;
        next.pitch = 0;
        int rc = ProgramScanout(next, offset, true);
        if (rc >= 0 && !FitsAperature(next, offset))
            rc = -EINVAL;
        if (rc < 0 || testOnly) {
            m_lock.Unlock();
            if (rc >= 0 && result != nullptr)
                *result = next;
            return rc;
        }

        uint8_t* aperatureVirt = static_cast<uint8_t*>(m_view.fb.baseAddr) - m_view.offset;

        for (size_t i = 0; i < m_listenerCount; i++)
            m_listeners[i]->ScanoutSuspend(this);

        next = geometry;
        next.pitch = 0;
        rc = ProgramScanout(next, offset, false);
        if (rc >= 0 && !FitsAperature(next, offset))
            rc = -EIO;

        if (rc >= 0) {
            next.baseAddr = aperatureVirt + offset;
            m_view.fb = next;
            m_view.offset = offset;
            UpdateModeInfo();
        }

        for (size_t i = 0; i < m_listenerCount; i++)
            m_listeners[i]->ScanoutResume(this, m_view);

        if (rc >= 0 && result != nullptr)
            *result = m_view.fb;
        m_lock.Unlock();
        return rc;
    }

    int FBDisplay::ClaimScanout() {
        m_lock.Lock();
        if (m_userClaims++ == 0) {
            for (size_t i = 0; i < m_listenerCount; i++)
                m_listeners[i]->ScanoutSuspend(this);
        }
        m_lock.Unlock();
        return ESUCCESS;
    }

    void FBDisplay::ReleaseScanout() {
        m_lock.Lock();
        if (m_userClaims > 0 && --m_userClaims == 0) {
            for (size_t i = 0; i < m_listenerCount; i++)
                m_listeners[i]->ScanoutResume(this, m_view);
        }
        m_lock.Unlock();
    }

    void FBDisplay::GetModeSnapshot(FOSV_VideoMode* mode, ScanoutView* view) const {
        m_lock.Lock();
        if (mode != nullptr)
            *mode = m_info.currentMode;
        if (view != nullptr)
            *view = m_view;
        m_lock.Unlock();
    }

    void FBDisplay::SetDevice(FBVideoDevice* device) {
        m_device = device;
    }

    FBVideoDevice* FBDisplay::GetDevice() {
        return m_device;
    }

    VMM::Protection FBDisplay::GetDefaultProt() {
        return VMM::Protection::READ_WRITE;
    }

    int FBDisplay::ProgramScanout(FrameBuffer& geometry, uint64_t offset, bool testOnly) {
        (void)testOnly;
        if (geometry.pixform != m_bootGeometry.pixform || offset != m_bootOffset || geometry.width > m_bootGeometry.width || geometry.height > m_bootGeometry.height)
            return -ENOTSUP;
        geometry.pitch = m_bootGeometry.pitch;
        return ESUCCESS;
    }

    void FBDisplay::UpdateModeInfo() {
        const FrameBuffer& fb = m_view.fb;
        m_info.currentMode.width = fb.width;
        m_info.currentMode.height = fb.height;
        m_info.currentMode.pitch = fb.pitch;
        m_info.currentMode.refreshRate = VIDEO_DEFAULT_REFRESH_RATE;
        m_info.currentMode.pixelClock = VIDEO_DEFAULT_REFRESH_RATE * fb.width * fb.height;
        m_info.currentMode.pixelFormat = PixelFormatFromFB(&m_view.fb);
    }

    bool FBDisplay::FitsAperature(const FrameBuffer& geometry, uint64_t offset) const {
        if (geometry.width == 0 || geometry.height == 0 || geometry.pitch == 0)
            return false;
        if (offset > m_view.aperatureSize)
            return false;
        return geometry.pitch <= (m_view.aperatureSize - offset) / geometry.height; // pitch * height <= aperatureSize - offset
    }
}