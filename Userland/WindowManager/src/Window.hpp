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

#ifndef _WM_WINDOW_HPP
#define _WM_WINDOW_HPP

#include <bitset>
#include <stdint.h>
#include <memory>
#include <vector>

#include <LibWM/Protocol.hpp>
#include <LibWM/SharedMem.hpp>

#include "Band.hpp"
#include "Keys.hpp"
#include "LayerArranger.hpp"
#include "Rect.hpp"

namespace WM {
    using namespace LibWM;

    struct BufferObj {
        uint32_t id;
        std::shared_ptr<SharedMemory> pool;
        uint32_t offset, width, height, stride, format;
        bool alive = true;
    };

    enum class SizeSource {
        Buffer,  // the client: the frame follows the size of the buffer
        Assigned // the server: the frame has an assigned size
    };

    enum class Role {
        Normal,
        Layer
    };

    struct PendingConfigure {
        uint32_t serial;
        int width, height;
        uint32_t flags;
    };

    struct Client;

    struct WindowObj {
        Client* owner = nullptr;
        uint32_t id = 0;

        Rect frame;
        Insets insets;
        SizeSource sizeSource = SizeSource::Buffer;
        bool placed = false;
        size_t output = 0; // home output, index into Server::outputs

        Role role = Role::Normal;
        Band band = Band::Floating;
        LayerSpec layer;
        LayerSpec pendingLayer;
        bool hasPendingLayer = false;

        std::vector<PendingConfigure> configures;
        uint32_t lastConfigureSerial = 0;
        uint32_t ackedSerial = 0;
        uint32_t committedSerial = 0;
        PendingConfigure lastConfigure = {};

        std::shared_ptr<BufferObj> current;
        std::shared_ptr<BufferObj> pending;
        bool pendingAttach = false;
        Rect pendingDamage;
        bool pendingFrame = false, frameCB = false;
        int commits = 0;
        std::bitset<KeyCount> keysSent;

        Rect Content() const {
            return {frame.x0 + insets.left, frame.y0 + insets.top, frame.x1 - insets.right, frame.y1 - insets.bottom};
        }

        Rect GetRect() const {
            if (!current)
                return {frame.x0, frame.y0, frame.x0, frame.y0};
            return frame;
        }

        double LocalX(double gx) const {
            return gx - (frame.x0 + insets.left);
        }

        double LocalY(double gy) const {
            return gy - (frame.y0 + insets.top);
        }
    };
}

#endif /* _WM_WINDOW_HPP */