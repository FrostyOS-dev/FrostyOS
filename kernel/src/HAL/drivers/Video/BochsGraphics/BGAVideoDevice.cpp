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

#include "BGADisplay.hpp"
#include "BGAVideoDevice.hpp"

#include "../FBVideo/FBDisplay.hpp"
#include "../FBVideo/FBVideoDevice.hpp"

#include "../VideoDevice.hpp"

#include "../../PCI.hpp"

#include <Graphics/Framebuffer.hpp>

#include <Memory/PagingUtil.hpp>

#ifdef __x86_64__
#include <arch/x86_64/IO.h>

#define VBE_DISPI_IOPORT_INDEX 0x01CE
#define VBE_DISPI_IOPORT_DATA  0x01CF
#endif

namespace Video {

    namespace {
        constexpr uint16_t BGADisplayDisabled = 0x00;
        constexpr uint16_t BGADisplayEnabled  = 0x01;
        constexpr uint16_t BGAGetCaps         = 0x02;
        constexpr uint16_t BGALinearFBEnabled = 0x40;
        constexpr uint16_t BGANoClearMem      = 0x80;

        PixelFormat FormatForBPP(uint8_t bpp, uint64_t& bytesPerPixel) {
        switch (bpp) {
        case 0x10:
            bytesPerPixel = 2;
            return PixelFormat::RGB565;
        case 0x20:
            bytesPerPixel = 4;
            return PixelFormat::XRGB8888;
        default:
            return PixelFormat::UNKNOWN;
        }
        }
    }

    enum class BGAVideoDevice::BGAReg : uint16_t {
        ID          = 0x0,
        XRES        = 0x1,
        YRES        = 0x2,
        BPP         = 0x3,
        ENABLE      = 0x4,
        BANK        = 0x5,
        VIRT_WIDTH  = 0x6,
        VIRT_HEIGHT = 0x7,
        X_OFFSET    = 0x8,
        Y_OFFSET    = 0x9,
        VRAM64K     = 0xA
    };


    BGAVideoDevice::BGAVideoDevice(PCIItem* item) : FBVideoDevice(), PCIDevice(item) {

    }

    BGAVideoDevice::~BGAVideoDevice() {

    }

    int BGAVideoDevice::Init() {
        return -EIO; // only valid for early boot
    }

    int BGAVideoDevice::Init(DeviceManager::DeviceInfo* info) {
        SetInfo(info);

        if (ReadRegister(BGAReg::ID) != 0xB0C5)
            return -ENOTSUP;

        // Read PCI BAR0 to get the VRAM physical address
        uint64_t physAddr = 0;
        {
            PCIItem* i = GetItem();
            if (i == nullptr)
                return -EIO;

            uint16_t command = 0;
            if (!i->Read16(PCI_CONFIG_COMMAND, &command))
                return -EIO;
            if ((command & 7) != 7) {
                command |= 7;
                if (!i->Write16(PCI_CONFIG_COMMAND, command))
                    return -EIO;
            }

            uint8_t data = 0xFF;
            if (!i->Read8(PCI_CONFIG_HEADERTYPE, &data) || data != 0)
                return -EIO;

            uint32_t tempAddr = 0;
            if (!i->Read32(PCI_HEADER0_BAR0, &tempAddr))
                return -EIO;
            assert((tempAddr & 0x6) == 0); // type 0
            physAddr = static_cast<uint64_t>(tempAddr) & UINT64_C(0xFFFFFFF0);
        }

        // Get maximums
        uint16_t enable = ReadRegister(BGAReg::ENABLE);
        WriteRegister(BGAReg::ENABLE, enable | BGAGetCaps);
        GetMode(m_maxWidth, m_maxHeight, m_maxBPP);
        WriteRegister(BGAReg::ENABLE, enable);

        m_maxVRAM = static_cast<uint32_t>(ReadRegister(BGAReg::VRAM64K)) * UINT32_C(65536);

        // Describe the current mode
        FrameBuffer fb = {};
        fb.baseAddr = nullptr;
        
        uint8_t bpp;
        uint16_t w, h;
        GetMode(w, h, bpp);

        fb.width = w;
        fb.height = h;
        fb.pixform = FormatForBPP(bpp, fb.pitch);
        if (fb.pixform == PixelFormat::UNKNOWN)
            return -ENOTSUP;
        fb.pitch *= fb.width;

        BGADisplay* display = new BGADisplay(UINT64_MAX);
        if (display == nullptr)
            return -ENOMEM;

        int rc = display->Configure(fb, physAddr, m_maxVRAM);
        if (rc >= 0) {
            SetDisplay(display);
            rc = display->Init();
        }
        if (rc >= 0)
            rc = display->MapAperature();
        if (rc < 0) {
            SetDisplay(nullptr);
            delete display;
            return rc;
        }

        rc = RegisterVideoDevice(this);
        if (rc >= 0)
            rc = AddDisplay(display);
        return rc < 0 ? rc : 0;
    }

    uint16_t BGAVideoDevice::ReadRegister(BGAReg reg) {
#ifdef __x86_64__
        x86_64_outw(VBE_DISPI_IOPORT_INDEX, static_cast<uint16_t>(reg));
        return x86_64_inw(VBE_DISPI_IOPORT_DATA);
#endif
    }

    void BGAVideoDevice::WriteRegister(BGAReg reg, uint16_t value) {
#ifdef __x86_64__
        x86_64_outw(VBE_DISPI_IOPORT_INDEX, static_cast<uint16_t>(reg));
        x86_64_outw(VBE_DISPI_IOPORT_DATA, value);
#endif
    }

    void BGAVideoDevice::GetMode(uint16_t& w, uint16_t& h, uint8_t& bpp) {
        w = ReadRegister(BGAReg::XRES);
        h = ReadRegister(BGAReg::YRES);
        bpp = ReadRegister(BGAReg::BPP);
    }

    bool BGAVideoDevice::SetMode(uint16_t w, uint16_t h, uint8_t bpp) {
        WriteRegister(BGAReg::ENABLE, BGADisplayDisabled);
        WriteRegister(BGAReg::XRES, w);
        WriteRegister(BGAReg::YRES, h);
        WriteRegister(BGAReg::BPP, bpp);
        WriteRegister(BGAReg::ENABLE, BGADisplayEnabled | BGALinearFBEnabled | BGANoClearMem);
        if (ReadRegister(BGAReg::XRES) != w || ReadRegister(BGAReg::YRES) != h || ReadRegister(BGAReg::BPP) != bpp) {
            // TODO: maybe verify a partial change didn't happen?
            return false;
        }
        return true;
    }


    static const PCIDeviceID bgaIDTable[] = {
        {0x1234, 0x1111, 0x03, 0x00, INT_MAX},
        {0, 0, 0, 0, 0}
    };

    static int BGAVideoDevProbe(PCIItem* item, PCIDevice** outDev) {
        BGAVideoDevice* dev = new BGAVideoDevice(item);
        *outDev = dev;

        printf("Video: Found Bochs Graphics Adaptor\n");

        return 0;
    }

    static const PCIDriver g_BGADriver = {
        .name = "BGAVideoDevice",
        .idTable = bgaIDTable,
        .Probe = &BGAVideoDevProbe,
        .Remove = nullptr
    };

    REGISTER_PCI_DRIVER(g_BGADriver);
}