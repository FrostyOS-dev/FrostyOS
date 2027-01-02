/*
Copyright (©) 2026-2027  Frosty515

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

#ifndef _TTY_PTY_HPP
#define _TTY_PTY_HPP

#include <Spinlock.hpp>
#include <stddef.h>
#include <stdint.h>

#include <DataStructures/Buffer.hpp>

#include <Scheduling/Event.hpp>

#include "../TTY.hpp"

#define PTY_OUTPUT_BUFFER_SIZE 16384
#define PTY_MAX_COUNT 256
#define PTY_SLAVE_GID 5
#define PTY_SLAVE_MODE 0620

class PTYPair;

class PTYSlave final : public TTY {
public:
    PTYSlave(PTYPair* pair, uint32_t index);
    ~PTYSlave() override;

    const char* GetName() override;

    void Retain() override;
    void Release() override;

protected:
    void PutChars(const char* s, size_t n) override;
    size_t HWOutputRoom() override;
    void OnInputSpace() override;
    int OnTermiosChanged(const termios_t& termios) override;
    int OnOpen(TTYFile* file, int flags) override;
    void OnClose(TTYFile* file) override;
    int DriverIoctl(TTYFile* file, size_t op, void* arg, int* result, Process* proc) override;
    int GetSize(winsize_t*) override;
    int SetSize(const winsize_t*) override;

private:
    friend class PTYPair;

    PTYPair* m_pair;
    uint64_t m_winSizePacked;
    char m_name[16];
};

class PTYPair {
public:
    static int Create(const Credential& opener, PTYPair** out);

    void Retain();
    void Release();

    uint32_t GetIndex() const { return m_index; }

    int MasterRead(void* out, size_t size, int flags, size_t* bytesRead);
    int MasterWrite(const void* in, size_t size, int flags, size_t* bytesWritten);
    int MasterIoctl(size_t op, void* arg, int* result, Process* proc);
    uint32_t MasterPollReady(uint32_t events);
    EventWaitQueue* MasterPollQueue() { return &m_masterQueue; }
    void MasterClose();

private:
    friend class PTYSlave;

    explicit PTYPair(uint32_t index);
    ~PTYPair() = default;

    int SlaveOpened();
    void SlaveClosed();

    void PushOutput(const char* s, size_t n);
    void DiscardMasterInput();

    uint32_t SlaveOpenCount() const;
    bool MasterCanWrite();

    bool OtherClosed() const;

    template <typename Ready>
    int WaitMaster(uint32_t events, Ready ready) {
        EventWaitNode node = {};
        node.queue = &m_masterQueue;
        node.requestedEvents = events;
        EventWaitNode* nodePtr = &node;
        Event::RegisterWaitNodes(&nodePtr, 1);
        if (ready()) {
            Event::UnregisterWaitNodes(&nodePtr, 1);
            return 1;
        }
        int rc = Event::BlockOnWaitNodes(&nodePtr, 1, UINT64_MAX);
        Event::UnregisterWaitNodes(&nodePtr, 1);
        return rc < 0 ? rc : 0;
    }

    uint32_t m_refs;
    uint32_t m_index;

    spinlock_t m_stateLock;
    bool m_locked;
    bool m_masterOpen;
    bool m_masterTCOStopped;
    bool m_otherClosed;
    uint32_t m_slaveOpens;

    RingBuffer<uint8_t, PTY_OUTPUT_BUFFER_SIZE> m_toMaster;
    Mutex m_masterReadLock;
    Mutex m_masterWriteLock;
    EventWaitQueue m_masterQueue;

    PTYSlave m_slave;
};

#endif /* _TTY_PTY_HPP */