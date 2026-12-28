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
#include "../EDID.hpp"
#include "../Formats.hpp"
#include "../ModeList.hpp"
#include "../StandardTimings.hpp"
#include "../VideoDevice.hpp"
#include "../VideoFS.hpp"

#include "../FBVideo/FBPager.hpp"

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <util.h>

#include <frostyos/video.h>

#include <Graphics/Framebuffer.hpp>

#include <Memory/PagingUtil.hpp>
#include <Memory/VMM.hpp>

#include <SystemCalls/SystemCall.hpp>

namespace Video {
    namespace {
        uint8_t g_bootEDID[EDIDBlockSize];
        bool g_haveBootEDID = false;

        FOSV_ScanoutLayout MakeLayout(const FrameBuffer& fb, uint64_t offset) {
            FOSV_ScanoutLayout layout = {};
            layout.width = static_cast<uint32_t>(fb.width);
            layout.height = static_cast<uint32_t>(fb.height);
            layout.pitch = static_cast<uint32_t>(fb.pitch);
            layout.format = PixelFormatToFormat(fb.pixform);
            layout.modifier = FOSV_MOD_LINEAR;
            layout.offset = offset;
            return layout;
        }
    }

    FBDisplay::FBDisplay(uint64_t id) : Display(id), m_view(), m_configured(false), m_bootGeometry(), m_bootOffset(0), m_kernelMapping(nullptr), m_device(nullptr), m_memObj(nullptr), m_listeners(), m_listenerCount(0) {

    }

    FBDisplay::~FBDisplay() {
        UnmapAperture();
    }

    int FBDisplay::Init() {
        if (!m_configured)
            return ESUCCESS;

        RebuildModes();
        const FOSV_ModeTiming* mode = m_modes.Get(m_modes.FindBySize(m_view.fb.width, m_view.fb.height));
        if (mode == nullptr)
            return -EINVAL;
        m_timing = *mode;
        m_layout = MakeLayout(m_view.fb, m_view.offset);
        return ESUCCESS;
    }

    FBDisplay* FBDisplay::AsFBDisplay() {
        return this;
    }

    uint32_t FBDisplay::GetCaps() const {
        return FOSV_DCAP_LINEAR_FB;
    }

    uint64_t FBDisplay::GetFramebufferSize() const {
        return GetApertureSize();
    }

    int FBDisplay::Configure(const FrameBuffer& geometry, uint64_t physBase, uint64_t apertureSize, uint64_t offset) {
        if (m_memObj != nullptr)
            return -EBUSY;

        if (physBase == 0 || apertureSize == 0)
            return -EINVAL;

        uint64_t misalign = physBase & (PAGE_SIZE - 1);
        physBase -= misalign;
        offset += misalign;
        apertureSize += misalign;

        uint64_t visible = geometry.pitch * geometry.height;
        if (offset > apertureSize || visible > apertureSize - offset)
            return -EINVAL;

        m_view.fb = geometry;
        m_view.physBase = physBase;
        m_view.apertureSize = ALIGN_UP(apertureSize, PAGE_SIZE);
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

    int FBDisplay::MapAperture() {
        if (!m_configured || m_device == nullptr)
            return -ENODEV;
        if (m_memObj != nullptr)
            return ESUCCESS;
        if (VMM::g_KVMM == nullptr)
            return -EAGAIN;

        const uint64_t pages = m_view.apertureSize >> PAGE_SIZE_SHIFT;

        VMM::MemoryObject* obj = CreateApertureObject(m_device->GetPager());
        if (obj == nullptr)
            return -ENOMEM;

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

    void FBDisplay::UnmapAperture() { // only safe before the display is published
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
        Lock();
        *out = m_view;
        Unlock();
    }

    uint64_t FBDisplay::GetAperturePhys() const {
        return m_configured ? m_view.physBase : 0;
    }

    uint64_t FBDisplay::GetApertureSize() const {
        return m_configured ? m_view.apertureSize : 0;
    }

    FrameBuffer* FBDisplay::GetFrameBuffer() {
        return m_configured ? &m_view.fb : nullptr;
    }

    int FBDisplay::AddScanoutListener(ScanoutListener* listener) {
        if (listener == nullptr)
            return -EINVAL;

        Lock();
        int rc = ESUCCESS;
        for (size_t i = 0; i < m_listenerCount; i++) {
            if (m_listeners[i] == listener)
                rc = -EEXIST;
        }
        if (rc >= 0 && m_listenerCount >= MaxScanoutListeners)
            rc = -ENOSPC;
        if (rc >= 0) {
            m_listeners[m_listenerCount++] = listener;

            if (m_configured && m_owner == DisplayOwner::Console)
                listener->ScanoutResume(this, m_view);
        }
        Unlock();
        return rc;
    }

    int FBDisplay::RemoveScanoutListener(ScanoutListener* listener) {
        Lock();
        for (size_t i = 0; i < m_listenerCount; i++) {
            if (m_listeners[i] == listener) {
                m_listeners[i] = m_listeners[--m_listenerCount];
                m_listeners[m_listenerCount] = nullptr;
                Unlock();
                return ESUCCESS;
            }
        }
        Unlock();
        return -ENOENT;
    }

    void FBDisplay::SetDevice(FBVideoDevice* device) {
        m_device = device;
        SetVideoDevice(device);
    }

    FBVideoDevice* FBDisplay::GetDevice() const {
        return m_device;
    }

    void FBDisplay::SetBootEDID(const void* edid, size_t size) {
        if (edid == nullptr || size < EDIDBlockSize)
            return;
        memcpy(g_bootEDID, edid, EDIDBlockSize);
        g_haveBootEDID = true;
    }

    SizeLimits FBDisplay::GetSizeLimits() const {
        const uint16_t width = static_cast<uint16_t>(m_bootGeometry.width);
        const uint16_t height = static_cast<uint16_t>(m_bootGeometry.height);
        return {width, height, width, height};
    }

    uint32_t FBDisplay::GetFormats(FOSV_FormatEntry (&out)[MaxFormats]) const {
        const uint32_t format = PixelFormatToFormat(m_bootGeometry.pixform);
        if (format == FOSV_FORMAT_INVALID)
            return 0;
        out[0] = {format, 0, FOSV_MOD_LINEAR};
        return 1;
    }

    int FBDisplay::ApplyMode(ModeRequest& request, bool testOnly) {
        if (!m_configured || m_view.fb.baseAddr == nullptr)
            return -ENODEV;

        FrameBuffer next = {};
        next.width = request.timing.hdisplay;
        next.height = request.timing.vdisplay;
        next.pixform = FormatToPixelFormat(request.format);

        int rc = ProgramScanout(next, request.timing, request.offset, true);
        if (rc < 0)
            return rc;
        if (!FitsAperture(next, request.offset))
            return -ENOSPC;

        if (!testOnly) {
            uint8_t* aperture = static_cast<uint8_t*>(m_view.fb.baseAddr) - m_view.offset;

            for (size_t i = 0; i < m_listenerCount; i++)
                m_listeners[i]->ScanoutSuspend(this);

            rc = ProgramScanout(next, request.timing, request.offset, false);
            if (rc >= 0) {
                next.baseAddr = aperture + request.offset;
                m_view.fb = next;
                m_view.offset = request.offset;
            }

            for (size_t i = 0; i < m_listenerCount; i++)
                m_listeners[i]->ScanoutResume(this, m_view);

            if (rc < 0)
                return rc;
        }
        
        request.layout = MakeLayout(next, request.offset);
        return ESUCCESS;
    }

    VMM::MemoryObject* FBDisplay::CreateFramebufferObject(bool fbdev) {
        if (!m_configured || m_device == nullptr)
            return nullptr;
        return CreateApertureObject(fbdev ? &g_FBDevPager : m_device->GetPager());
    }

    void FBDisplay::HideConsole() {
        for (size_t i = 0; i < m_listenerCount; i++)
            m_listeners[i]->ScanoutSuspend(this);
    }

    void FBDisplay::ShowConsole() {
        for (size_t i = 0; i < m_listenerCount; i++)
            m_listeners[i]->ScanoutResume(this, m_view);
    }

    bool FBDisplay::ReadEDIDBlock(size_t index, uint8_t* out) {
        if (!g_haveBootEDID || index != 0)
            return false;
        memcpy(out, g_bootEDID, EDIDBlockSize);
        return true;
    }

    void FBDisplay::BuildModes(ModeList& list, const ModeList* monitor) {
        const uint32_t width = static_cast<uint32_t>(m_bootGeometry.width);
        const uint32_t height = static_cast<uint32_t>(m_bootGeometry.height);

        FOSV_ModeTiming boot;
        GetStandardTiming(width, height, VIDEO_DEFAULT_REFRESH_RATE, true, &boot);
        if (monitor != nullptr) {
            uint32_t index = monitor->FindSimilar(boot);
            if (index == FOSV_MODE_INDEX_NONE)
                index = monitor->FindBySize(width, height);
            if (index != FOSV_MODE_INDEX_NONE)
                boot = *monitor->Get(index);
        }
        list.Add(boot);

        if ((GetCaps() & FOSV_DCAP_MODESET) != 0) {
            if (monitor != nullptr)
                AddUsableModes(list, monitor->Data(), monitor->Count());
            uint32_t count = 0;
            const FOSV_ModeTiming* common = GetCommonModes(&count);
            AddUsableModes(list, common, count);
        }

        for (uint32_t i = 0; i < list.Count(); i++) {
            if ((list.Get(i)->flags & FOSV_MODE_PREFERRED) != 0)
                return;
        }
        list.MarkPreferred(0);
    }

    int FBDisplay::ProgramScanout(FrameBuffer& geometry, const FOSV_ModeTiming& timing, uint64_t offset, bool testOnly) {
        (void)testOnly;
        if (geometry.pixform != m_bootGeometry.pixform || offset != m_bootOffset || geometry.width > m_bootGeometry.width || geometry.height > m_bootGeometry.height)
            return -ENOTSUP;
        geometry.pitch = m_bootGeometry.pitch;
        return ESUCCESS;
    }

    bool FBDisplay::FitsAperture(const FrameBuffer& geometry, uint64_t offset) const {
        if (geometry.width == 0 || geometry.height == 0 || geometry.pitch == 0)
            return false;
        if (offset > m_view.apertureSize)
            return false;
        return geometry.pitch <= (m_view.apertureSize - offset) / geometry.height; // pitch * height <= apertureSize - offset
    }

    bool FBDisplay::IsModeUsable(const FOSV_ModeTiming& timing) {
        FOSV_FormatEntry formats[MaxFormats];
        const uint32_t count = GetFormats(formats);
        for (uint32_t i = 0; i < count; i++) {
            FrameBuffer geometry = {};
            geometry.width = timing.hdisplay;
            geometry.height = timing.vdisplay;
            geometry.pixform = FormatToPixelFormat(formats[i].format);
            if (ProgramScanout(geometry, timing, 0, true) >= 0 && FitsAperture(geometry, 0))
                return true;
        }
        return false;
    }

    VMM::MemoryObject* FBDisplay::CreateApertureObject(VMM::DefaultPager* pager) {
        VMM::MemoryObject* obj = VMM::CreateMemObj();
        if (obj == nullptr)
            return nullptr;
        obj->pager = pager;
        obj->pagerData = this;
        obj->size = m_view.apertureSize >> PAGE_SIZE_SHIFT;
        obj->refCount = 1;
        obj->kind = VMM::ObjectKind::Backed;
        obj->defaultCache = VMM::CacheType::WRITE_COMBINING;
        return obj;
    }

    void FBDisplay::AddUsableModes(ModeList& list, const FOSV_ModeTiming* modes, uint32_t count) {
        for (uint32_t i = 0; i < count; i++) {
            if (IsModeUsable(modes[i]))
                list.Add(modes[i]);
        }
    }
}