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

#include "PTMXDevice.hpp"
#include "PTY.hpp"

#include "../JobControl.hpp"

#include <errno.h>
#include <spinlock.h>
#include <string.h>
#include <util.h>

#include <frostyos/asm/ioctls.h>

#include <SystemCalls/File.hpp>
#include <SystemCalls/SystemCall.hpp>

#ifndef CREAD
#define CREAD 0000200
#endif

#define PTY_POLL_IN (POLLIN | POLLRDNORM)
#define PTY_POLL_OUT (POLLOUT | POLLWRNORM)

static inline uintptr_t IoctlValue(void* arg) {
    return reinterpret_cast<uintptr_t>(arg);
}

PTYSlave::PTYSlave(PTYPair* pair, uint32_t index) : TTY(TTYType::PTY), m_pair(pair), m_winSizePacked(0), m_name() {
    snprintf(m_name, sizeof(m_name), "pts/%u", index);
}

PTYSlave::~PTYSlave() {

}

const char* PTYSlave::GetName() {
    return m_name;
}

void PTYSlave::Retain() {
    m_pair->Retain();
}

void PTYSlave::Release() {
    m_pair->Release();
}

void PTYSlave::PutChars(const char* s, size_t n) {
    m_pair->PushOutput(s, n);
}

size_t PTYSlave::HWOutputRoom() {
    return m_pair->m_toMaster.capacity() - m_pair->m_toMaster.size();
}

void PTYSlave::OnInputSpace() {
    m_pair->m_masterQueue.Trigger(PTY_POLL_OUT);
}

int PTYSlave::OnTermiosChanged(const termios_t&) {
    m_pair->m_masterQueue.Trigger(PTY_POLL_OUT);
    return 0;
}

int PTYSlave::OnOpen(TTYFile* file, int flags) {
    return m_pair->SlaveOpened();
}

void PTYSlave::OnClose(TTYFile* file) {
    return m_pair->SlaveClosed();
}

int PTYSlave::DriverIoctl(TTYFile* file, size_t op, void* arg, int* result, Process* proc) {
    switch (op) {
    case TIOCGPTN:
    case TIOCSPTLCK:
    case TIOCGPTLCK:
        return -ENOTTY;
    default:
        return TTY_IOCTL_UNHANDLED;
    }
}

int PTYSlave::GetSize(winsize_t* size) {
    uint64_t v = __atomic_load_n(&m_winSizePacked, __ATOMIC_ACQUIRE);
    memcpy(size, &v, sizeof(*size));
    return 0;
}

int PTYSlave::SetSize(const winsize_t* size) {
    uint64_t v = 0;
    memcpy(&v, size, sizeof(*size));
    __atomic_store_n(&m_winSizePacked, v, __ATOMIC_RELEASE);
    return 0;
}

int PTYPair::Create(const Credential& opener, PTYPair** out) {
    *out = nullptr;
    if (g_PTSDir == nullptr)
        return -ENODEV;

    uint32_t index;
    int rc = g_PTSDir->AllocIndex(&index);
    if (rc < 0)
        return rc;

    PTYPair* pair = new PTYPair(index);
    if (pair == nullptr) {
        g_PTSDir->FreeIndex(index);
        return -ENOMEM;
    }

    rc = g_PTSDir->AddNode(index, &pair->m_slave, opener);
    if (rc < 0) {
        pair->Release();
        return rc;
    }

    *out = pair;
    return ESUCCESS;
}

void PTYPair::Retain() {
    __atomic_add_fetch(&m_refs, 1, __ATOMIC_ACQ_REL);
}

void PTYPair::Release() {
    if (__atomic_sub_fetch(&m_refs, 1, __ATOMIC_ACQ_REL) != 0)
        return;
    uint32_t index = m_index;
    delete this;
    if (g_PTSDir != nullptr)
        g_PTSDir->FreeIndex(index);
}

int PTYPair::MasterRead(void* out, size_t size, int flags, size_t* bytesRead) {
    if (bytesRead != nullptr)
        *bytesRead = 0;
    if (size == 0)
        return 0;

    const bool nonBlock = (flags & O_NONBLOCK) != 0;
    if (nonBlock) {
        if (!m_masterReadLock.TryLock())
            return -EAGAIN;
    } else
        m_masterReadLock.Lock();

    char* buf = static_cast<char*>(out);
    size_t n = 0;
    int rc = 0;
    while (true) {
        uint8_t b;
        while (n < size && m_toMaster.pop(b))
            buf[n++] = static_cast<char>(b);

        if (n > 0) {
            m_slave.OutputSpaceAvailable();
            break;
        }
        if (OtherClosed()) {
            rc = -EIO;
            break;
        }
        if (nonBlock) {
            rc = -EAGAIN;
            break;
        }

        int wr = WaitMaster(PTY_POLL_IN | POLLHUP, [&]() {
            return !m_toMaster.empty() || OtherClosed();
        });
        if (wr < 0) {
            rc = wr;
            break;
        }
    }

    m_masterReadLock.Unlock();
    if (bytesRead != nullptr)
        *bytesRead = n;
    return n > 0 ? 0 : rc;
}

int PTYPair::MasterWrite(const void* in, size_t size, int flags, size_t* bytesWritten) {
    if (bytesWritten != nullptr)
        *bytesWritten = 0;
    if (size == 0)
        return 0;

    const bool nonBlock = (flags & O_NONBLOCK) != 0;
    if (nonBlock) {
        if (!m_masterWriteLock.TryLock())
            return -EAGAIN;
    } else
        m_masterWriteLock.Lock();

    const char* p = static_cast<const char*>(in);
    size_t written = 0;
    int rc = 0;
    while (written < size) {
        size_t n = 0;
        if (!__atomic_load_n(&m_masterTCOStopped, __ATOMIC_ACQUIRE))
            n = m_slave.ReceiveInput(p + written, MIN(static_cast<size_t>(TTY_WRITE_CHUNK_SIZE), size - written));
        written += n;
        if (n > 0)
            continue;

        if (nonBlock) {
            rc = -EAGAIN;
            break;
        }
        int wr = WaitMaster(PTY_POLL_OUT, [&]() {
            return MasterCanWrite();
        });
        if (wr < 0) {
            rc = wr;
            break;
        }
    }

    m_masterWriteLock.Unlock();
    if (bytesWritten != nullptr)
        *bytesWritten = written;
    return written > 0 ? 0 : rc;
}

int PTYPair::MasterIoctl(size_t op, void* arg, int* result, Process* proc) {
    *result = 0;

    switch (op) {
    case TIOCGPTN: {
        unsigned int v = m_index;
        if (!UserWrite(arg, &v, sizeof(v), proc))
            return -EFAULT;
        return 0;
    }
    case TIOCSPTLCK: {
        int v;
        if (!UserRead(arg, &v, sizeof(v), proc))
            return -EFAULT;
        spinlock_acquire(&m_stateLock);
        m_locked = v != 0;
        spinlock_release(&m_stateLock);
        return 0;
    }
    case TIOCGPTLCK: {
        spinlock_acquire(&m_stateLock);
        int v = m_locked ? 1 : 0;
        spinlock_release(&m_stateLock);
        if (!UserWrite(arg, &v, sizeof(v), proc))
            return -EFAULT;
        return 0;
    }
    case TIOCGWINSZ: {
        winsize_t ws;
        m_slave.GetSize(&ws);
        if (!UserWrite(arg, &ws, sizeof(ws), proc))
            return -EFAULT;
        return 0;
    }
    case TIOCSWINSZ: {
        winsize_t ws;
        if (!UserRead(arg, &ws, sizeof(ws), proc))
            return -EFAULT;
        return m_slave.Resize(ws);
    }
    case TCGETS:
    case TCSETS:
    case TCSETSW:
    case TCSETSF:
        return m_slave.IoctlNoFile(op, arg, result, proc);
    case TCFLSH:
        switch (static_cast<int>(IoctlValue(arg))) {
        case TCIFLUSH:
            DiscardMasterInput();
            m_slave.OutputSpaceAvailable();
            return 0;
        case TCOFLUSH:
            return 0;
        case TCIOFLUSH:
            DiscardMasterInput();
            m_slave.OutputSpaceAvailable();
            return 0;
        default:
            return -EINVAL;
        }
    case TCSBRK:
        return 0;
    case TCXONC: {
        int action = static_cast<int>(IoctlValue(arg));
        switch (action) {
        case TCOOFF:
            __atomic_store_n(&m_masterTCOStopped, true, __ATOMIC_RELEASE);
            return 0;
        case TCOON:
            __atomic_store_n(&m_masterTCOStopped, false, __ATOMIC_RELEASE);
            m_masterQueue.Trigger(PTY_POLL_OUT);
            return 0;
        case TCIOFF:
        case TCION: {
            spinlock_acquire(&m_stateLock);
            char c = static_cast<char>(action == TCIOFF ? '\x13' : '\x11');
            spinlock_release(&m_stateLock);
            if (c != '\0')
                m_slave.ReceiveInput(&c, 1);
            return 0;
        }
        default:
            return -EINVAL;
        }
    }
    case FIONREAD: {
        int v = static_cast<int>(m_toMaster.size());
        if (!UserWrite(arg, &v, sizeof(v), proc))
            return -EFAULT;
        return 0;
    }
    case TIOCOUTQ: {
        int v = 0;
        if (!UserWrite(arg, &v, sizeof(v), proc))
            return -EFAULT;
        return 0;
    }
    case TIOCGPGRP: {
        int64_t pg;
        int rc = JobControl::GetForegroundPGRP(&m_slave, proc, &pg, true);
        if (rc < 0)
            return rc;
        int v = static_cast<int>(pg);
        if (!UserWrite(arg, &v, sizeof(v), proc))
            return -EFAULT;
        return 0;
    }
    case TIOCSPGRP: {
        int pg;
        if (!UserRead(arg, &pg, sizeof(pg), proc))
            return -EFAULT;
        return JobControl::SetForegroundPGRP(&m_slave, proc, pg);
    }
    case TIOCGSID: {
        int64_t sid;
        int rc = JobControl::GetSessionID(&m_slave, proc, &sid, true);
        if (rc < 0)
            return rc;
        int v = static_cast<int>(sid);
        if (!UserWrite(arg, &v, sizeof(v), proc))
            return -EFAULT;
        return 0;
    }
    case IOCTL_TTY_GET_NAME: {
        static const char name[] = "ptmx";
        if (!UserWrite(arg, name, sizeof(name), proc))
            return -EFAULT;
        return 0;
    }
    }

    return -ENOTTY; // includes TIOCSCTTY/TIOCNOTTY
}

uint32_t PTYPair::MasterPollReady(uint32_t events) {
    uint32_t r = 0;
    if (!m_toMaster.empty())
        r |= PTY_POLL_IN;
    if ((events & PTY_POLL_OUT) != 0 && MasterCanWrite())
        r |= PTY_POLL_OUT;
    if (OtherClosed())
        r |= POLLHUP;
    return r & (events | POLLERR | POLLHUP);
}

void PTYPair::MasterClose() {
    spinlock_acquire(&m_stateLock);
    m_masterOpen = false;
    spinlock_release(&m_stateLock);

    m_slave.Hangup();
    if (g_PTSDir != nullptr)
        g_PTSDir->RemoveNode(m_index);
    Release();
}

PTYPair::PTYPair(uint32_t index) : m_refs(1), m_index(index), m_stateLock(SPINLOCK_DEFAULT_VALUE), m_locked(true), m_masterOpen(true), m_masterTCOStopped(false), m_otherClosed(false), m_slaveOpens(0), m_slave(this, index) {

}

int PTYPair::SlaveOpened() {
    spinlock_acquire(&m_stateLock);
    if (!m_masterOpen || m_locked) {
        spinlock_release(&m_stateLock);
        return -EIO;
    }
    __atomic_store_n(&m_slaveOpens, m_slaveOpens + 1, __ATOMIC_RELEASE);
    __atomic_store_n(&m_otherClosed, false, __ATOMIC_RELEASE);
    spinlock_release(&m_stateLock);
    return ESUCCESS;
}

void PTYPair::SlaveClosed() {
    spinlock_acquire(&m_stateLock);
    uint32_t left = m_slaveOpens - 1;
    __atomic_store_n(&m_slaveOpens, left, __ATOMIC_RELEASE);
    if (left == 0)
        __atomic_store_n(&m_otherClosed, true, __ATOMIC_RELEASE);
    spinlock_release(&m_stateLock);
    if (left == 0)
        m_masterQueue.Trigger(PTY_POLL_IN | POLLHUP);
}

void PTYPair::PushOutput(const char* s, size_t n) {
    size_t pushed = 0;
    while (pushed < n && m_toMaster.push(static_cast<uint8_t>(s[pushed])))
        pushed++;

    if (pushed > 0)
        m_masterQueue.Trigger(PTY_POLL_IN);
}

void PTYPair::DiscardMasterInput() {
    uint8_t b;
    while (m_toMaster.pop(b)) {}
}

uint32_t PTYPair::SlaveOpenCount() const {
    return __atomic_load_n(&m_slaveOpens, __ATOMIC_ACQUIRE);
}

bool PTYPair::MasterCanWrite() {
    return !__atomic_load_n(&m_masterTCOStopped, __ATOMIC_ACQUIRE) && m_slave.InputRoom() > 0;
}

bool PTYPair::OtherClosed() const {
    return __atomic_load_n(&m_otherClosed, __ATOMIC_ACQUIRE);
}
