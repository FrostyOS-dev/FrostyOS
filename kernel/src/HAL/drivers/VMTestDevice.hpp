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

#ifndef _HAL_VMTEST_DEVICE_HPP
#define _HAL_VMTEST_DEVICE_HPP

#include <stdint.h>

#include <frostyos/asm/vmtest.h>

#include "Device.hpp"

class VMTestDevice final : public Device {
public:
    VMTestDevice() = default;
    ~VMTestDevice() override = default;

    static void Create();

    int Init(DeviceManager::DeviceInfo* info) override;

    int Open(int flags, const Credential& cred) override { return 0; }
    int Close(int flags, const Credential& cred) override { return 0; }

    int OpenFile(int flags, const Credential& cred, void** priv) override;
    int CloseFile(void* priv, int flags, const Credential& cred) override;
    int ReadFile(void* priv, void* out, size_t size, int flags, uint64_t offset, size_t* bytesRead, const Credential& cred) override;
    int WriteFile(void* priv, const void* in, size_t size, int flags, uint64_t offset, size_t* bytesWritten, const Credential& cred) override;
    int IoctlFile(void* priv, size_t op, void* arg, int* result, Process* proc, const Credential& cred) override;

    static constexpr uint64_t BALLOON_FLOOR_PAGES = 4096;

private:
    struct Balloon {
        Mutex lock;
        uint64_t head;
        uint64_t count;
    };

    static uint64_t Inflate(Balloon* b, uint64_t pages);
    static uint64_t Deflate(Balloon* b, uint64_t pages);
    static void FillStats(VMTStats* out);

    DeviceManager::DeviceInfo* m_info = nullptr;
};

#endif /* _HAL_VMTEST_DEVICE_HPP */