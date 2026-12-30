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

#include "FBDevice.hpp"

#include "../Display.hpp"
#include "../Formats.hpp"
#include "../VideoDevice.hpp"

#include "../../DeviceManager.hpp"

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <util.h>

#include <frostyos/video.h>

#include <FS/VFS.hpp>

#include <Graphics/Framebuffer.hpp>

#include <linux/fb.h>

#include <SystemCalls/SystemCall.hpp>

namespace Video {
    namespace {
        constexpr int FB_FORMAT_COUNT = 7;

        // clang-format off
        constexpr struct {
            uint32_t fmt;
            uint8_t bpp;
            fb_bitfield r, g, b, a;
        } g_fbFormatTable[FB_FORMAT_COUNT] = {
            {FOSV_FORMAT_RGB565,   16, {11, 5, 0}, { 5, 6, 0}, { 0, 5, 0}, { 0, 0, 0}},
            {FOSV_FORMAT_XRGB8888, 32, {16, 8, 0}, { 8, 8, 0}, { 0, 8, 0}, { 0, 0, 0}},
            {FOSV_FORMAT_ARGB8888, 32, {16, 8, 0}, { 8, 8, 0}, { 0, 8, 0}, {24, 8, 0}},
            {FOSV_FORMAT_BGRX8888, 32, { 8, 8, 0}, {16, 8, 0}, {24, 8, 0}, { 0, 0, 0}},
            {FOSV_FORMAT_BGRA8888, 32, { 8, 8, 0}, {16, 8, 0}, {24, 8, 0}, { 0, 8, 0}},
            {FOSV_FORMAT_RGBX8888, 32, {24, 8, 0}, {16, 8, 0}, { 8, 8, 0}, { 0, 0, 0}},
            {FOSV_FORMAT_RGBA8888, 32, {24, 8, 0}, {16, 8, 0}, { 8, 8, 0}, { 0, 8, 0}}
        };
        // clang-format on

        bool SameField(const fb_bitfield& a, const fb_bitfield& b) {
            return a.offset == b.offset && a.length == b.length;
        }

        uint32_t PickFormat(const fb_var_screeninfo& var, uint32_t current) {
            uint32_t byDepth = FOSV_FORMAT_INVALID;
            uint32_t byFields = FOSV_FORMAT_INVALID;
            for (const auto& e : g_fbFormatTable) {
                if (e.bpp != var.bits_per_pixel)
                    continue;
                if (byDepth == FOSV_FORMAT_INVALID || e.fmt == current)
                    byDepth = e.fmt;
                if (!SameField(e.r, var.red) || !SameField(e.g, var.green) || !SameField(e.b, var.blue))
                    continue;
                if (byFields == FOSV_FORMAT_INVALID || e.fmt == current)
                    byFields = e.fmt;
            }
            return byFields != FOSV_FORMAT_INVALID ? byFields : byDepth;
        }

        int LookupFormat(uint32_t fmt, uint32_t* bpp, fb_bitfield* r, fb_bitfield* g, fb_bitfield* b, fb_bitfield* a) {
            for (auto& e : g_fbFormatTable) {
                if (e.fmt == fmt) {
                    *bpp = e.bpp;
                    *r = e.r;
                    *g = e.g;
                    *b = e.b;
                    *a = e.a;
                    return 0;
                }
            }
            return EINVAL;
        }

        int BuildVar(fb_var_screeninfo& var, const ModeRequest& mode, uint64_t apertureSize) {
            const FOSV_ScanoutLayout& layout = mode.layout;
            const FOSV_ModeTiming& t = mode.timing;
            const uint32_t bytes = FormatBytesPerPixel(layout.format);
            if (bytes == 0 || layout.pitch == 0 || t.clockKHz == 0)
                return EINVAL;

            memset(&var, 0, sizeof(fb_var_screeninfo));
            int rc = LookupFormat(layout.format, &var.bits_per_pixel, &var.red, &var.green, &var.blue, &var.transp);
            if (rc != 0)
                return rc;

            var.xres = layout.width;
            var.yres = layout.height;
            var.xres_virtual = layout.pitch / bytes;
            var.yres_virtual = static_cast<uint32_t>(apertureSize / layout.pitch);
            var.xoffset = static_cast<uint32_t>(layout.offset % layout.pitch / bytes);
            var.yoffset = static_cast<uint32_t>(layout.offset / layout.pitch);

            var.pixclock = 1'000'000'000 / t.clockKHz; // picoseconds
            var.left_margin = t.htotal - t.hsyncEnd;
            var.right_margin = t.hsyncStart - t.hdisplay;
            var.hsync_len = t.hsyncEnd - t.hsyncStart;
            var.upper_margin = t.vtotal - t.vsyncEnd;
            var.lower_margin = t.vsyncStart - t.vdisplay;
            var.vsync_len = t.vsyncEnd - t.vsyncStart;
            if ((t.flags & FOSV_MODE_PHSYNC) != 0)
                var.sync |= FB_SYNC_HOR_HIGH_ACT;
            if ((t.flags & FOSV_MODE_PVSYNC) != 0)
                var.sync |= FB_SYNC_VERT_HIGH_ACT;
            var.vmode = (t.flags & FOSV_MODE_INTERLACED) != 0 ? FB_VMODE_INTERLACED : FB_VMODE_NONINTERLACED;
            return 0;
        }

        bool PanOffset(const fb_var_screeninfo& var, const FOSV_ScanoutLayout& layout, uint64_t* offset) {
            const uint32_t bytes = FormatBytesPerPixel(layout.format);
            if (bytes == 0 || static_cast<uint64_t>(var.xoffset) + layout.width > layout.pitch / bytes)
                return false;
            *offset = static_cast<uint64_t>(var.yoffset) * layout.pitch + static_cast<uint64_t>(var.xoffset) * bytes;
            return true;
        }

        int FBError(int rc) { // fbdev programs expect EINVAL for an unusable mode
            return (rc == -ENOTSUP || rc == -ENOSPC) ? EINVAL : -rc;
        }
    }

    FBDevice::FBDevice(Display* display, uint32_t index) : m_info(nullptr), m_display(display), m_index(index) {
    }

    FBDevice::~FBDevice() {
    }

    int FBDevice::Init(DeviceManager::DeviceInfo* info) {
        m_info = info;

        if (g_DeviceManager == nullptr)
            return -EIO;

        DeviceManager::CreateParams params{};
        params.info = m_info;
        char name[64];
        snprintf(name, sizeof(name), "fb%u", m_index);
        params.name = name;
        params.type = FS::VType::CHR;
        params.mode = 0660;
        return g_DeviceManager->CreateRootItem(params);
    }

    int FBDevice::Open(int flags, const Credential& cred) {
        return m_display == nullptr ? -ENODEV : 0;
    }

    int FBDevice::Close(int flags, const Credential& cred) {
        return 0;
    }

    int FBDevice::Read(void* out, size_t size, int flags, uint64_t offset, size_t* bytesRead, const Credential& cred) {
        return -EINVAL;
    }

    int FBDevice::Write(const void* in, size_t size, int flags, uint64_t offset, size_t* bytesWritten, const Credential& cred) {
        return -EINVAL;
    }

    int FBDevice::Mmap(uint64_t offset, size_t size, VMM::MemoryObject** obj, const Credential& cred) {
        if (m_display == nullptr)
            return -ENODEV;
        return m_display->MmapFBDev(offset, size, obj);
    }

    int FBDevice::Ioctl(size_t op, void* arg, int* result, Process* proc, const Credential& cred) {
        if (m_display == nullptr)
            return ENODEV;
        switch (op) {
        case FBIOGET_VSCREENINFO: {
            ModeRequest mode;
            m_display->GetMode(&mode);
            fb_var_screeninfo var;
            int rc = BuildVar(var, mode, m_display->GetFramebufferSize());
            if (rc != 0)
                return rc;
            return UserWrite(arg, &var, sizeof(fb_var_screeninfo), proc) ? 0 : EFAULT;
        }
        case FBIOPUT_VSCREENINFO: {
            fb_var_screeninfo var;
            if (!UserRead(arg, &var, sizeof(fb_var_screeninfo), proc))
                return EFAULT;

            ModeRequest mode;
            m_display->GetMode(&mode);
            const uint32_t format = PickFormat(var, mode.layout.format);
            if (format == FOSV_FORMAT_INVALID)
                return EINVAL;
            const bool testOnly = (var.activate & FB_ACTIVATE_MASK) == FB_ACTIVATE_TEST;

            int rc = m_display->SetModeFromKernel(var.xres, var.yres, format, 0, true, &mode);
            uint64_t offset = 0;
            if (rc >= 0 && !PanOffset(var, mode.layout, &offset))
                rc = -EINVAL;
            if (rc >= 0)
                rc = m_display->SetModeFromKernel(var.xres, var.yres, format, offset, testOnly, &mode);
            if (rc < 0)
                return FBError(rc);

            rc = BuildVar(var, mode, m_display->GetFramebufferSize());
            if (rc != 0)
                return rc;
            return UserWrite(arg, &var, sizeof(var), proc) ? 0 : EFAULT;
        }
        case FBIOGET_FSCREENINFO: {
            ModeRequest mode;
            m_display->GetMode(&mode);
            fb_fix_screeninfo fix;
            memset(&fix, 0, sizeof(fb_fix_screeninfo));
            strncpy(fix.id, "fosfb", sizeof(fix.id) / sizeof(char));
            fix.smem_len = static_cast<uint32_t>(m_display->GetFramebufferSize());
            fix.type = FB_TYPE_PACKED_PIXELS;
            fix.visual = FB_VISUAL_TRUECOLOR;
            fix.ypanstep = (m_display->GetCaps() & FOSV_DCAP_MODESET) != 0 ? 1 : 0;
            fix.line_length = mode.layout.pitch;
            fix.accel = FB_ACCEL_NONE;
            return UserWrite(arg, &fix, sizeof(fb_fix_screeninfo), proc) ? 0 : EFAULT;
        }
        case FBIOPAN_DISPLAY: {
            fb_var_screeninfo var;
            if (!UserRead(arg, &var, sizeof(var), proc))
                return EFAULT;
            ModeRequest mode;
            m_display->GetMode(&mode);
            uint64_t offset = 0;
            if (!PanOffset(var, mode.layout, &offset))
                return EINVAL;
            int rc = m_display->SetModeFromKernel(mode.layout.width, mode.layout.height, mode.layout.format, offset, false);
            return rc < 0 ? FBError(rc) : 0;
        }
        case FBIOBLANK:
            return 0;
        case FBIOGETCMAP:
        case FBIOPUTCMAP:
            return EINVAL;
        case FBIO_WAITFORVSYNC:
            return ENOTSUP;
        default:
            return ENOTTY;
        }
    }

    namespace {
        uint32_t g_nextFBDevID = 0;
    }

    int FBDev_Register(Display* display, bool devMGRLocked) {
        if (display == nullptr || g_DeviceManager == nullptr)
            return -ENODEV;
        if ((display->GetCaps() & FOSV_DCAP_LINEAR_FB) == 0)
            return 0;

        FBDevice* dev = new FBDevice(display, __atomic_fetch_add(&g_nextFBDevID, 1, __ATOMIC_RELAXED));
        if (dev == nullptr)
            return -ENOMEM;

        DeviceManager::DeviceInfo* info = nullptr;
        int rc = devMGRLocked ? g_DeviceManager->AddDeviceLocked(dev, &info) : g_DeviceManager->AddDevice(dev, &info);
        if (rc < 0) {
            delete dev;
            return rc;
        }

        return dev->Init(info); // TODO: remove and delete device once DeviceManager supports removal on failure
    }

}