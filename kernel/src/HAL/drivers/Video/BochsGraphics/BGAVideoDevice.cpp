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

#include "../EDID.hpp"
#include "../VideoDevice.hpp"

#include "../../PCI.hpp"

#include <errno.h>
#include <stdint.h>

#include <Graphics/Framebuffer.hpp>

#include <Memory/PagingUtil.hpp>
#include <Memory/PhysMap.hpp>
#include <Memory/VMM.hpp>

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

        constexpr uint16_t BGAIDMask = 0xFFF0;
        constexpr uint16_t BGAID0    = 0xB0C0;

        constexpr uint64_t BGAMMIOSize        = 0x1000;
        constexpr uint64_t BGAMMIODispiOffset = 0x0500;
        constexpr size_t   BGAMMIOEDIDSize    = 0x0400;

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

        uint8_t BPPForFormat(PixelFormat format) {
            switch (format) {
            case PixelFormat::RGB565:
                return 16;
            case PixelFormat::XRGB8888:
                return 32;
            default:
                return 0; // unsupported/unknown
            }
        }

        bool ReadMemoryBAR(PCIItem* item, uint8_t index, uint64_t& base, uint64_t& size) {
            if (index > 5)
                return false;
            const uint16_t reg = PCI_HEADER0_BAR0 + index * 4;

            uint32_t lo = 0;
            if (!item->Read32(reg, &lo) || (lo & 0x1) != 0)
                return false;
            const bool is64 = ((lo >> 1) & 0x3) == 0x2;
            if (is64 && index == 5)
                return false;

            uint32_t hi = 0;
            if (is64 && !item->Read32(reg + 4, &hi))
                return false;

            uint16_t command = 0;
            if (!item->Read16(PCI_CONFIG_COMMAND, &command))
                return false;
            item->Write16(PCI_CONFIG_COMMAND, command & ~UINT16_C(0x3));

            uint32_t sizeLo = 0;
            uint32_t sizeHi = 0xFFFFFFFF;
            item->Write32(reg, 0xFFFFFFFF);
            item->Read32(reg, &sizeLo);
            item->Write32(reg, lo);
            if (is64) {
                item->Write32(reg + 4, 0xFFFFFFFF);
                item->Read32(reg + 4, &sizeHi);
                item->Write32(reg + 4, hi);
            }

            item->Write16(PCI_CONFIG_COMMAND, command);

            if ((sizeLo & ~UINT32_C(0xF)) == 0 && (!is64 || sizeHi == 0))
                return false;

            const uint64_t mask = (static_cast<uint64_t>(sizeHi) << 32) | (sizeLo & ~UINT32_C(0xF));
            base = (static_cast<uint64_t>(hi) << 32) | (lo & ~UINT32_C(0xF));
            size = ~mask + 1;
            return base != 0;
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
        VMM::UnmapPhysical(&m_mmioMap);
    }

    int BGAVideoDevice::Init() {
        return -EIO; // only valid for early boot
    }

    int BGAVideoDevice::Init(DeviceManager::DeviceInfo* info) {
        SetInfo(info);

        PCIItem* item = GetItem();
        if (item == nullptr)
            return -EIO;

        uint8_t headerType = 0xFF;
        if (!item->Read8(PCI_CONFIG_HEADERTYPE, &headerType) || (headerType & 0x7F) != 0)
            return -EIO;

        uint16_t command = 0;
        if (!item->Read16(PCI_CONFIG_COMMAND, &command))
            return -EIO;
        if ((command & 7) != 7) {
            command |= 7;
            if (!item->Write16(PCI_CONFIG_COMMAND, command))
                return -EIO;
        }

        // BAR0: VRAM
        uint64_t vramPhys = 0, barSize = 0;
        if (!ReadMemoryBAR(item, 0, vramPhys, barSize))
            return -EIO;

        // BAR2: MMIO registers
        uint64_t mmioPhys = 0, mmioSize = 0;
        if (ReadMemoryBAR(item, 2, mmioPhys, mmioSize) && mmioSize >= BGAMMIOSize) {
            void* mmio = VMM::MapPhysical(mmioPhys, BGAMMIOSize, VMM::CacheType::UNCACHABLE, &m_mmioMap);
            if (mmio != nullptr)
                m_mmio = static_cast<volatile uint8_t*>(mmio);
        }

        const uint16_t id = ReadRegister(BGAReg::ID);
        if ((id & BGAIDMask) != BGAID0) {
            printf("Video: BGA ID mismatch (0x%x)\n", id);
            return -ENOTSUP;
        }

        // Get maximums
        uint16_t enable = ReadRegister(BGAReg::ENABLE);
        WriteRegister(BGAReg::ENABLE, enable | BGAGetCaps);
        GetMode(m_maxWidth, m_maxHeight, m_maxBPP);
        WriteRegister(BGAReg::ENABLE, enable);

        const uint64_t vram64k = static_cast<uint64_t>(ReadRegister(BGAReg::VRAM64K)) * 65536;
        m_vramSize = vram64k != 0 ? MIN(vram64k, barSize) : barSize;
        if (vram64k != 0 && vram64k != barSize)
            printf("Video: BGA reports %lu bytes of VRAM but BAR0 is %lu, using %lu\n", vram64k, barSize, m_vramSize);
        m_vramPhys = vramPhys;

        // Current mode
        DispiState state;
        SaveState(state);

        uint64_t bytesPerPixel = 0;
        const bool usable = (state.enable & BGADisplayEnabled) != 0 && FormatForBPP(static_cast<uint8_t>(state.bpp), bytesPerPixel) != PixelFormat::UNKNOWN;
        if (!usable) { // disable or a format we can't draw, start from 1024x768x32
            uint64_t pitch = 0;
            int rc = SetMode(1024, 768, 32, 0, &pitch);
            if (rc < 0)
                return rc;
            SaveState(state);
        }

        FrameBuffer fb = {};
        fb.baseAddr = nullptr;
        fb.width = state.xres;
        fb.height = state.yres;
        fb.pixform = FormatForBPP(static_cast<uint8_t>(state.bpp), bytesPerPixel);
        if (fb.pixform == PixelFormat::UNKNOWN)
            return -ENOTSUP;
        fb.pitch = static_cast<uint64_t>(state.virtWidth) * bytesPerPixel;

        const uint64_t offset = static_cast<uint64_t>(state.yOffset) * fb.pitch + static_cast<uint64_t>(state.xOffset) * bytesPerPixel;

        BGADisplay* display = new BGADisplay(UINT64_MAX);
        if (display == nullptr)
            return -ENOMEM;

        int rc = display->Configure(fb, m_vramPhys, m_vramSize, offset);
        if (rc >= 0) {
            SetDisplay(display);
            display->LoadEDID();
            rc = display->Init();
        }
        if (rc >= 0)
            rc = display->MapAperture();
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

    int BGAVideoDevice::ProgramMode(FrameBuffer& geometry, uint64_t offset, bool testOnly) {
        const uint8_t bpp = BPPForFormat(geometry.pixform);
        if (bpp == 0 || bpp > m_maxBPP)
            return -ENOTSUP;
        if (geometry.width == 0 || geometry.height == 0 || geometry.width > m_maxWidth || geometry.height > m_maxHeight)
            return -ENOTSUP;
        if ((geometry.width & 7) != 0)
            return -EINVAL;

        const uint16_t w = static_cast<uint16_t>(geometry.width);
        const uint16_t h = static_cast<uint16_t>(geometry.height);
        uint64_t pitch = 0;

        if (testOnly) {
            DispiState target;
            int rc = ComputeMode(w, h, bpp, offset, target, pitch);
            if (rc < 0)
                return rc;
            geometry.pitch = pitch;
            return ESUCCESS;
        }

        DispiState old;
        SaveState(old);
        int rc = SetMode(w, h, bpp, offset, &pitch);
        if (rc == -EIO)
            WriteState(old);
        if (rc < 0)
            return rc;
        geometry.pitch = pitch;
        return ESUCCESS;
    }

    bool BGAVideoDevice::ReadEDIDBlock(size_t index, uint8_t* out) {
        const size_t offset = index * EDIDBlockSize;
        if (m_mmio == nullptr || offset + EDIDBlockSize > BGAMMIOEDIDSize)
            return false;
        for (size_t i = 0; i < EDIDBlockSize; i++)
            out[i] = m_mmio[offset + i];
        return true;
    }

    uint16_t BGAVideoDevice::ReadRegister(BGAReg reg) {
        if (m_mmio != nullptr)
            return volatile_addr_read16(m_mmio + BGAMMIODispiOffset + (static_cast<uint64_t>(reg) << 1));
#ifdef __x86_64__
        x86_64_outw(VBE_DISPI_IOPORT_INDEX, static_cast<uint16_t>(reg));
        return x86_64_inw(VBE_DISPI_IOPORT_DATA);
#else
        return 0xFFFF;
#endif
    }

    void BGAVideoDevice::WriteRegister(BGAReg reg, uint16_t value) {
        if (m_mmio != nullptr) {
            volatile_addr_write16(m_mmio + BGAMMIODispiOffset + (static_cast<uint64_t>(reg) << 1), value);
            return;
        }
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

    int BGAVideoDevice::ComputeMode(uint16_t w, uint16_t h, uint8_t bpp, uint64_t offset, DispiState& target, uint64_t& pitch) const {
        const uint64_t bytesPerPixel = bpp / 8;
        pitch = static_cast<uint64_t>(w) * bytesPerPixel;
        if (pitch == 0 || h == 0 || offset > m_vramSize || pitch > (m_vramSize - offset) / h)
            return -EINVAL;

        const uint64_t xBytes = offset % pitch;
        if (xBytes % bytesPerPixel != 0)
            return -EINVAL;
        const uint64_t yOffset = offset / pitch;

        const uint64_t virtHeight = MIN(m_vramSize / pitch, UINT64_C(0xFFFF));
        if (yOffset + h > virtHeight)
            return -EINVAL;

        target.enable = BGADisplayEnabled | BGALinearFBEnabled | BGANoClearMem;
        target.xres = w;
        target.yres = h;
        target.bpp = bpp;
        target.virtWidth = w;
        target.virtHeight = static_cast<uint16_t>(virtHeight);
        target.xOffset = static_cast<uint16_t>(xBytes / bytesPerPixel);
        target.yOffset = static_cast<uint16_t>(yOffset);
        return ESUCCESS;
    }

    int BGAVideoDevice::SetMode(uint16_t w, uint16_t h, uint8_t bpp, uint64_t offset, uint64_t* pitchOut) {
        DispiState target;
        uint64_t pitch = 0;
        int rc = ComputeMode(w, h, bpp, offset, target, pitch);
        if (rc < 0)
            return rc;

        DispiState current;
        SaveState(current);
        constexpr uint16_t active = BGADisplayEnabled | BGALinearFBEnabled;
        const bool sameMode = (current.enable & active) == active && current.xres == target.xres && current.yres == target.yres && current.bpp == target.bpp && current.virtWidth == target.virtWidth;
        if (sameMode) {
            WriteRegister(BGAReg::X_OFFSET, target.xOffset);
            WriteRegister(BGAReg::Y_OFFSET, target.yOffset);
        } else
            WriteState(target);

        if (!StateMatches(target))
            return -EIO; // the caller restores the previous state
        *pitchOut = pitch;
        return ESUCCESS;
    }

    void BGAVideoDevice::SaveState(DispiState& s) {
        s.enable = ReadRegister(BGAReg::ENABLE) & ~BGAGetCaps;
        s.xres = ReadRegister(BGAReg::XRES);
        s.yres = ReadRegister(BGAReg::YRES);
        s.bpp = ReadRegister(BGAReg::BPP);
        s.virtWidth = ReadRegister(BGAReg::VIRT_WIDTH);
        s.virtHeight = ReadRegister(BGAReg::VIRT_HEIGHT);
        s.xOffset = ReadRegister(BGAReg::X_OFFSET);
        s.yOffset = ReadRegister(BGAReg::Y_OFFSET);
    }

    void BGAVideoDevice::WriteState(const DispiState& s) {
        WriteRegister(BGAReg::ENABLE, BGADisplayDisabled);
        WriteRegister(BGAReg::BPP, s.bpp);
        WriteRegister(BGAReg::XRES, s.xres);
        WriteRegister(BGAReg::YRES, s.yres);
        WriteRegister(BGAReg::BANK, 0);
        WriteRegister(BGAReg::ENABLE, s.enable | BGANoClearMem);

        // Going from disabled to enabled resets these
        WriteRegister(BGAReg::VIRT_WIDTH, s.virtWidth);
        WriteRegister(BGAReg::VIRT_HEIGHT, s.virtHeight);
        WriteRegister(BGAReg::X_OFFSET, s.xOffset);
        WriteRegister(BGAReg::Y_OFFSET, s.yOffset);
    }

    bool BGAVideoDevice::StateMatches(const DispiState& s) {
        return ReadRegister(BGAReg::XRES) == s.xres && ReadRegister(BGAReg::YRES) == s.yres
            && ReadRegister(BGAReg::BPP) == s.bpp && ReadRegister(BGAReg::VIRT_WIDTH) == s.virtWidth
            && ReadRegister(BGAReg::X_OFFSET) == s.xOffset && ReadRegister(BGAReg::Y_OFFSET) == s.yOffset;
    }


    static const PCIDeviceID bgaIDTable[] = {
        {0x1234, 0x1111, 0x03, 0x00, INT_MAX},
        {0x1234, 0x1111, 0x03, 0x80, INT_MAX},
        {0, 0, 0, 0, 0}
    };

    static int BGAVideoDevProbe(PCIItem* item, PCIDevice** outDev) {
        BGAVideoDevice* dev = new BGAVideoDevice(item);
        *outDev = dev;

        printf("Video: Found Bochs Graphics Adaptor\n");

        return 0;
    }

    static const PCIDriver g_bgaDriver = {
        .name = "BGAVideoDevice",
        .idTable = bgaIDTable,
        .Probe = &BGAVideoDevProbe,
        .Remove = nullptr
    };

    REGISTER_PCI_DRIVER(g_bgaDriver);
}
