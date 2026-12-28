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

#include "Display.hpp"
#include "EDID.hpp"
#include "ModeList.hpp"
#include "VideoDevice.hpp"
#include "VideoFS.hpp"

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <util.h>

#include <frostyos/video.h>

#include <Memory/VMM.hpp>

#include <SystemCalls/File.hpp>

namespace Video {

    namespace {
        int CheckMapRange(uint64_t offset, size_t size, uint64_t total) {
            if (size == 0 || (offset & (PAGE_SIZE - 1)) != 0 || (size & (PAGE_SIZE - 1)) != 0)
                return -EINVAL;
            if (offset > total || size > total - offset)
                return -EINVAL;
            return ESUCCESS;
        }
    }

    Display::Display(uint64_t id) : m_modes(), m_timing(), m_layout(), m_owner(DisplayOwner::Console), m_id(id), m_vnode(nullptr), m_videoDevice(nullptr), m_generation(0), m_consoleMode(), m_fbdevMappings(0), m_masterObj(nullptr), m_fbdevObj(nullptr), m_edid(nullptr), m_edidSize(0), m_widthMM(0), m_heightMM(0) {

    }

    Display::~Display() {
        if (m_masterObj != nullptr)
            VMM::ReleaseMemoryObject(m_masterObj);
        if (m_fbdevObj != nullptr)
            VMM::ReleaseMemoryObject(m_fbdevObj);
        if (m_edid != nullptr)
            delete[] m_edid;
    }

    int Display::Init() {
        return 0;
    }

    uint64_t Display::GetID() const {
        return m_id;
    }

    void Display::SetID(uint64_t id) {
        m_id = id;
    }

    void Display::SetVideoDevice(VideoDevice* device) {
        m_videoDevice = device;
    }

    DisplayVNode* Display::CreateVNode(FS::VFS* vfs) {
        m_vnode = new DisplayVNode(vfs, this);
        return m_vnode;
    }

    DisplayVNode* Display::GetVNode() {
        return m_vnode;
    }

    FBDisplay* Display::AsFBDisplay() {
        return nullptr;
    }

    uint32_t Display::GetCaps() const {
        return 0;
    }

    uint64_t Display::GetFramebufferSize() const {
        return 0;
    }

    int Display::OpenFile(int flags, DisplayFile** out) {
        DisplayFile* file = new DisplayFile{flags, 0};
        if (file == nullptr)
            return -ENOMEM;
        *out = file;
        return ESUCCESS;
    }

    void Display::CloseFile(DisplayFile* file) {
        delete file;
    }

    int Display::MmapFile(const DisplayFile* file, uint64_t offset, size_t size, VMM::MemoryObject** obj) {
        int rc = CheckMapRange(offset, size, GetFramebufferSize());
        if (rc < 0)
            return rc;

        Lock();
        if (!m_videoDevice->HasGrant(file))
            rc = -EACCES;
        else {
            if (m_masterObj == nullptr)
                m_masterObj = CreateFramebufferObject(false);
            if (m_masterObj == nullptr)
                rc = -ENOMEM;
            else {
                VMM::RefMemObj(m_masterObj);
                *obj = m_masterObj;
            }
        }
        Unlock();
        return rc;
    }

    void Display::GetInfo(FOSV_DisplayInfo* out) {
        FOSV_FormatEntry formats[MaxFormats];
        memset(out, 0, sizeof(FOSV_DisplayInfo));

        Lock();
        const SizeLimits limits = GetSizeLimits();
        out->caps = GetCaps() | (m_edid != nullptr ? FOSV_DCAP_EDID : 0u);
        out->edidSize = m_edidSize;
        out->widthMM = m_widthMM;
        out->heightMM = m_heightMM;
        out->state = FOSV_DSTATE_CONNECTED;
        out->generation = m_generation;
        out->modeCount = m_modes.Count();
        out->formatCount = GetFormats(formats);
        out->currentModeIndex = m_modes.Find(m_timing);
        out->minWidth = limits.minWidth;
        out->minHeight = limits.minHeight;
        out->maxWidth = limits.maxWidth;
        out->maxHeight = limits.maxHeight;
        out->apertureSize = GetFramebufferSize();
        out->currentMode = m_timing;
        out->currentLayout = m_layout;
        Unlock();
    }

    void Display::GetMode(ModeRequest* out) {
        Lock();
        FillCurrentMode(out);
        Unlock();
    }

    void Display::CopyModes(ModeList* out, uint32_t* generation) {
        Lock();
        *out = m_modes;
        *generation = m_generation;
        Unlock();
    }

    uint32_t Display::CopyFormats(FOSV_FormatEntry (&out)[MaxFormats], uint32_t* generation) {
        Lock();
        const uint32_t count = GetFormats(out);
        *generation = m_generation;
        Unlock();
        return count;
    }

    int Display::SetModeFromFile(const DisplayFile* file, FOSV_SetModeArg* arg) {
        const bool testOnly = (arg->flags & FOSV_SET_TEST_ONLY) != 0;
        const bool custom = (arg->flags & FOSV_SET_CUSTOM_TIMING) != 0;

        if ((arg->flags & ~(FOSV_SET_TEST_ONLY | FOSV_SET_CUSTOM_TIMING)) != 0 || arg->modifier != FOSV_MOD_LINEAR)
            return -EINVAL;
        if (custom) {
            if (arg->timing._pad0 != 0 || (arg->timing.flags & ~ModeTimingFlags) != 0)
                return -EINVAL;
            int rc = CheckTimingShape(arg->timing);
            if (rc < 0)
                return rc;
        }

        ModeRequest request = {};
        request.display = this;
        request.format = arg->format;
        request.modifier = arg->modifier;
        request.offset = arg->offset;

        Lock();
        int rc = ESUCCESS;
        if (!testOnly && ((file->openFlags & O_ACCMODE) == O_RDONLY || !m_videoDevice->HasGrant(file)))
            rc = -EPERM;
        else if (arg->generation != m_generation)
            rc = -ESTALE;
        else if (custom) {
            rc = CheckCustomSize(arg->timing.hdisplay, arg->timing.vdisplay);
            request.timing = arg->timing;
            request.timing.flags |= FOSV_MODE_CUSTOM;
            request.timing.refreshMilliHz = ComputeRefreshMilliHz(arg->timing);
        } else {
            const FOSV_ModeTiming* mode = m_modes.Get(arg->modeIndex);
            if (mode == nullptr)
                rc = -EINVAL;
            else
                request.timing = *mode;
        }
        if (rc >= 0)
            rc = SetModeLocked(request, testOnly);
        Unlock();

        if (rc < 0)
            return rc;
        arg->timing = request.timing;
        arg->layout = request.layout;
        return ESUCCESS;
    }

    int Display::SetModeFromKernel(uint32_t width, uint32_t height, uint32_t format, uint64_t offset, bool testOnly, ModeRequest* result) {
        ModeRequest request = {};
        request.display = this;
        request.format = format;
        request.modifier = FOSV_MOD_LINEAR;
        request.offset = offset;

        Lock();
        int rc = ESUCCESS;
        if (!testOnly && m_videoDevice->HasMaster())
            rc = -EBUSY;
        else if (m_timing.hdisplay == width && m_timing.vdisplay == height)
            request.timing = m_timing;
        else {
            const FOSV_ModeTiming* mode = m_modes.Get(m_modes.FindBySize(width, height));
            if (mode != nullptr)
                request.timing = *mode;
            else {
                rc = CheckCustomSize(width, height);
                if (rc >= 0) {
                    request.timing = MakeNominalTiming(width, height, VIDEO_DEFAULT_REFRESH_RATE);
                    request.timing.flags |= FOSV_MODE_CUSTOM;
                }
            }
        }
        if (rc >= 0)
            rc = SetModeLocked(request, testOnly);
        Unlock();

        if (rc >= 0 && result != nullptr)
            *result = request;
        return rc;
    }

    int Display::MmapFBDev(uint64_t offset, size_t size, VMM::MemoryObject** obj) {
        int rc = CheckMapRange(offset, size, GetFramebufferSize());
        if (rc < 0)
            return rc;

        Lock();
        if (m_videoDevice->HasMaster())
            rc = -EBUSY;
        else {
            if (m_fbdevObj == nullptr)
                m_fbdevObj = CreateFramebufferObject(true);
            if (m_fbdevObj == nullptr)
                rc = -ENOMEM;
            else
                *obj = m_fbdevObj;
        }
        Unlock();
        return rc;
    }

    void Display::FBDevAttach() {
        Lock();
        m_fbdevMappings++;
        UpdateOwner();
        Unlock();
    }

    void Display::FBDevDetach() {
        Lock();
        m_fbdevMappings--;
        UpdateOwner();
        Unlock();
    }

    void Display::LoadEDID() {
        uint8_t start[2 * EDIDBlockSize];
        if (!ReadEDIDBlock(0, start) || !EDID_IsBaseBlockValid(start))
            return;

        size_t blocks = 1;
        size_t count = EDID_BlockCount(start, EDIDBlockSize);
        if (count > 1 && ReadEDIDBlock(1, start + EDIDBlockSize) && EDID_IsBlockValid(start + EDIDBlockSize)) {
            blocks = 2;
            count = EDID_BlockCount(start, sizeof(start));
        }

        uint8_t* edid = new uint8_t[count * EDIDBlockSize];
        if (edid == nullptr)
            return;
        memcpy(edid, start, blocks * EDIDBlockSize);
        for (; blocks < count; blocks++) {
            uint8_t* next = edid + blocks * EDIDBlockSize;
            if (!ReadEDIDBlock(blocks, next) || !EDID_IsBlockValid(next))
                break;
        }

        m_edid = edid;
        m_edidSize = static_cast<uint32_t>(blocks * EDIDBlockSize);
    }

    int Display::CopyEDID(uint8_t** out, uint32_t* size, uint32_t* generation) {
        *out = nullptr;
        int rc = ESUCCESS;

        Lock();
        *size = m_edidSize;
        *generation = m_generation;
        if (m_edid != nullptr) {
            *out = new uint8_t[m_edidSize];
            if (*out != nullptr)
                memcpy(*out, m_edid, m_edidSize);
            else
                rc = -ENOMEM;
        }
        Unlock();
        return rc;
    }

    int Display::SetPreferredMode() {
        Lock();
        int rc = -ENOENT;
        const FOSV_ModeTiming* mode = m_modes.Get(0);
        if (m_owner != DisplayOwner::Console)
            rc = -EBUSY;
        else if (mode != nullptr && SameTiming(*mode, m_timing))
            rc = ESUCCESS;
        else if (mode != nullptr) {
            ModeRequest request;
            FillCurrentMode(&request);
            request.timing = *mode;
            request.offset = 0;
            rc = SetModeLocked(request, false);

            FOSV_FormatEntry formats[MaxFormats];
            const uint32_t count = GetFormats(formats);
            for (uint32_t i = 0; i < count && rc < 0; i++) {
                request.format = formats[i].format;
                request.modifier = formats[i].modifier;
                rc = SetModeLocked(request, false);
            }
        }
        Unlock();
        return rc;
    }

    void Display::Lock() const {
        m_videoDevice->GetLock().Lock();
    }

    void Display::Unlock() const {
        m_videoDevice->GetLock().Unlock();
    }

    VMM::MemoryObject* Display::CreateFramebufferObject(bool) {
        return nullptr;
    }

    void Display::HideConsole() {
    }

    void Display::ShowConsole() {
    }

    void Display::RebuildModes() {
        EDIDInfo* edid = nullptr;
        if (m_edid != nullptr) {
            edid = new EDIDInfo;
            if (edid != nullptr && EDID_Parse(m_edid, m_edidSize, edid) < 0) {
                delete edid;
                edid = nullptr;
            }
        }

        m_widthMM = edid != nullptr ? edid->widthMM : 0;
        m_heightMM = edid != nullptr ? edid->heightMM : 0;
        m_modes.Clear();
        BuildModes(m_modes, edid != nullptr ? &edid->modes : nullptr);
        m_modes.Sort();
        if (edid != nullptr)
            delete edid;

        if (++m_generation == 0)
            m_generation = 1;
    }

    bool Display::ReadEDIDBlock(size_t index, uint8_t* out) {
        return false;
    }

    void Display::FillCurrentMode(ModeRequest* out) {
        out->display = this;
        out->timing = m_timing;
        out->format = m_layout.format;
        out->modifier = m_layout.modifier;
        out->offset = m_layout.offset;
        out->layout = m_layout;
    }

    int Display::CheckCustomSize(uint32_t width, uint32_t height) const {
        if ((GetCaps() & FOSV_DCAP_CUSTOM_MODES) == 0)
            return -ENOTSUP;
        const SizeLimits limits = GetSizeLimits();
        if (width < limits.minWidth || width > limits.maxWidth || height < limits.minHeight || height > limits.maxHeight)
            return -ENOTSUP;
        return ESUCCESS;
    }

    bool Display::SupportsFormat(uint32_t format, uint64_t modifier) const {
        FOSV_FormatEntry formats[MaxFormats];
        const uint32_t count = GetFormats(formats);
        for (uint32_t i = 0; i < count; i++) {
            if (formats[i].format == format && formats[i].modifier == modifier)
                return true;
        }
        return false;
    }

    int Display::SetModeLocked(ModeRequest& request, bool testOnly) {
        if (!SupportsFormat(request.format, request.modifier))
            return -ENOTSUP;

        if (SameTiming(request.timing, m_timing) && request.format == m_layout.format && request.modifier == m_layout.modifier && request.offset == m_layout.offset) {
            request.layout = m_layout;
            return ESUCCESS;
        }

        uint32_t failed = 0;
        return m_videoDevice->ApplyCommit(&request, 1, testOnly, &failed);
    }

    void Display::UpdateOwner() {
        const DisplayOwner old = m_owner;
        const DisplayOwner next = m_videoDevice->HasMaster() ? DisplayOwner::Master
                                : m_fbdevMappings > 0        ? DisplayOwner::FBDev
                                                             : DisplayOwner::Console;
        
        if (next == old)
            return;

        if (old == DisplayOwner::Master && m_masterObj != nullptr) {
            VMM::TruncateMemoryObject(m_masterObj, 0);
            VMM::ReleaseMemoryObject(m_masterObj);
            m_masterObj = nullptr;
        }

        if (m_fbdevObj != nullptr)
            VMM::TruncateMemoryObject(m_fbdevObj, next == DisplayOwner::Master ? 0 : GetFramebufferSize() >> PAGE_SIZE_SHIFT);

        if (old == DisplayOwner::Console) {
            FillCurrentMode(&m_consoleMode);
            HideConsole();
        }

        m_owner = next;

        if (next == DisplayOwner::Console) {
            RestoreConsoleMode();
            ShowConsole();
        }
    }

    void Display::RestoreConsoleMode() {
        ModeRequest request = m_consoleMode;
        if (SetModeLocked(request, false) >= 0)
            return;

        const FOSV_ModeTiming* preferred = m_modes.Get(0); // old mode failed, attempt preferred mode
        if (preferred == nullptr)
            return;
        request.timing = *preferred;
        request.offset = 0;
        SetModeLocked(request, false); // if this also fails, the console just uses the active mode
    }
}
