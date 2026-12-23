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
#include "../VideoDevice.hpp"

#include "../FBVideo/FBDisplay.hpp"

#include "../../DeviceManager.hpp"

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <util.h>

#include <frostyos/asm/video.h>

#include <fs/VFS.hpp>

#include <Graphics/Framebuffer.hpp>

#include <linux/fb.h>

#include <SystemCalls/SystemCall.hpp>

namespace Video {
    namespace {
        constexpr int FB_FORMAT_COUNT = 7;

        constexpr struct {
            uint32_t fmt;
            uint8_t bpp;
            fb_bitfield r, g, b, a;
        } g_FBFormatTable[FB_FORMAT_COUNT] = {
            {FOSV_PIXFORM_RGB565,   16, {11, 5, 0}, { 5, 6, 0}, { 0, 5, 0}, { 0, 0, 0}},
            {FOSV_PIXFORM_XRGB8888, 32, {16, 8, 0}, { 8, 8, 0}, { 0, 8, 0}, { 0, 0, 0}},
            {FOSV_PIXFORM_ARGB8888, 32, {16, 8, 0}, { 8, 8, 0}, { 0, 8, 0}, {24, 8, 0}},
            {FOSV_PIXFORM_BGRX8888, 32, { 8, 8, 0}, {16, 8, 0}, {24, 8, 0}, { 0, 0, 0}},
            {FOSV_PIXFORM_BGRA8888, 32, { 8, 8, 0}, {16, 8, 0}, {24, 8, 0}, { 0, 8, 0}},
            {FOSV_PIXFORM_RGBX8888, 32, {24, 8, 0}, {16, 8, 0}, { 8, 8, 0}, { 0, 0, 0}},
            {FOSV_PIXFORM_RGBA8888, 32, {24, 8, 0}, {16, 8, 0}, { 8, 8, 0}, { 0, 8, 0}},

        };

        int LookupFormat(uint32_t fmt, uint32_t* bpp, fb_bitfield* r, fb_bitfield* g, fb_bitfield* b, fb_bitfield* a) {
            for (auto& e : g_FBFormatTable) {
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

        int FindFormat(const fb_var_screeninfo& req, uint32_t* fmt) {
            for (auto& e : g_FBFormatTable) {
                if (e.bpp != req.bits_per_pixel)
                    continue;
                if (req.red.length != 0 && (e.r.offset != req.red.offset || e.g.offset != req.green.offset || e.b.offset != req.blue.offset))
                    continue;
                *fmt = e.fmt;
                return 0;
            }
            return EINVAL;
        }

        FOSV_VideoMode ModeFromFB(const FrameBuffer& fb) {
            FrameBuffer copy = fb;
            FOSV_VideoMode mode = {};
            mode.width = fb.width;
            mode.height = fb.height;
            mode.pitch = fb.pitch;
            mode.refreshRate = VIDEO_DEFAULT_REFRESH_RATE;
            mode.pixelClock = VIDEO_DEFAULT_REFRESH_RATE * fb.width * fb.height;
            mode.pixelFormat = PixelFormatFromFB(&copy);
            return mode;
        }

        int BuildVar(fb_var_screeninfo& info, const FOSV_VideoMode& mode, uint64_t offset, uint64_t aperatureSize) {
            memset(&info, 0, sizeof(fb_var_screeninfo));
            int rc = LookupFormat(mode.pixelFormat, &info.bits_per_pixel, &info.red, &info.green, &info.blue, &info.transp);
            if (rc != 0)
                return rc;
            const uint32_t bytesPerPixel = info.bits_per_pixel / 8;
            if (mode.pitch == 0 || bytesPerPixel == 0)
                return EINVAL;

            info.xres = mode.width;
            info.yres = mode.height;
            info.xres_virtual = mode.pitch / bytesPerPixel;
            info.yres_virtual = static_cast<uint32_t>(MIN(aperatureSize / mode.pitch, UINT64_C(0xFFFFFFFF)));
            info.xoffset = static_cast<uint32_t>((offset % mode.pitch) / bytesPerPixel);
            info.yoffset = static_cast<uint32_t>(offset / mode.pitch);
            info.vmode = FB_VMODE_NONINTERLACED;
            info.pixclock = static_cast<uint32_t>(UINT64_C(1'000'000'000'000) / (mode.pixelClock <= 250 ? 250 : mode.pixelClock));
            return 0;
        }
    }

    FBDevice::FBDevice(Display* display, uint32_t index) : m_info(nullptr), m_display(display), m_fb(display != nullptr ? display->AsFBDisplay() : nullptr), m_index(index) {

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
        return g_DeviceManager->CreateRootItem(params);
    }

    int FBDevice::Open(int flags, const Credential& cred) {
        if (m_fb == nullptr)
            return -ENODEV;
        int rc = m_fb->Open(flags);
        if (rc < 0)
            return rc;
        rc = m_fb->ClaimScanout();
        if (rc < 0) {
            m_fb->Close(flags);
            return rc;
        }
        return 0;
    }

    int FBDevice::Close(int flags, const Credential& cred) {
        if (m_fb == nullptr)
            return 0;
        m_fb->ReleaseScanout();
        return m_fb->Close(flags);
    }

    #define FBOP_WRAPPER(name, ...) return m_display == nullptr ? -ENODEV : m_display->name(__VA_ARGS__);

    int FBDevice::Read(void* out, size_t size, int flags, uint64_t offset, size_t* bytesRead, const Credential& cred) {
        FBOP_WRAPPER(Read, out, size, flags, offset, bytesRead);
    }

    int FBDevice::Write(const void* in, size_t size, int flags, uint64_t offset, size_t* bytesWritten, const Credential& cred) {
        FBOP_WRAPPER(Write, in, size, flags, offset, bytesWritten);
    }

    int FBDevice::Mmap(uint64_t offset, size_t size, VMM::MemoryObject** obj, const Credential& cred) {
        FBOP_WRAPPER(Mmap, offset, size, obj);
    }

    int FBDevice::Munmap() {
        FBOP_WRAPPER(Munmap);
    }

    int FBDevice::Ioctl(size_t op, void* arg, int* result, Process* proc, const Credential& cred) {
        if (m_display == nullptr)
            return ENODEV;
        switch (op) {
        case FBIOGET_VSCREENINFO: {
            FOSV_VideoMode mode;
            ScanoutView view;
            m_fb->GetModeSnapshot(&mode, &view);
            fb_var_screeninfo info;
            int rc = BuildVar(info, mode, view.offset, view.aperatureSize);
            if (rc != 0)
                return rc;
            if (!UserWrite(arg, &info, sizeof(fb_var_screeninfo), proc))
                return EFAULT;
            return 0;
        }
        case FBIOPUT_VSCREENINFO: {
            fb_var_screeninfo req, cur;
            if (!UserRead(arg, &req, sizeof(fb_var_screeninfo), proc))
                return EFAULT;

            FOSV_VideoMode mode;
            ScanoutView view;
            m_fb->GetModeSnapshot(&mode, &view);
            int rc = BuildVar(cur, mode, view.offset, view.aperatureSize);
            if (rc != 0)
                return rc;

            if (req.xres == cur.xres && req.yres == cur.yres && req.bits_per_pixel == cur.bits_per_pixel
                && req.xoffset == cur.xoffset && req.yoffset == cur.yoffset) {
                cur.activate = req.activate;
                if (!UserWrite(arg, &cur, sizeof(cur), proc))
                    return EFAULT;
                return 0;
            }

            if (req.xoffset != 0 || req.yoffset != 0)
                return EINVAL;

            uint32_t fmt = 0;
            if (FindFormat(req, &fmt) != 0)
                return EINVAL;

            FrameBuffer geometry = {};
            geometry.width = req.xres;
            geometry.height = req.yres;
            geometry.pixform = PixelFormatFromFOSV(fmt);

            const bool test = (req.activate & FB_ACTIVATE_MASK) == FB_ACTIVATE_MASK;
            FrameBuffer applied = {};
            rc = m_fb->SetScanout(geometry, 0, test, &applied);
            if (rc < 0)
                return -rc; // SetScanout is negative

            fb_var_screeninfo out;
            rc = BuildVar(out, ModeFromFB(applied), 0, view.aperatureSize);
            if (rc != 0)
                return rc;
            out.activate = req.activate;
            if (!UserWrite(arg, &out, sizeof(out), proc))
                return EFAULT;
            return 0;
        }
        case FBIOGET_FSCREENINFO: {
            FOSV_VideoMode mode;
            ScanoutView view;
            m_fb->GetModeSnapshot(&mode, &view);
            fb_fix_screeninfo info;
            memset(&info, 0, sizeof(fb_fix_screeninfo));
            strncpy(info.id, "fosfb", sizeof(info.id) / sizeof(char));
            info.smem_len = static_cast<uint32_t>(MIN(view.aperatureSize, UINT64_C(0xFFFFFFFF)));
            info.type = FB_TYPE_PACKED_PIXELS;
            info.visual = FB_VISUAL_TRUECOLOR;
            info.line_length = mode.pitch;
            info.accel = FB_ACCEL_NONE;
            if (!UserWrite(arg, &info, sizeof(fb_fix_screeninfo), proc))
                return EFAULT;
            return 0;
        }
        case FBIOPAN_DISPLAY: {
            fb_var_screeninfo req, cur;
            if (!UserRead(arg, &req, sizeof(req), proc))
                return EFAULT;
            FOSV_VideoMode mode;
            ScanoutView view;
            m_fb->GetModeSnapshot(&mode, &view);
            int rc = BuildVar(cur, mode, view.offset, view.aperatureSize);
            if (rc != 0)
                return rc;
            return (req.xoffset == cur.xoffset && req.yoffset == cur.yoffset) ? 0 : EINVAL;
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
        if ((display->GetInfo().cap & FOSV_DCAP_LINEAR_FB) == 0)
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