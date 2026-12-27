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

#include "Display.hpp"
#include "VideoDevice.hpp"
#include "VideoFS.hpp"

#include <errno.h>
#include <stddef.h>
#include <stdint.h>

#include <fs/DevTempFS/DevTempFS.hpp>

#include <Memory/VMM.hpp>

#include <Scheduling/Process.hpp>

namespace Video {
    DisplayVNode::DisplayVNode(FS::VFS* vfs, Display* display) : FS::DevTempFSVNode(vfs, nullptr), m_display(display) {

    }

    DisplayVNode::~DisplayVNode() {

    }

    int DisplayVNode::Open(int flags, const Credential& cred) {
        return 0;
    }

    int DisplayVNode::Close(int flags, const Credential& cred) {
        return 0;
    }

    int DisplayVNode::Read(void* out, size_t size, int flags, uint64_t offset, size_t* bytesRead, const Credential& cred) {
        return -EINVAL;
    }

    int DisplayVNode::Write(const void* in, size_t size, int flags, uint64_t offset, size_t* bytesWritten, const Credential& cred) {
        return -EINVAL;
    }

    int DisplayVNode::OpenDescription(int flags, const Credential& cred, void** priv) {
        DisplayFile* file = nullptr;
        int rc = m_display->OpenFile(flags, &file);
        *priv = file;
        return rc;
    }

    int DisplayVNode::CloseDescription(void* priv, int flags, const Credential& cred) {
        m_display->CloseFile(static_cast<DisplayFile*>(priv));
        return 0;
    }

    int DisplayVNode::MmapDescription(void* priv, uint64_t offset, size_t size, VMM::MemoryObject** obj, const Credential& cred) {
        return m_display->MmapFile(static_cast<DisplayFile*>(priv), offset, size, obj);
    }

    int DisplayVNode::IoctlDescription(void* priv, size_t op, void* arg, int* result, Process* proc, const Credential& cred) {
        *result = 0;
        return m_display->Ioctl(static_cast<DisplayFile*>(priv), op, arg, proc);
    }

    CardVNode::CardVNode(FS::VFS* vfs, VideoDevice* device) : FS::DevTempFSVNode(vfs, nullptr), m_device(device) {

    }

    int CardVNode::Open(int flags, const Credential& cred) {
        return 0;
    }

    int CardVNode::Close(int flags, const Credential& cred) {
        return 0;
    }

    int CardVNode::OpenDescription(int flags, const Credential& cred, void** priv) {
        CardFile* file = nullptr;
        int rc = m_device->OpenCard(flags, &file);
        *priv = file;
        return rc;
    }

    int CardVNode::CloseDescription(void* priv, int flags, const Credential& cred) {
        m_device->CloseCard(static_cast<CardFile*>(priv));
        return 0;
    }

    int CardVNode::IoctlDescription(void* priv, size_t op, void* arg, int* result, Process* proc, const Credential& cred) {
        *result = 0;
        return m_device->CardIoctl(static_cast<CardFile*>(priv), op, arg, proc);
    }
}
