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
#include "VideoDevice.hpp"
#include "VideoFS.hpp"

#include "../DeviceManager.hpp"

#include "FBDev/FBDevice.hpp"

#include "FBVideo/FBDisplay.hpp"
#include "FBVideo/FBVideoDevice.hpp"

#include <atomic>
#include <errno.h>
#include <string.h>

#include <DataStructures/AVLTree.hpp>

#include <frostyos/video.h>

#include <fs/DevTempFS/DevTempFS.hpp>

#include <fs/FileDescriptor.hpp>
#include <fs/VFS.hpp>

#include <Graphics/Framebuffer.hpp>

#include <Scheduling/Mutex.hpp>

#include <SystemCalls/File.hpp>

#include <tty/FBConsole.hpp>

namespace Video {

    std::atomic<uint64_t> g_lastVideoDeviceID;
    AVLTree::wAVLTree<uint64_t, VideoDevice*> g_videoDevices;

    VideoDevice::VideoDevice() : m_info(nullptr), m_nextDisplayID(0) {

    }

    VideoDevice::~VideoDevice() {

    }

    FBDisplay* VideoDevice::GetFBDisplay() {
        return nullptr;
    }

    void VideoDevice::SetInfo(DeviceManager::DeviceInfo* info) {
        m_info = info;
    }

    DeviceManager::DeviceInfo* VideoDevice::GetInfo() {
        return m_info;
    }

    // Add the display to the list, fs and assign it an ID
    int VideoDevice::AddDisplay(Display* display, bool devMGRLocked) {
        if (m_info == nullptr || m_info->manager == nullptr)
            return -ENODEV;

        m_lock.Lock();
        if (m_nextDisplayID >= MaxDisplays) {
            m_lock.Unlock();
            return -ENOSPC;
        }
        const uint32_t id = m_nextDisplayID++;
        m_lock.Unlock();

        display->SetID(id);
        display->SetVideoDevice(this);
        
        DisplayVNode* vnode = display->CreateVNode(m_info->manager->GetDevFS());
        if (vnode == nullptr)
            return -ENOMEM;

        m_lock.Lock();
        m_displays[id] = display;
        display->UpdateOwner();
        m_lock.Unlock();

        FBDev_Register(display, devMGRLocked);
        
        char name[32];
        snprintf(name, 32, "display%u", id);
        
        DeviceManager::CreateParams params{};
        params.info = m_info;
        params.name = name;
        params.type = FS::VType::CHR;
        params.mode = 0660;
        params.setDevice = false;
        params.vnode = vnode;
        return m_info->manager->CreateSubItem(".", params);
    }

    Display* VideoDevice::GetDisplay(uint64_t id) {
        m_lock.Lock();
        Display* display = id < MaxDisplays ? m_displays[id] : nullptr;
        m_lock.Unlock();
        return display;
    }

    int VideoDevice::RemoveDisplay(uint64_t id) {
        m_lock.Lock();
        Display* display = id < MaxDisplays ? m_displays[id] : nullptr;
        if (display != nullptr)
            m_displays[id] = nullptr;
        m_lock.Unlock();
        if (display == nullptr)
            return -EINVAL;

        char name[32];
        snprintf(name, 32, "display%lu", id);

        display->SetID(UINT64_MAX);
        return m_info->manager != nullptr ? m_info->manager->RemoveSubItem(name, m_info) : 0;
    }

    uint64_t VideoDevice::GetID() {
        return m_id;
    }

    void VideoDevice::SetID(uint64_t id) {
        m_id = id;
    }

    const char* VideoDevice::GetDriverName() const {
        return "unknown";
    }

    Mutex& VideoDevice::GetLock() {
        return m_lock;
    }

    bool VideoDevice::HasMaster() const {
        return m_master != nullptr;
    }

    bool VideoDevice::HasGrant(const DisplayFile* file) const {
        return m_master != nullptr && file->grantEpoch == m_masterEpoch;
    }

    int VideoDevice::OpenCard(int flags, CardFile** out) {
        CardFile* file = new CardFile{flags};
        if (file == nullptr)
            return -ENOMEM;
        *out = file;
        return ESUCCESS;
    }

    void VideoDevice::CloseCard(CardFile* file) {
        m_lock.Lock();
        if (m_master == file)
            DropMasterLocked();
        m_lock.Unlock();
        delete file;
    }

    void VideoDevice::GetCardInfo(FOSV_CardInfo* out) {
        memset(out, 0, sizeof(FOSV_CardInfo));
        out->abiVersion = FOSV_ABI_VERSION;
        strncpy(reinterpret_cast<char*>(out->driver), GetDriverName(), sizeof(out->driver) - 1);

        m_lock.Lock();
        for (uint32_t i = 0; i < MaxDisplays; i++) {
            if (m_displays[i] != nullptr)
                out->displayMask |= UINT64_C(1) << i;
        }
        m_lock.Unlock();
    }

    int VideoDevice::SetMaster(CardFile* file) {
        if ((file->openFlags & O_ACCMODE) != O_RDWR)
            return -EPERM;

        m_lock.Lock();
        int rc = ESUCCESS;
        if (m_master != file) {
            if (m_master != nullptr)
                rc = -EBUSY;
            for (Display* display : m_displays) {
                if (display != nullptr && display->m_fbdevMappings > 0)
                    rc = -EBUSY;
            }
            if (rc >= 0) {
                m_master = file;
                UpdateOwners();
            }
        }
        m_lock.Unlock();
        return rc;
    }

    int VideoDevice::DropMaster(CardFile* file) {
        m_lock.Lock();
        int rc = ESUCCESS;
        if (m_master == file)
            DropMasterLocked();
        else
            rc = -EPERM;
        m_lock.Unlock();
        return rc;
    }

    int VideoDevice::GrantDisplay(CardFile* file, FileDescriptor* target) {
        m_lock.Lock();
        int rc = -EINVAL;
        if (m_master != file)
            rc = -EPERM;
        else {
            for (Display* display : m_displays) {
                if (display == nullptr || target->GetVNode() != display->GetVNode())
                    continue;
                DisplayFile* displayFile = static_cast<DisplayFile*>(target->GetDevicePriv());
                if (displayFile != nullptr) {
                    displayFile->grantEpoch = m_masterEpoch;
                    rc = ESUCCESS;
                }
                break;
            }
        }
        m_lock.Unlock();
        return rc;
    }

    int VideoDevice::ApplyCommit(ModeRequest* requests, uint32_t count, bool testOnly, uint32_t* failed) {
        for (uint32_t i = 0; i < count; i++) {
            int rc = requests[i].display->ApplyMode(requests[i], true);
            if (rc < 0) {
                *failed = i;
                return rc;
            }
        }
        if (testOnly)
            return ESUCCESS;

        for (uint32_t i = 0; i < count; i++) {
            int rc = requests[i].display->ApplyMode(requests[i], false);
            if (rc >= 0)
                continue;

            *failed = i;
            while (i-- > 0) {
                ModeRequest old;
                requests[i].display->FillCurrentMode(&old);
                requests[i].display->ApplyMode(old, false);
            }
            return rc;
        }

        for (uint32_t i = 0; i < count; i++) {
            requests[i].display->m_timing = requests[i].timing;
            requests[i].display->m_layout = requests[i].layout;
        }
        return ESUCCESS;
    }

    void VideoDevice::DropMasterLocked() {
        m_master = nullptr;
        m_masterEpoch++;
        UpdateOwners();
    }

    void VideoDevice::UpdateOwners() {
        for (Display* display : m_displays) {
            if (display != nullptr)
                display->UpdateOwner();
        }
    }

    // Assign the VideoDevice an ID and add to the list and fs
    int RegisterVideoDevice(VideoDevice* device) {
        if (device == nullptr)
            return -ENODEV;

        DeviceManager::DeviceInfo* info = device->GetInfo();
        if (info == nullptr || info->manager == nullptr)
            return -ENODEV;

        uint64_t id = g_lastVideoDeviceID.fetch_add(1);
        device->SetID(id);

        g_videoDevices.lock();
        g_videoDevices.Insert(id, device);
        g_videoDevices.unlock();

        char name[16];
        snprintf(name, 16, "gpu%lu", id);

        DeviceManager::CreateParams params{};
        params.info = info;
        params.name = name;
        params.type = FS::VType::DIR;
        params.mode = 0770;
        params.setDevice = false;
        int rc = info->manager->CreateRootItem(params);
        if (rc < 0)
            return rc;

        CardVNode* card = new CardVNode(info->manager->GetDevFS(), device);
        if (card == nullptr)
            return -ENOMEM;

        DeviceManager::CreateParams cardParams{};
        cardParams.info = info;
        cardParams.name = "card";
        cardParams.type = FS::VType::CHR;
        cardParams.mode = 0660;
        cardParams.setDevice = false;
        cardParams.vnode = card;
        return info->manager->CreateSubItem(".", cardParams);
    }

    FBVideoDevice* Video_CreateFBDevice() {
        FBDisplay* early = FBConsole_GetEarlyDisplay();
        if (early == nullptr)
            return nullptr;

        ScanoutView view;
        early->GetScanoutView(&view);

        FBVideoDevice* dev = new FBVideoDevice();
        FBDisplay* display = new FBDisplay(UINT64_MAX);
        if (dev == nullptr || display == nullptr) {
            if (dev != nullptr)
                delete dev;
            if (display != nullptr)
                delete display;
            return nullptr;
        }

        if (display->Configure(view.fb, view.physBase, view.apertureSize, view.offset) < 0) {
            delete display;
            delete dev;
            return nullptr;
        }

        dev->SetDisplay(display);
        
        DeviceManager::DeviceInfo* info = nullptr;
        int rc = g_DeviceManager->AddDevice(dev, &info);
        if (rc < 0) {
            delete display;
            delete dev;
            return nullptr;
        }

        rc = dev->Init(info);
        if (rc < 0) {
            delete display; // no need to remove the display as the device is being destroyed anyway
            delete dev;
            return nullptr;
        }

        rc = RegisterVideoDevice(dev);
        if (rc < 0) {
            delete display;
            delete dev;
            return nullptr;
        }

        rc = dev->AddDisplay(display, false);
        if (rc < 0) {
            // TODO: remove video device
            delete display;
            delete dev;
            return nullptr;
        }

        return dev;
    }

    // Setup the new FB console. Creates a generic FB device using the boot framebuffer if no devices exist.
    int Video_FullInit() {
        FBDisplay* display = nullptr;
        g_videoDevices.lock();
        if (!g_videoDevices.isEmpty()) {
            g_videoDevices.forEach([&](uint64_t id, VideoDevice* device) -> bool {
                if (device == nullptr)
                    return true;
                
                display = device->GetFBDisplay();
                return display == nullptr;
            });
        }
        g_videoDevices.unlock();

        if (display == nullptr) { // no device was able to provide one, so we must create one with the boot framebuffer
            FBVideoDevice* device = Video_CreateFBDevice();
            if (device == nullptr)
                return -ENODEV;

            display = device->GetFBDisplay();
            if (display == nullptr)
                return -ENODEV;
        }

        int rc = FBConsole_FullInit(display);
        if (rc < 0)
            return rc;

        rc = display->SetPreferredMode();
        if (rc < 0)
            printf("Video: can't switch to the preferred mode (%d)\n", rc);
        return ESUCCESS;
    }
}
