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

#include "FrostyOSVideoBackend.hpp"

#include <algorithm>
#include <dirent.h>
#include <fcntl.h>
#include <memory>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <unistd.h>
#include <utility>

#include <frostyos/video.h>

#include <sys/ioctl.h>
#include <sys/mman.h>

#include <PixelFormat.hpp>

namespace WM {
    static PixelFormat ConvertFormat(uint32_t f) {
        switch (f) {
        case FOSV_FORMAT_RGB565:
            return PixelFormat::RGB565;
        case FOSV_FORMAT_XRGB8888:
            return PixelFormat::XRGB8888;
        case FOSV_FORMAT_ARGB8888:
            return PixelFormat::ARGB8888;
        case FOSV_FORMAT_BGRX8888:
            return PixelFormat::BGRX8888;
        case FOSV_FORMAT_BGRA8888:
            return PixelFormat::BGRA8888;
        case FOSV_FORMAT_RGBX8888:
            return PixelFormat::RGBX8888;
        case FOSV_FORMAT_RGBA8888:
            return PixelFormat::RGBA8888;
        default:
            return PixelFormat::Unknown;
        }
    }

    static int FormatCost(PixelFormat f) { // lower is better
        switch (f) {
        case PixelFormat::XRGB8888:
        case PixelFormat::ARGB8888:
            return 0; // no conversion required
        case PixelFormat::RGB565:
            return 2; // loss of colour depth
        default:
            return 1; // same colour depth, just different order
        }
    }

    static uint32_t ToHz(uint64_t milliHz) {
        return (uint32_t)((milliHz + 500) / 1000);
    }

    template <typename T>
    static bool ReadArray(int fd, unsigned long request, std::vector<T>& out, uint64_t& generation) {
        out.clear();
        for (int attempt = 0; attempt < 5; attempt++) {
            FOSV_ArrayArg arg = {};
            arg.count = (_u32)out.size();
            arg.ptr = (_u64)(uintptr_t)(out.empty() ? nullptr : out.data());
            if (ioctl(fd, request, &arg) != 0)
                return false;
            bool complete = arg.count <= out.size();
            out.resize(arg.count);
            if (complete) {
                generation = arg.generation;
                return true;
            }
        }
        return false;
    }

    class FrostyOSCard {
    public:
        static std::shared_ptr<FrostyOSCard> Open(const std::string& path, const std::string& name) {
            // CLOEXEC is important here, mastership could be kept alive after we are gone
            int fd = open(path.c_str(), O_RDWR | O_CLOEXEC);
            if (fd < 0) {
                fprintf(stderr, "WindowManager: cannot open %s: %s\n", path.c_str(), strerror(errno));
                return nullptr;
            }
            std::shared_ptr<FrostyOSCard> card(new FrostyOSCard(fd, name));

            FOSV_CardInfo info = {};
            if (ioctl(fd, FOSV_CARD_GET_INFO, &info) != 0) {
                fprintf(stderr, "WindowManager: %s: cannot get card info: %s\n", name.c_str(), strerror(errno));
                return nullptr;
            }
            if (info.abiVersion != FOSV_ABI_VERSION) {
                fprintf(stderr, "WindowManager: %s: display ABI version %u, but built for %u\n", name.c_str(), (unsigned int)info.abiVersion, (unsigned int)FOSV_ABI_VERSION);
                return nullptr;
            }
            for (size_t i = 0; i < sizeof(info.displayMask) * 8; i++) {
                if (((uint64_t)info.displayMask >> i & 1) != 0)
                    card->m_displays.push_back((int)i);
            }
            return card;
        }

        ~FrostyOSCard() {
            close(m_fd);
        }

        FrostyOSCard(const FrostyOSCard&) = delete;
        FrostyOSCard& operator=(const FrostyOSCard&) = delete;

        const std::string& Name() const { return m_name; }
        const std::vector<int>& Displays() const { return m_displays; }

        bool BecomeMaster() {
            if (ioctl(m_fd, FOSV_CARD_SET_MASTER, nullptr) == 0)
                return true;
            fprintf(stderr, "WindowManager: %s: cannot take the screen: %s\n", m_name.c_str(), errno == EBUSY ? "another program is using it" : strerror(errno));
            return false;
        }

        bool Grant(int displayFD) {
            FOSV_GrantArg arg = {};
            arg.fd = (_u32)displayFD;
            return ioctl(m_fd, FOSV_CARD_GRANT_DISPLAY, &arg) == 0;
        }

    private:
        FrostyOSCard(int fd, const std::string& name) : m_fd(fd), m_name(name) {}

        int m_fd;
        std::string m_name;
        std::vector<int> m_displays;
    };

    class FrostyOSDisplay final : public LinearFBDisplay {
    public:
        static std::unique_ptr<FrostyOSDisplay> Open(std::shared_ptr<FrostyOSCard> card, const std::string& path, const std::string& name) {
            int fd = open(path.c_str(), O_RDWR | O_CLOEXEC);
            if (fd < 0) {
                fprintf(stderr, "WindowManager: cannot open %s: %s\n", path.c_str(), strerror(errno));
                return nullptr;
            }
            std::unique_ptr<FrostyOSDisplay> d(new FrostyOSDisplay(std::move(card), fd, name));

            FOSV_DisplayInfo info = {};
            if (ioctl(fd, FOSV_GET_DISPLAY_INFO, &info) != 0) {
                fprintf(stderr, "WindowManager: %s: cannot get display info: %s\n", name.c_str(), strerror(errno));
                return nullptr;
            }
            if ((info.state & FOSV_DSTATE_CONNECTED) == 0) {
                fprintf(stderr, "WindowManager: %s has no monitor connected, skipping\n", name.c_str());
                return nullptr;
            }
            if ((info.caps & FOSV_DCAP_LINEAR_FB) == 0) {
                fprintf(stderr, "WindowManager: %s has no linear framebuffer, skipping\n", name.c_str());
                return nullptr;
            }
            d->m_canSetMode = (info.caps & FOSV_DCAP_MODESET) != 0;
            d->m_accurateTiming = (info.caps & FOSV_DCAP_ACCURATE_TIME) != 0;
            return d;
        }

        ~FrostyOSDisplay() override {
            DetachFramebuffer();
            if (m_aperture != nullptr)
                munmap(m_aperture, m_apertureSize);
            close(m_fd);
        }

        bool Activate() {
            if (!m_card->Grant(m_fd)) {
                fprintf(stderr, "WindowManager: %s: cannot get access: %s\n", m_name.c_str(), strerror(errno));
                return false;
            }

            FOSV_DisplayInfo info = {};
            if (ioctl(m_fd, FOSV_GET_DISPLAY_INFO, &info) != 0) {
                fprintf(stderr, "WindowManager: %s: cannot get display info: %s\n", m_name.c_str(), strerror(errno));
                return false;
            }
            if (m_canSetMode && !ReadModes()) {
                fprintf(stderr, "WindowManager: %s: cannot read the mode list, keeping current mode\n", m_name.c_str());
                m_canSetMode = false;
            }

            void* p = mmap(nullptr, info.apertureSize, PROT_READ | PROT_WRITE, MAP_SHARED, m_fd, 0);
            if (p == MAP_FAILED) {
                fprintf(stderr, "WindowManager: %s: cannot map the framebuffer: %s\n", m_name.c_str(), strerror(errno));
                return false;
            }
            m_aperture = static_cast<uint8_t*>(p);
            m_apertureSize = info.apertureSize;

            if (Attach(info.currentMode, info.currentLayout))
                return true;
            if (SetMode(0)) // preferred mode
                return true;
            fprintf(stderr, "WindowManager: %s has no usable mode\n", m_name.c_str());
            return false;
        }

        const std::string& Name() const override { return m_name; }
        bool CanSetMode() const override { return m_canSetMode; }
        const std::vector<VideoModeInfo>& Modes() const override { return m_modes; }
        bool HasAccurateTiming() const override { return m_accurateTiming; }

        bool SetMode(size_t index) override {
            if (!m_canSetMode || index >= m_timings.size())
                return false;
            const FOSV_ModeTiming wanted = m_timings[index];

            for (int attempt = 0; attempt < 5; attempt++) {
                int error = ENOTSUP;
                for (const FOSV_FormatEntry& format : m_formats) {
                    error = TrySetMode(index, format);
                    if (error != ENOSPC && error != ENOTSUP)
                        break;
                }
                if (error == 0) {
                    Clear();
                    return true;
                }
                if (error != ESTALE) {
                    fprintf(stderr, "WindowManager: %s: cannot set mode %ux%u: %s\n", m_name.c_str(), (unsigned int)wanted.hdisplay, (unsigned int)wanted.vdisplay, strerror(errno));
                    return false;
                }
                if (!ReadModes() || !FindTiming(wanted, index)) {
                    fprintf(stderr, "WindowManager: %s: mode %ux%u is no longer available\n", m_name.c_str(), (unsigned int)wanted.hdisplay, (unsigned int)wanted.vdisplay);
                    return false;
                }
            }
            return false;
        }

    private:
        FrostyOSDisplay(std::shared_ptr<FrostyOSCard> card, int fd, const std::string& name) : m_card(std::move(card)), m_fd(fd), m_name(name) {}

        int TrySetMode(size_t index, const FOSV_FormatEntry& format) {
            FOSV_SetModeArg arg = {};
            arg.generation = m_generation;
            arg.modeIndex = (_u32)index;
            arg.format = format.format;
            arg.modifier = format.modifier;
            if (ioctl(m_fd, FOSV_SET_MODE, &arg) != 0)
                return errno;
            return Attach(arg.timing, arg.layout) ? 0 : ENOTSUP;
        }

        bool Attach(const FOSV_ModeTiming& timing, const FOSV_ScanoutLayout& layout) {
            VideoMode mode;
            mode.width = layout.width;
            mode.height = layout.height;
            mode.pitch = layout.pitch;
            mode.refreshRate = ToHz(timing.refreshMilliHz);
            mode.format = layout.modifier == FOSV_MOD_LINEAR ? ConvertFormat(layout.format) : PixelFormat::Unknown;
            if (layout.offset > m_apertureSize) {
                DetachFramebuffer();
                return false;
            }
            return AttachFramebuffer(m_aperture + layout.offset, m_apertureSize - layout.offset, mode);
        }

        bool ReadModes() {
            uint64_t formatGeneration;
            if (!ReadArray(m_fd, FOSV_GET_FORMATS, m_formats, formatGeneration) || !ReadArray(m_fd, FOSV_GET_MODES, m_timings, m_generation))
                return false;

            std::erase_if(m_formats, [](const FOSV_FormatEntry& f) {
                return f.modifier != FOSV_MOD_LINEAR || ConvertFormat(f.format) == PixelFormat::Unknown;
            });
            std::stable_sort(m_formats.begin(), m_formats.end(), [](const FOSV_FormatEntry& a, const FOSV_FormatEntry& b) {
                return FormatCost(ConvertFormat(a.format)) < FormatCost(ConvertFormat(b.format));
            });

            m_modes.clear();
            for (const FOSV_ModeTiming& t : m_timings)
                m_modes.push_back({(uint32_t)t.hdisplay, (uint32_t)t.vdisplay, ToHz(t.refreshMilliHz)});
            return true;
        }

        bool FindTiming(const FOSV_ModeTiming& wanted, size_t& index) const {
            for (size_t i = 0; i < m_timings.size(); i++) {
                const FOSV_ModeTiming& t = m_timings[i];
                if (t.hdisplay == wanted.hdisplay && t.vdisplay == wanted.vdisplay && t.refreshMilliHz == wanted.refreshMilliHz) {
                    index = i;
                    return true;
                }
            }
            return false;
        }
        
        std::shared_ptr<FrostyOSCard> m_card;
        int m_fd;
        std::string m_name;
        uint8_t* m_aperture = nullptr;
        size_t m_apertureSize = 0;
        bool m_canSetMode = false;
        bool m_accurateTiming = false;

        std::vector<FOSV_ModeTiming> m_timings;
        std::vector<VideoModeInfo> m_modes;
        std::vector<FOSV_FormatEntry> m_formats; // best first
        uint64_t m_generation = 0;
    };

    static bool ParseIndex(const char* name, const char* prefix, int& out) {
        size_t n = strlen(prefix);
        if (strncmp(name, prefix, n) != 0 || name[n] == 0)
            return false;
        char* end;
        long v = strtol(name + n, &end, 10);
        if (*end != 0 || v < 0)
            return false;
        out = (int)v;
        return true;
    }

    static std::vector<int> ListIndices(const char* dir, const char* prefix) {
        std::vector<int> out;
        DIR* d = opendir(dir);
        if (d == nullptr)
            return out;
        while (dirent* e = readdir(d)) {
            int idx;
            if (ParseIndex(e->d_name, prefix, idx))
                out.push_back(idx);
        }
        closedir(d);
        std::sort(out.begin(), out.end());
        return out;
    }

    bool FrostyOSVideoBackend::Initialise() {
        for (int gpu : ListIndices("/dev", "gpu")) {
            const std::string gpuName = "gpu" + std::to_string(gpu);
            std::string gpuDir = "/dev/" + gpuName;

            std::shared_ptr<FrostyOSCard> card = FrostyOSCard::Open(gpuDir + "/card", gpuName);
            if (card == nullptr)
                continue;

            std::vector<std::unique_ptr<FrostyOSDisplay>> found;
            for (int i : card->Displays()) {
                const std::string node = "/display" + std::to_string(i);
                if (auto d = FrostyOSDisplay::Open(card, gpuDir + node, gpuName + node))
                    found.push_back(std::move(d));
            }
            if (found.empty() || !card->BecomeMaster())
                continue;

            for (auto& d : found) {
                if (d->Activate())
                    m_displays.push_back(std::move(d));
            }
        }
        return !m_displays.empty();
    }
}