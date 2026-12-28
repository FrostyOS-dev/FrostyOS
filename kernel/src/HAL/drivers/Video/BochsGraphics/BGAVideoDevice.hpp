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

#ifndef _BGA_VIDEO_DEVICE_HPP
#define _BGA_VIDEO_DEVICE_HPP

#include "../Display.hpp"

#include "../FBVideo/FBVideoDevice.hpp"

#include "../../DeviceManager.hpp"
#include "../../PCIDevice.hpp"

#include <Graphics/Framebuffer.hpp>

#include <Memory/PhysMap.hpp>

namespace Video {
    
    class BGAVideoDevice final : public FBVideoDevice, public PCIDevice {
    public:
        BGAVideoDevice(PCIItem* item);
        ~BGAVideoDevice() override;
        
        int Init() override;
        int Init(DeviceManager::DeviceInfo* info) override;
        
        int Open(int flags, const Credential& cred) override { return -ENOTSUP; };
        int Close(int flags, const Credential& cred) override { return -ENOTSUP; };
        int Read(void* out, size_t size, int flags, uint64_t offset, size_t* bytesRead, const Credential& cred) override { return -ENOTSUP; };
        int Write(const void* in, size_t size, int flags, uint64_t offset, size_t* bytesWritten, const Credential& cred) override { return -ENOTSUP; };
        int Mmap(uint64_t offset, size_t size, VMM::MemoryObject** obj, const Credential& cred) override { return -ENOTSUP; };
        int Munmap() override { return -ENOTSUP; };
        int Ioctl(size_t op, void* arg, int* result, Process* proc, const Credential& cred) override { return ENOTSUP; };

        int ProgramMode(FrameBuffer& geometry, uint64_t offset, bool testonly);

        SizeLimits GetSizeLimits() const { return {64, 64, m_maxWidth, m_maxHeight}; }
        const char* GetDriverName() const override { return "bga"; }

        bool ReadEDIDBlock(size_t index, uint8_t* out);

    protected:
        uint16_t m_maxWidth = 0, m_maxHeight = 0;
        uint8_t m_maxBPP = 0;
        uint64_t m_vramPhys = 0;
        uint64_t m_vramSize = 0;

    private:
        enum class BGAReg : uint16_t;

        struct DispiState {
            uint16_t enable, xres, yres, bpp, virtWidth, virtHeight, xOffset, yOffset;
        };

        uint16_t ReadRegister(BGAReg reg);
        void WriteRegister(BGAReg reg, uint16_t value);

        void GetMode(uint16_t& w, uint16_t& h, uint8_t& bpp);
        int ComputeMode(uint16_t w, uint16_t h, uint8_t bpp, uint64_t offset, DispiState& target, uint64_t& pitch) const;
        int SetMode(uint16_t w, uint16_t h, uint8_t bpp, uint64_t offset, uint64_t* pitchOut);

        void SaveState(DispiState& state);
        void WriteState(const DispiState& state);
        bool StateMatches(const DispiState& state);

        VMM::PhysMapping m_mmioMap;
        volatile uint8_t* m_mmio = nullptr;
    };
}

#endif /* _BGA_VIDEO_DEVICE_HPP */