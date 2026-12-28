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

#ifndef _HAL_FBVIDEO_DISPLAY_HPP
#define _HAL_FBVIDEO_DISPLAY_HPP

#include <stddef.h>
#include <stdint.h>

#include <frostyos/video.h>

#include <Graphics/Framebuffer.hpp>

#include <Memory/VMM.hpp>

#include "../Display.hpp"

namespace Video {
    class DisplayVNode;

    class FBVideoDevice;
    class FBDisplay;

    struct ScanoutView {
        FrameBuffer fb;
        uint64_t physBase;
        uint64_t apertureSize;
        uint64_t offset;
    };

    class ScanoutListener {
    public:
        virtual ~ScanoutListener() = default;

        virtual void ScanoutSuspend(FBDisplay* display) = 0;

        virtual void ScanoutResume(FBDisplay* display, const ScanoutView& view) = 0;
    };

    class FBDisplay : public Display {
    public:
        static constexpr size_t MaxScanoutListeners = 4;

        FBDisplay(uint64_t id);
        virtual ~FBDisplay();

        virtual int Init() override;

        FBDisplay* AsFBDisplay() override;
        uint32_t GetCaps() const override;
        uint64_t GetFramebufferSize() const override;

        int Configure(const FrameBuffer& geometry, uint64_t physBase, uint64_t apertureSize, uint64_t offset = 0);
        int SetFrameBuffer(const FrameBuffer* framebuffer);

        int MapAperture();
        void UnmapAperture();

        void GetScanoutView(ScanoutView* out) const;
        uint64_t GetAperturePhys() const;
        uint64_t GetApertureSize() const;
        FrameBuffer* GetFrameBuffer();

        int AddScanoutListener(ScanoutListener* listener);
        int RemoveScanoutListener(ScanoutListener* listener);

        void SetDevice(FBVideoDevice* device);
        FBVideoDevice* GetDevice() const;

        static void SetBootEDID(const void* edid, size_t size);

    protected:
        SizeLimits GetSizeLimits() const override;
        uint32_t GetFormats(FOSV_FormatEntry (&out)[MaxFormats]) const override;
        int ApplyMode(ModeRequest& request, bool testOnly) override;
        VMM::MemoryObject* CreateFramebufferObject(bool fbdev) override;
        void HideConsole() override;
        void ShowConsole() override;

        bool ReadEDIDBlock(size_t index, uint8_t* out) override;
        void BuildModes(ModeList& list, const ModeList* monitor) override;

        virtual int ProgramScanout(FrameBuffer& geometry, const FOSV_ModeTiming& timing, uint64_t offset, bool testOnly);

        ScanoutView m_view;
        bool m_configured;

    private:
        bool FitsAperture(const FrameBuffer& geometry, uint64_t offset) const;
        bool IsModeUsable(const FOSV_ModeTiming& timing);
        VMM::MemoryObject* CreateApertureObject(VMM::DefaultPager* pager);

        void AddUsableModes(ModeList& list, const FOSV_ModeTiming* modes, uint32_t count);

        FrameBuffer m_bootGeometry;
        uint64_t m_bootOffset;
        void* m_kernelMapping;
        FBVideoDevice* m_device;
        VMM::MemoryObject* m_memObj;
        ScanoutListener* m_listeners[MaxScanoutListeners];
        size_t m_listenerCount;
    };
}


#endif /* _HAL_FBVIDEO_DISPLAY_HPP */