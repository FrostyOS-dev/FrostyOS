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
#include "ModeList.hpp"
#include "VideoDevice.hpp"

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <util.h>

#include <frostyos/video.h>

#include <fs/FDManager.hpp>
#include <fs/FileDescriptor.hpp>

#include <Scheduling/Process.hpp>

#include <SystemCalls/SystemCall.hpp>

namespace Video {
    namespace {
        static_assert(sizeof(FOSV_ModeTiming) == 32);
        static_assert(sizeof(FOSV_ScanoutLayout) == 32);
        static_assert(sizeof(FOSV_FormatEntry) == 16);
        static_assert(sizeof(FOSV_CardInfo) == 32);
        static_assert(sizeof(FOSV_GrantArg) == 8);
        static_assert(sizeof(FOSV_ArrayArg) == 16);
        static_assert(sizeof(FOSV_SetModeArg) == 96);
        static_assert(sizeof(FOSV_DisplayInfo) == 112);
        static_assert(offsetof(FOSV_DisplayInfo, currentModeIndex) == 24); // catch hidden padding
        static_assert(offsetof(FOSV_DisplayInfo, apertureSize) == 40);

        constexpr uint32_t ArgNone = 0;
        constexpr uint32_t ArgIn = 1;
        constexpr uint32_t ArgOut = 2;
        constexpr uint32_t ArgInOut = ArgIn | ArgOut;

        constexpr size_t MaxArgSize = 112;

        template <typename Target, typename File>
        struct IoctlEntry {
            uint32_t op;
            uint32_t size;
            uint32_t flags;
            int (*handler)(Target* target, File* file, void* arg, Process* proc);
        };

        template <typename Target, typename File, size_t N>
        constexpr bool ArgsFit(const IoctlEntry<Target, File> (&table)[N]) {
            for (const auto& entry : table) {
                if (entry.size > MaxArgSize)
                    return false;
            }
            return true;
        }

        template <typename Target, typename File, size_t N>
        int Dispatch(const IoctlEntry<Target, File> (&table)[N], Target* target, File* file, size_t op, void* userArg, Process* proc) {
            for (const auto& entry : table) {
                if (entry.op != op)
                    continue;

                alignas(8) uint8_t arg[MaxArgSize] = {};
                if ((entry.flags & ArgIn) != 0 && !UserRead(userArg, arg, entry.size, proc))
                    return EFAULT;
                int rc = entry.handler(target, file, arg, proc);
                if (rc == 0 && (entry.flags & ArgOut) != 0 && !UserWrite(userArg, arg, entry.size, proc))
                    return EFAULT;
                return rc;
            }
            return ENOTTY;
        }

        int WriteArray(FOSV_ArrayArg* arg, const void* data, uint32_t count, size_t elementSize, uint32_t generation, Process* proc) {
            const uint32_t copied = MIN(arg->count, count);
            if (copied > 0 && !UserWrite(reinterpret_cast<void*>(arg->ptr), data, copied * elementSize, proc))
                return EFAULT;
            arg->count = count;
            arg->generation = generation;
            return 0;
        }

        // Display

        int GetDisplayInfo(Display* display, DisplayFile*, void* arg, Process*) {
            display->GetInfo(static_cast<FOSV_DisplayInfo*>(arg));
            return 0;
        }

        int GetModes(Display* display, DisplayFile*, void* arg, Process* proc) {
            ModeList* modes = new ModeList; // ~2KiB, too big for a stack allocation
            if (modes == nullptr)
                return ENOMEM;
            uint32_t generation = 0;
            display->CopyModes(modes, &generation);
            int rc = WriteArray(static_cast<FOSV_ArrayArg*>(arg), modes->Data(), modes->Count(), sizeof(FOSV_ModeTiming), generation, proc);
            delete modes;
            return rc;
        }

        int GetFormats(Display* display, DisplayFile*, void* arg, Process* proc) {
            FOSV_FormatEntry formats[Display::MaxFormats] = {};
            uint32_t generation = 0;
            const uint32_t count = display->CopyFormats(formats, &generation);
            return WriteArray(static_cast<FOSV_ArrayArg*>(arg), formats, count, sizeof(FOSV_FormatEntry), generation, proc);
        }

        int GetEDID(Display* display, DisplayFile*, void* arg, Process* proc) { // no EDID parser yet, so empty for now
            uint8_t* edid = nullptr;
            uint32_t size = 0;
            uint32_t generation = 0;
            int rc = display->CopyEDID(&edid, &size, &generation);
            if (rc < 0)
                return -rc;
            rc = WriteArray(static_cast<FOSV_ArrayArg*>(arg), edid, size, 1, generation, proc);
            delete[] edid;
            return rc;
        }

        int SetMode(Display* display, DisplayFile* file, void* arg, Process*) {
            return -display->SetModeFromFile(file, static_cast<FOSV_SetModeArg*>(arg));
        }

        constexpr IoctlEntry<Display, DisplayFile> g_displayIoctls[] = {
            {FOSV_GET_DISPLAY_INFO, sizeof(FOSV_DisplayInfo), ArgOut,   GetDisplayInfo},
            {FOSV_GET_MODES,        sizeof(FOSV_ArrayArg),    ArgInOut, GetModes},
            {FOSV_GET_FORMATS,      sizeof(FOSV_ArrayArg),    ArgInOut, GetFormats},
            {FOSV_GET_EDID,         sizeof(FOSV_ArrayArg),    ArgInOut, GetEDID},
            {FOSV_SET_MODE,         sizeof(FOSV_SetModeArg),  ArgInOut, SetMode},
        };
        static_assert(ArgsFit(g_displayIoctls));

        // Card

        int CardGetInfo(VideoDevice* device, CardFile*, void* arg, Process*) {
            device->GetCardInfo(static_cast<FOSV_CardInfo*>(arg));
            return 0;
        }

        int CardSetMaster(VideoDevice* device, CardFile* file, void*, Process*) {
            return -device->SetMaster(file);
        }

        int CardDropMaster(VideoDevice* device, CardFile* file, void*, Process*) {
            return -device->DropMaster(file);
        }

        int CardGrantDisplay(VideoDevice* device, CardFile* file, void* data, Process* proc) {
            const FOSV_GrantArg* arg = static_cast<const FOSV_GrantArg*>(data);
            if (arg->flags != 0)
                return EINVAL;

            FileDescriptorManager* mgr = proc->GetFDManager();
            if (mgr == nullptr)
                return ENOTSUP;

            FileDescriptor* target = mgr->Get(arg->fd);
            if (target == nullptr || !target->isOpen()) {
                if (target != nullptr)
                    target->Unref();
                return EBADF;
            }
            int rc = device->GrantDisplay(file, target);
            target->Unref();
            return -rc;
        }

        constexpr IoctlEntry<VideoDevice, CardFile> g_cardIoctls[] = {
            {FOSV_CARD_GET_INFO,      sizeof(FOSV_CardInfo), ArgOut,  CardGetInfo},
            {FOSV_CARD_SET_MASTER,    0,                     ArgNone, CardSetMaster},
            {FOSV_CARD_DROP_MASTER,   0,                     ArgNone, CardDropMaster},
            {FOSV_CARD_GRANT_DISPLAY, sizeof(FOSV_GrantArg), ArgIn,   CardGrantDisplay},
        };
        static_assert(ArgsFit(g_cardIoctls));
    }

    int Display::Ioctl(DisplayFile* file, size_t op, void* arg, Process* proc) {
        return Dispatch(g_displayIoctls, this, file, op, arg, proc);
    }

    int VideoDevice::CardIoctl(CardFile* file, size_t op, void* arg, Process* proc) {
        return Dispatch(g_cardIoctls, this, file, op, arg, proc);
    }
}
