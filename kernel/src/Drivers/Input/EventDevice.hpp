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

#ifndef _DRIVERS_INPUT_EVENT_DEVICE_HPP
#define _DRIVERS_INPUT_EVENT_DEVICE_HPP

#include "InputEvent.hpp"

#include "../Device.hpp"

class EventDevice : public Device {
public:
    EventDevice(Input::EventSourceID source, Input::EventSourceType type);

    virtual int Open(int flags, const Credential& cred) override { return 0; }
    virtual int Close(int flags, const Credential& cred) override { return 0; }

    virtual int OpenFile(int flags, const Credential& cred, void** priv) override;
    virtual int CloseFile(void* priv, int flags, const Credential& cred) override;
    virtual int ReadFile(void* priv, void* out, size_t size, int flags, uint64_t offset, size_t* bytesRead, const Credential& cred) override;
    virtual int WriteFile(void* priv, const void* in, size_t size, int flags, uint64_t offset, size_t* bytesWritten, const Credential& cred) override;
    virtual int IoctlFile(void* priv, size_t op, void* arg, int* result, Process* proc, const Credential& cred) override;

    virtual EventWaitQueue* GetPollQueueFile(void* priv, uint32_t events) override;
    virtual uint32_t PollReadyFile(void* priv, uint32_t events) override;

    virtual void Retain() override;
    virtual void Release() override;

private:
    virtual ~EventDevice() override {} // Release must be used

    Input::EventSourceID m_source;
    Input::EventSourceType m_type;
    uint32_t m_refCount;
};

#endif /* _DRIVERS_INPUT_EVENT_DEVICE_HPP */
