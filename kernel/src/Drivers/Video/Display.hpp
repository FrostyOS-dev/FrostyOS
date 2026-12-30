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

#ifndef _HAL_VIDEO_DISPLAY_HPP
#define _HAL_VIDEO_DISPLAY_HPP

#include <stddef.h>
#include <stdint.h>

#include <frostyos/video.h>

#include <Memory/VMM.hpp>

#include "ModeList.hpp"

namespace FS {
    class VFS;
}

class Process;

namespace Video {
    class Display;
    class DisplayVNode;
    class FBDisplay;
    class VideoDevice;

    enum class DisplayOwner : uint8_t {
        Console,
        FBDev,
        Master
    };

    struct DisplayFile {
        int openFlags;
        uint64_t grantEpoch;
    };

    struct SizeLimits {
        uint16_t minWidth, minHeight, maxWidth, maxHeight;
    };

    struct ModeRequest {
        Display* display;
        FOSV_ModeTiming timing;
        uint32_t format; // FOSV_FORMAT_*
        uint64_t modifier;
        uint64_t offset;
        FOSV_ScanoutLayout layout; // filled by driver
    };

    class Display {
    public:
        static constexpr uint32_t MaxFormats = 8;

        Display(uint64_t id);
        virtual ~Display();

        virtual int Init();

        uint64_t GetID() const;
        void SetID(uint64_t);
        void SetVideoDevice(VideoDevice* device);

        DisplayVNode* CreateVNode(FS::VFS* vfs);
        DisplayVNode* GetVNode();

        virtual FBDisplay* AsFBDisplay();
        virtual uint32_t GetCaps() const;
        virtual uint64_t GetFramebufferSize() const;

        int OpenFile(int flags, DisplayFile** out);
        void CloseFile(DisplayFile* file);
        int MmapFile(const DisplayFile* file, uint64_t offset, size_t size, VMM::MemoryObject** obj);
        int Ioctl(DisplayFile* file, size_t op, void* arg, Process* proc);

        void GetInfo(FOSV_DisplayInfo* out);
        void GetMode(ModeRequest* out);
        void CopyModes(ModeList* out, uint32_t* generation);
        uint32_t CopyFormats(FOSV_FormatEntry (&out)[MaxFormats], uint32_t* generation); // returns the count

        int SetModeFromFile(const DisplayFile* file, FOSV_SetModeArg* arg);
        int SetModeFromKernel(uint32_t width, uint32_t height, uint32_t format, uint64_t offset, bool testOnly, ModeRequest* result = nullptr);

        // fbdev emulation
        int MmapFBDev(uint64_t offset, size_t size, VMM::MemoryObject** obj);
        void FBDevAttach();
        void FBDevDetach();

        void LoadEDID(); // once, before Init.
        int CopyEDID(uint8_t** out, uint32_t* size, uint32_t* generation); // caller frees *out with delete[]
        int SetPreferredMode();

    protected:
        void Lock() const;
        void Unlock() const;

        virtual SizeLimits GetSizeLimits() const = 0;
        virtual uint32_t GetFormats(FOSV_FormatEntry (&out)[MaxFormats]) const = 0;
        virtual int ApplyMode(ModeRequest& request, bool testOnly) = 0;
        virtual VMM::MemoryObject* CreateFramebufferObject(bool fbdev);
        virtual void HideConsole();
        virtual void ShowConsole();

        void RebuildModes();

        virtual bool ReadEDIDBlock(size_t index, uint8_t* out);
        virtual void BuildModes(ModeList& list, const ModeList* monitor) = 0;

        ModeList m_modes;
        FOSV_ModeTiming m_timing;
        FOSV_ScanoutLayout m_layout;
        DisplayOwner m_owner;

    private:
        friend class VideoDevice;

        void FillCurrentMode(ModeRequest* out);
        int CheckCustomSize(uint32_t width, uint32_t height) const;
        bool SupportsFormat(uint32_t format, uint64_t modifier) const;
        int SetModeLocked(ModeRequest& request, bool testOnly);
        void UpdateOwner();
        void RestoreConsoleMode();

        uint64_t m_id;
        DisplayVNode* m_vnode;
        VideoDevice* m_videoDevice;
        uint32_t m_generation;
        ModeRequest m_consoleMode;
        uint32_t m_fbdevMappings;
        VMM::MemoryObject* m_masterObj;
        VMM::MemoryObject* m_fbdevObj;
        uint8_t* m_edid;
        uint32_t m_edidSize;
        uint16_t m_widthMM, m_heightMM;
    };
}

#endif /* _HAL_VIDEO_DISPLAY_HPP */