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
        uint64_t aperatureSize;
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

        virtual int Open(int flags) override;
        virtual int Close(int flags) override;
        virtual int Read(void* out, size_t size, int flags, uint64_t offset, size_t* bytesRead) override;
        virtual int Write(const void* in, size_t size, int flags, uint64_t offset, size_t* bytesWritten) override;
        virtual int Mmap(uint64_t offset, size_t size, VMM::MemoryObject** obj) override;
        virtual int Munmap() override;
        virtual int Ioctl(size_t op, void* arg, int* result, Process* proc) override;

        FBDisplay* AsFBDisplay() override { return this; }

        int Configure(const FrameBuffer& geometry, uint64_t physBase, uint64_t aperatureSize, uint64_t offset = 0);

        int SetFrameBuffer(const FrameBuffer* framebuffer);

        int MapAperature();
        void UnmapAperature();

        void GetScanoutView(ScanoutView* out) const;
        uint64_t GetAperaturePhys() const;
        uint64_t GetAperatureSize() const;

        FrameBuffer* GetFrameBuffer();

        int AddScanoutListener(ScanoutListener* listener);
        int RemoveScanoutListener(ScanoutListener* listener);

        int SetScanout(const FrameBuffer& geometry, uint64_t offset, bool testOnly = false, FrameBuffer* result = nullptr);

        int ClaimScanout();
        void ReleaseScanout();

        void GetModeSnapshot(FOSV_VideoMode* mode, ScanoutView* view) const;

        void SetDevice(FBVideoDevice* device);
        FBVideoDevice* GetDevice();

        virtual VMM::Protection GetDefaultProt();

    protected:
        virtual int ProgramScanout(FrameBuffer& geometry, uint64_t offset, bool testOnly);

        void UpdateModeInfo();

        ScanoutView m_view;
        bool m_configured;

    private:
        bool FitsAperature(const FrameBuffer& geometry, uint64_t offset) const;

        FrameBuffer m_bootGeometry;
        uint64_t m_bootOffset;
        void* m_kernelMapping;
        FBVideoDevice* m_device;
        VMM::MemoryObject* m_memObj;
        ScanoutListener* m_listeners[MaxScanoutListeners];
        size_t m_listenerCount;
        uint32_t m_userClaims;
        mutable Mutex m_lock;
    };
}


#endif /* _HAL_FBVIDEO_DISPLAY_HPP */