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

#ifndef _HAL_VIDEO_FBDEVICE_HPP
#define _HAL_VIDEO_FBDEVICE_HPP

#include <atomic>
#include <stddef.h>
#include <stdint.h>

#include "../../Device.hpp"

namespace Video {
    class Display;

    class FBDevice : public Device {
    public:
        FBDevice(Display* display, uint32_t index);
        ~FBDevice() override;

        int Init(DeviceManager::DeviceInfo* info) override;

        int Open(int flags, const Credential& cred) override;
        int Close(int flags, const Credential& cred) override;
        int Read(void* out, size_t size, int flags, uint64_t offset, size_t* bytesRead, const Credential& cred) override;
        int Write(const void* in, size_t size, int flags, uint64_t offset, size_t* bytesWritten, const Credential& cred) override;
        int Mmap(uint64_t offset, size_t size, VMM::MemoryObject** obj, const Credential& cred) override;
        int Munmap() override;
        int Ioctl(size_t op, void* arg, int* result, Process* proc, const Credential& cred) override;

    private:
        DeviceManager::DeviceInfo* m_info;
        Display* m_display;
        uint32_t m_index;
        std::atomic<uint32_t> m_openCount;
    };

    int FBDev_Register(Display* display, bool devMGRLocked);
}

#endif /* _HAL_VIDEO_FBDEVICE_HPP */