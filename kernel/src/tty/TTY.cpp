/*
Copyright (©) 2024-2026  Frosty515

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

#include "JobControl.hpp"
#include "Termios.hpp"
#include "TTY.hpp"

#include <debug.h>

#include <errno.h>
#include <spinlock.h>
#include <stdint.h>
#include <string.h>
#include <util.h>

#include <frostyos/asm/ioctls.h>

#include <fs/VFS.hpp>

#include <HAL/drivers/DeviceManager.hpp>

#include <Scheduling/Event.hpp>
#include <Scheduling/Scheduler.hpp>

#include <SystemCalls/File.hpp>
#include <SystemCalls/Signal.hpp>
#include <SystemCalls/SystemCall.hpp>

#define TTY_POLL_IN (POLLIN | POLLRDNORM)
#define TTY_POLL_OUT (POLLOUT | POLLWRNORM)
#define TTY_POLL_HUNG (POLLIN | POLLRDNORM | POLLOUT | POLLWRNORM | POLLERR | POLLHUP)

TTY* g_CurrentTTY = nullptr;
TTY* g_KTTY = nullptr;

static inline bool IsSpecialChar(char c, char special) {
    return special != '\0' && c == special;
}

static inline bool OpenedForReading(int flags) {
    return (flags & O_ACCMODE) != O_WRONLY;
}

static inline uintptr_t IoctlValue(void* arg) {
    return reinterpret_cast<uintptr_t>(arg);
}

TTY::TTY() : m_debugMirroring(DEBUG_MIRRORING_DEFAULT_ENABLED), m_termios(), m_internalBufferOffset(0), m_session(-1), m_foregroundPGID(-1), m_inputLock(SPINLOCK_DEFAULT_VALUE), m_outputLock(SPINLOCK_DEFAULT_VALUE), m_outputIntState(-1), m_replyLen(0), m_info(nullptr), m_appCursor(false), m_type(TTYType::Invalid) {
    Init();
}

TTY::TTY(TTYType type) : m_debugMirroring(DEBUG_MIRRORING_DEFAULT_ENABLED), m_termios(), m_internalBufferOffset(0), m_session(-1), m_foregroundPGID(-1), m_inputLock(SPINLOCK_DEFAULT_VALUE), m_outputLock(SPINLOCK_DEFAULT_VALUE), m_outputIntState(-1), m_replyLen(0), m_info(nullptr), m_appCursor(false), m_type(type) {
    Init();
}

TTY::~TTY() {

}

void TTY::Init() {
    ApplyTermios(DefaultTermios(), true);
}

int TTY::Init(DeviceManager::DeviceInfo* info) {
    if (info->manager == nullptr)
        return -ENODEV;

    m_info = info;

    DeviceManager::CreateParams params{};
    params.info = info;
    params.name = GetName();
    params.type = FS::VType::CHR;
    return info->manager->CreateRootItem(params);
}

int TTY::Open(int, const Credential&) {
    return ESUCCESS;
}

int TTY::Close(int, const Credential&) {
    return ESUCCESS;
}

int TTY::Read(void* out, size_t size, int flags, uint64_t, size_t* bytesRead, const Credential&) {
    return ReadEntry(nullptr, out, size, flags, bytesRead);
}

int TTY::Write(const void* in, size_t size, int flags, uint64_t, size_t* bytesWritten, const Credential&) {
    return WriteEntry(nullptr, in, size, flags, bytesWritten);
}

int TTY::Mmap(uint64_t, size_t, VMM::MemoryObject**, const Credential&) {
    return -ENOTSUP;
}

int TTY::Munmap() {
    return -ENOTSUP;
}

int TTY::Ioctl(size_t op, void* arg, int* result, Process* proc, const Credential&) {
    int rc = IoctlCore(nullptr, op, arg, result, proc);
    return rc < 0 ? -rc : rc;
}

int TTY::Isatty() {
    return 0;
}

EventWaitQueue* TTY::GetPollQueue(uint32_t events) {
    return &m_waitQueue;
}

uint32_t TTY::PollReady(uint32_t events) {
    return PollCore(nullptr, events);
}

int TTY::OpenFile(int flags, const Credential&, void** priv) {
    *priv = nullptr;

    TTYFile* f = new TTYFile;
    if (f == nullptr)
        return -ENOMEM;
    f->tty = TTYRef(this);
    f->hangupGen = __atomic_load_n(&m_hangupGen, __ATOMIC_ACQUIRE);
    f->openFlags = flags;

    int rc = OnOpen(f, flags);
    if (rc < 0) {
        delete f;
        return rc;
    }

    JobControl::OnTTYOpen(this, CurrentProcess(), flags);
    *priv = f;
    return ESUCCESS;
}

int TTY::CloseFile(void* priv, int flags, const Credential&) {
    TTYFile* f = static_cast<TTYFile*>(priv);
    if (f == nullptr)
        return ESUCCESS;
    OnClose(f);
    delete f;
    return ESUCCESS;
}

int TTY::ReadFile(void* priv, void* out, size_t size, int flags, uint64_t offset, size_t* bytesRead, const Credential&) {
    return ReadEntry(static_cast<TTYFile*>(priv), out, size, flags, bytesRead);
}

int TTY::WriteFile(void* priv, const void* in, size_t size, int flags, uint64_t offset, size_t* bytesWritten, const Credential&) {
    return WriteEntry(static_cast<TTYFile*>(priv), in, size, flags, bytesWritten);
}

int TTY::IoctlFile(void* priv, size_t op, void* arg, int* result, Process* proc, const Credential&) {
    int rc = IoctlCore(static_cast<TTYFile*>(priv), op, arg, result, proc);
    return rc < 0 ? -rc : rc;
}

EventWaitQueue* TTY::GetPollQueueFile(void*, uint32_t) {
    return &m_waitQueue;
}

uint32_t TTY::PollReadyFile(void* priv, uint32_t events) {
    return PollCore(static_cast<TTYFile*>(priv), events);
}

int TTY::IoctlNoFile(size_t op, void* arg, int* result, Process* proc) {
    return IoctlCore(nullptr, op, arg, result, proc);
}

int TTY::Read(char* buf, size_t size, size_t* realCount, bool nonBlock) {
    return ReadCore(nullptr, buf, size, realCount, nonBlock);
}

int TTY::Write(const char* buf, size_t size, bool flush, size_t* realCount) {
    size_t n = ProcessOutputLocked(buf, size, SIZE_MAX);
    if (flush)
        FlushHW();
    if (realCount != nullptr)
        *realCount = n;
    return 0;
}

int TTY::WriteDebug(const char* buf, size_t size) {
    debug_write(buf, size);
    return 0;
}

size_t TTY::ReceiveInput(const char* data, size_t n) {
    int st = Processor::DisableInterrupts();
    spinlock_acquire(&m_inputLock);

    size_t accepted = 0;
    while (accepted < n && HandleInputLocked(data[accepted]))
        accepted++;

    if (!m_throttled && m_readBuffer.capacity() - m_readBuffer.size() < TTY_THROTTLE_THRESHOLD) {
        m_throttled = true;
        Throttle();
    }

    spinlock_release(&m_inputLock);
    Processor::EnableInterrupts(st);
    return accepted;
}

void TTY::InputBytes(const char* data, size_t n) {
    ReceiveInput(data, n);
}

size_t TTY::InputRoom() const {
    size_t freeSlots = m_readBuffer.capacity() - m_readBuffer.size();
    if ((m_termios.c_lflag & ICANON) != 0)
        return freeSlots >= TTY_INTERNAL_BUFFER_SIZE ? freeSlots - TTY_INTERNAL_BUFFER_SIZE + 1 : 0;
    return freeSlots;
}

void TTY::OutputSpaceAvailable() {
    Lock(TTYStream::OUT);
    FlushEchoesLocked();
    Unlock(TTYStream::OUT);
    m_waitQueue.Trigger(TTY_POLL_OUT);
}

void TTY::Hangup() {
    __atomic_fetch_add(&m_hangupGen, 1, __ATOMIC_ACQ_REL);
    JobControl::HangupSession(this);
    FlushInput();

    Lock(TTYStream::OUT);
    m_stopped = false;
    m_tcoStopped = false;
    m_echoLen = 0;
    m_column = 0;
    m_colEsc = 0;
    DiscardOutput();
    Unlock(TTYStream::OUT);

    m_waitQueue.Trigger(TTY_POLL_IN | TTY_POLL_OUT | POLLHUP);
    OnHangup();
}

int TTY::Resize(const winsize_t& size) {
    winsize_t before = {}, after = {};
    GetSize(&before);
    int rc = SetSize(&size);
    if (rc < 0)
        return rc;
    GetSize(&after);
    if (memcmp(&before, &after, sizeof(winsize_t)) != 0)
        NotifySizeChanged();
    return 0;
}

int TTY::SetFlow(int action) {
    switch (action) {
    case TCOOFF:
        Lock(TTYStream::OUT);
        if (!m_tcoStopped) {
            m_tcoStopped = true;
            StopLocked();
        }
        Unlock(TTYStream::OUT);
        return 0;
    case TCOON:
        Lock(TTYStream::OUT);
        if (m_tcoStopped) {
            m_tcoStopped = false;
            StartLocked();
        }
        Unlock(TTYStream::OUT);
        return 0;
    case TCIOFF:
        SendXChar(m_termios.c_cc[VSTOP]);
        return 0;
    case TCION:
        SendXChar(m_termios.c_cc[VSTART]);
        return 0;
    default:
        return -EINVAL;
    }
}

void TTY::SendXChar(char c) {
    if (c == '\0')
        return;
    Lock(TTYStream::OUT);
    HWSendXChar(c);
    Unlock(TTYStream::OUT);
}

bool TTY::IsHungUp(const TTYFile* file) const {
    return file != nullptr && file->hangupGen != __atomic_load_n(&m_hangupGen, __ATOMIC_ACQUIRE);
}

bool TTY::HandleInputLocked(char c) {
    const tcflag_t iflag = m_termios.c_iflag;
    const tcflag_t lflag = m_termios.c_lflag;

    if ((iflag & IXON) != 0) {
        if (IsSpecialChar(c, m_termios.c_cc[VSTART])) {
            Lock(TTYStream::OUT);
            StartLocked();
            Unlock(TTYStream::OUT);
            return true;
        }
        if (IsSpecialChar(c, m_termios.c_cc[VSTOP])) {
            Lock(TTYStream::OUT);
            StopLocked();
            Unlock(TTYStream::OUT);
            return true;
        }
    }

    if ((lflag & ISIG) != 0) {
        int sig = -1;
        if (IsSpecialChar(c, m_termios.c_cc[VINTR]))
            sig = SIGINT;
        else if (IsSpecialChar(c, m_termios.c_cc[VQUIT]))
            sig = SIGQUIT;
        else if (IsSpecialChar(c, m_termios.c_cc[VSUSP]))
            sig = SIGTSTP;
        if (sig >= 0) {
            HandleSignalCharLocked(c, sig);
            return true;
        }
    }

    bool drop = false;
    if (c == '\r') {
        if ((iflag & IGNCR) != 0)
            drop = true;
        else if ((iflag & ICRNL) != 0)
            c = '\n';
    } else if (c == '\n' && (iflag & INLCR) != 0)
        c = '\r';

    const bool canon = (lflag & ICANON) != 0;
    const bool edit = canon && (IsSpecialChar(c, m_termios.c_cc[VERASE]) || IsSpecialChar(c, m_termios.c_cc[VKILL]));

    if (!drop && !edit && !HasInputRoomLocked(canon))
        return false;

    if ((iflag & (IXON | IXANY)) == (IXON | IXANY)) {
        Lock(TTYStream::OUT);
        StartLocked();
        Unlock(TTYStream::OUT);
    }

    if (drop)
        return true;

    if (canon) {
        if (IsSpecialChar(c, m_termios.c_cc[VERASE])) { // backspace
            EraseBufferedChar();
            return true;
        }
        if (IsSpecialChar(c, m_termios.c_cc[VKILL])) {
            while (EraseBufferedChar()) {} // visually erase pending line
            return true;
        }
        
        bool commit = false;
        if (IsSpecialChar(c, m_termios.c_cc[VEOF]))
            commit = true;
        else {
            uint8_t width = EchoChar(c);
            m_internalBuffer[m_internalBufferOffset] = c;
            m_internalWidths[m_internalBufferOffset] = width;
            m_internalBufferOffset++;

            if (c == '\n' || IsSpecialChar(c, m_termios.c_cc[VEOL]) || IsSpecialChar(c, m_termios.c_cc[VEOL2]) || m_internalBufferOffset == TTY_INTERNAL_BUFFER_SIZE)
                commit = true;
        }

        if (commit)
            CommitLineLocked();
    } else {
        EchoChar(c);
        m_readBuffer.push(static_cast<uint8_t>(c));
        m_waitQueue.Trigger(TTY_POLL_IN);
    }
    return true;
}

void TTY::FlushOutput() {
    FlushHW();
}

void TTY::Lock(TTYStream stream) const {
    if (stream != TTYStream::OUT && stream != TTYStream::DEBUG)
        return;
    int st = Processor::DisableInterrupts();
    spinlock_acquire(&m_outputLock);
    m_outputIntState = st;
}

void TTY::Unlock(TTYStream stream) const {
    if (stream != TTYStream::OUT && stream != TTYStream::DEBUG)
        return;
    int st = m_outputIntState;
    spinlock_release(&m_outputLock);
    Processor::EnableInterrupts(st);
}

void TTY::ForceUnlockAll() const {
    spinlock_release(&m_outputLock);
}

void TTY::EnableDebugMirroring() {
    m_debugMirroring = true;
}

void TTY::DisableDebugMirroring() {
    m_debugMirroring = false;
}

bool TTY::IsDebugMirroring() const {
    return m_debugMirroring;
}

TTYType TTY::GetType() const {
    return m_type;
}

void TTY::SetType(TTYType type) {
    m_type = type;
}

bool TTY::CanRead(TTYStream stream) {
    switch (stream) {
    case TTYStream::IN:
        return true;
    default:
        return false;
    }
}

bool TTY::CanWrite(TTYStream stream) {
    switch (stream) {
    case TTYStream::OUT:
    case TTYStream::DEBUG:
        return true;
    default:
        return false;
    }
}

int64_t TTY::GetSession() const {
    return __atomic_load_n(&m_session, __ATOMIC_ACQUIRE);
}

int64_t TTY::GetForegroundPGID() const {
    return __atomic_load_n(&m_foregroundPGID, __ATOMIC_ACQUIRE);
}

int TTY::CheckBackgroundAccess(Process* proc, TTYAccess kind) {
    return JobControl::CheckBackgroundAccess(this, proc, kind);
}

bool TTY::ApplicationCursorKeys() const {
    return __atomic_load_n(&m_appCursor, __ATOMIC_ACQUIRE);
}

void TTY::SetApplicationCursorKeys(bool on) {
    __atomic_store_n(&m_appCursor, on, __ATOMIC_RELEASE);
}

void TTY::ResetTerminalState() {
    ApplyTermios(DefaultTermios(), true);
    Lock(TTYStream::OUT);
    ResetOutputState();
    m_replyLen = 0;
    Unlock(TTYStream::OUT);
    SetApplicationCursorKeys(false);
}

void TTY::NotifySizeChanged() {
    int64_t fg = GetForegroundPGID();
    if (fg > 0)
        Scheduler::SignalProcessGroup(fg, SIGWINCH);
}

void TTY::HWSendXChar(char c) {
    PutChars(&c, 1);
    FlushHW();
}

uint8_t TTY::EchoChar(char c) {
    if ((m_termios.c_lflag & ECHO) == 0)
        return 0;

    unsigned char u = static_cast<unsigned char>(c);
    char buf[8];
    size_t len = 0;
    uint8_t width = 0;

    Lock(TTYStream::OUT);
    if (c == '\n') {
        if ((m_termios.c_oflag & (OPOST | ONLCR)) == (OPOST | ONLCR))
            buf[len++] = '\r';
        buf[len++] = '\n';
    } else if (c == '\t') {
        width = 8 - (GetColumn() % 8);
        for (uint8_t i = 0; i < width; i++)
            buf[len++] = ' ';
    } else if (u < 32 || u == 0x7F) {
        if (c != '\r' && c != '\b' && (m_termios.c_lflag & ECHOCTL) != 0) {
            buf[len++] = '^';
            buf[len++] = (u == 0x7F) ? '?' : static_cast<char>(u + 0x40);
            width = 2;
        } else
            buf[len++] = c;
    } else {
        buf[len++] = c;
        width = 1;
    }
    EchoBytesLocked(buf, len);
    Unlock(TTYStream::OUT);
    return width;
}

bool TTY::EraseBufferedChar() {
    if (m_internalBufferOffset == 0)
        return false;

    m_internalBufferOffset--;
    uint8_t width = m_internalWidths[m_internalBufferOffset];
    m_internalBuffer[m_internalBufferOffset] = '\0';
    m_internalWidths[m_internalBufferOffset] = 0;

    if ((m_termios.c_lflag & ECHO) != 0) {
        Lock(TTYStream::OUT);
        for (uint8_t i = 0; i < width; i++) {
            if (AtWrapPoint())
                EchoBytesLocked("\x1b[X", 3);
            else
                EchoBytesLocked("\b \b", 3);
        }
        Unlock(TTYStream::OUT);
    }
    return true;
}

void TTY::ApplyTermios(const termios_t& t, bool flushInput) {
    int st = Processor::DisableInterrupts();
    spinlock_acquire(&m_inputLock);
    bool wasCanon = (m_termios.c_lflag & ICANON) != 0;
    bool ixonOff = (m_termios.c_iflag & IXON) != 0 && (t.c_iflag & IXON) == 0;
    m_termios = t;
    bool isCanon = (m_termios.c_lflag & ICANON) != 0;
    if (flushInput)
        FlushInputLocked();
    else if (wasCanon && !isCanon)
        CommitPartialLineLocked();
    else if (!m_readBuffer.empty())
        RetagPendingAsLineLocked();
    spinlock_release(&m_inputLock);
    Processor::EnableInterrupts(st);

    if (ixonOff) {
        Lock(TTYStream::OUT);
        StartLocked();
        Unlock(TTYStream::OUT);
    }
    if (wasCanon != isCanon)
        m_waitQueue.Trigger(TTY_POLL_IN);
}

void TTY::FlushInput() {
    int st = Processor::DisableInterrupts();
    spinlock_acquire(&m_inputLock);
    FlushInputLocked();
    spinlock_release(&m_inputLock);
    Processor::EnableInterrupts(st);
}

void TTY::FlushInputLocked() {
    memset(m_internalBuffer, 0, m_internalBufferOffset);
    memset(m_internalWidths, 0, m_internalBufferOffset);
    m_internalBufferOffset = 0;
    uint16_t c;
    while (m_readBuffer.pop(c)) {}
    if (m_throttled) {
        m_throttled = false;
        Unthrottle();
    }
    OnInputSpace();
}

void TTY::CommitLineLocked() {
    size_t len = m_internalBufferOffset;
    size_t need = len > 0 ? len : 1;
    if (need <= m_readBuffer.capacity() - m_readBuffer.size()) {
        if (len == 0)
            m_readBuffer.push(TTY_ENTRY_EOF);
        for (size_t i = 0; i < len; i++) {
            uint16_t e = static_cast<uint8_t>(m_internalBuffer[i]);
            if (i + 1 == len)
                e |= TTY_ENTRY_EOL;
            m_readBuffer.push(e);
        }
    }
    memset(m_internalBuffer, 0, len);
    memset(m_internalWidths, 0, len);
    m_internalBufferOffset = 0;
    m_waitQueue.Trigger(TTY_POLL_IN);
}

void TTY::CommitPartialLineLocked() {
    size_t len = m_internalBufferOffset;
    size_t n = MIN(len, m_readBuffer.capacity() - m_readBuffer.size());
    for (size_t i = 0; i < n; i++)
        m_readBuffer.push(static_cast<uint8_t>(m_internalBuffer[i]));
    memset(m_internalBuffer, 0, len);
    memset(m_internalWidths, 0, len);
    m_internalBufferOffset = 0;
}

void TTY::RetagPendingAsLineLocked() {
    size_t n = m_readBuffer.size();
    for (size_t i = 0; i < n; i++) {
        uint16_t e;
        if (!m_readBuffer.pop(e))
            break;
        if (i + 1 == n)
            e |= TTY_ENTRY_EOL;
        m_readBuffer.push(e);
    }
}

termios_t TTY::DefaultTermios() {
    termios_t termios;
    memset(&termios, 0, sizeof(termios_t));
    termios.c_iflag = ICRNL | IXON;
    termios.c_oflag = ONLCR | OPOST;
    termios.c_lflag = ECHO | ICANON | ISIG | ECHOCTL;
    termios.c_cflag = CS8 | B38400;
    termios.c_cc[VMIN] = 1;
    termios.c_cc[VINTR] = 0x3;
    termios.c_cc[VQUIT] = 0x1c;
    termios.c_cc[VERASE] = 0x7f;
    termios.c_cc[VKILL] = 0x15;
    termios.c_cc[VEOF] = 0x4;
    termios.c_cc[VSTART] = 0x11;
    termios.c_cc[VSTOP] = 0x13;
    termios.c_cc[VSUSP] = 0x1a;
    return termios;
}

void TTY::QueueReply(const char* s, size_t n) {
    if (n > TTY_REPLY_BUFFER_SIZE - m_replyLen)
        return;
    memcpy(m_replyBuffer + m_replyLen, s, n);
    m_replyLen += n;
}

size_t TTY::TakeReplies(char* out, size_t max) {
    size_t n = MIN(max, m_replyLen);
    memcpy(out, m_replyBuffer, n);
    memmove(m_replyBuffer, m_replyBuffer + n, m_replyLen - n);
    m_replyLen -= n;
    return n;
}

Process* TTY::CurrentProcess() {
    Thread* t = Thread::GetCurrentThread();
    return t == nullptr ? nullptr : t->GetParent();
}

int TTY::ReadEntry(TTYFile* f, void* out, size_t size, int flags, size_t* bytesRead) {
    if (bytesRead != nullptr)
        *bytesRead = 0;
    if (IsHungUp(f))
        return 0;
    if (int rc = CheckBackgroundAccess(CurrentProcess(), TTYAccess::Read); rc < 0)
        return rc;
    return ReadCore(f, static_cast<char*>(out), size, bytesRead, (flags & O_NONBLOCK) != 0);
}

int TTY::WriteEntry(TTYFile* f, const void* in, size_t size, int flags, size_t* bytesWritten) {
    if (bytesWritten != nullptr)
        *bytesWritten = 0;
    if (IsHungUp(f))
        return -EIO;
    if (int rc = CheckBackgroundAccess(CurrentProcess(), TTYAccess::Write); rc < 0)
        return rc;
    return WriteCore(f, static_cast<const char*>(in), size, (flags & O_NONBLOCK) != 0, bytesWritten);
}

int TTY::ReadCore(TTYFile* f, char* buf, size_t size, size_t* realCount, bool nonBlock) {
    if (realCount != nullptr)
        *realCount = 0;
    if (size == 0)
        return 0;

    if (nonBlock) {
        if (!m_readLock.TryLock())
            return -EAGAIN;
    } else
        m_readLock.Lock();

    size_t n = 0;
    int rc = 0;
    while (true) {
        if (IsHungUp(f))
            break;

        const bool canon = (m_termios.c_lflag & ICANON) != 0;
        const size_t vmin = canon ? 1 : MIN(static_cast<size_t>(m_termios.c_cc[VMIN]), size);
        const unsigned int vtime = canon ? 0 : m_termios.c_cc[VTIME];

        bool lineDone = false;
        size_t popped = 0;
        uint16_t e;
        while (n < size && !lineDone && m_readBuffer.pop(e)) {
            popped++;
            if ((e & TTY_ENTRY_EOF) != 0) {
                if (canon)
                    lineDone = true;
                continue;
            }
            buf[n++] = static_cast<char>(e & 0xFF);
            if (canon && (e & TTY_ENTRY_EOL) != 0)
                lineDone = true;
        }
        if (popped > 0)
            InputConsumed();

        if (canon) {
            if (lineDone || n == size)
                break;
        } else {
            if (vmin == 0 && vtime == 0)
                break;
            if (n > 0 && n >= vmin)
                break;
        }

        if (nonBlock) {
            if (n == 0)
                rc = -EAGAIN;
            break;
        }

        uint64_t timeoutMS = UINT64_MAX;
        if (!canon && vtime > 0 && (vmin == 0 || n > 0))
            timeoutMS = vtime * 100;

        int wr = WaitOnce(TTY_POLL_IN | POLLHUP, timeoutMS, [&]() {
            return !m_readBuffer.empty() || IsHungUp(f);
        });
        if (wr == -ETIMEDOUT)
            break;
        if (wr < 0) {
            if (n == 0)
                rc = wr;
            break;
        }
    }

    m_readLock.Unlock();
    if (realCount != nullptr)
        *realCount = n;
    return rc;
}

int TTY::WriteCore(TTYFile* f, const char* p, size_t size, bool nonBlock, size_t* realCount) {
    if (realCount != nullptr)
        *realCount = 0;
    if (size == 0)
        return 0;

    if (nonBlock) {
        if (!m_writeLock.TryLock())
            return -EAGAIN;
    } else
        m_writeLock.Lock();

    size_t written = 0;
    int rc = 0;
    while (written < size) {
        if (IsHungUp(f)) {
            rc = -EIO;
            break;
        }

        size_t chunk = MIN(static_cast<size_t>(TTY_WRITE_CHUNK_SIZE), size - written);
        size_t n = 0;
        char reply[TTY_REPLY_BUFFER_SIZE];

        Lock(TTYStream::OUT);
        FlushEchoesLocked();
        if (m_echoLen == 0) {
            size_t room = EffectiveRoomLocked();
            if (room >= TTY_MIN_WRITE_ROOM)
                n = ProcessOutputLocked(p + written, chunk, room);
        }
        if (n > 0)
            FlushHW();
        size_t replyLen = TakeReplies(reply, sizeof(reply));
        Unlock(TTYStream::OUT);

        if (replyLen > 0)
            InputBytes(reply, replyLen);

        written += n;
        if (n > 0)
            continue;

        if (nonBlock) {
            rc = -EAGAIN;
            break;
        }
        int wr = WaitOnce(TTY_POLL_OUT | POLLHUP, UINT64_MAX, [&]() {
            return CanWriteNow() || IsHungUp(f);
        });
        if (wr < 0) {
            rc = wr;
            break;
        }
    }

    m_writeLock.Unlock();
    if (realCount != nullptr)
        *realCount = written;
    return written > 0 ? 0 : rc;
}

int TTY::IoctlCore(TTYFile* f, size_t op, void* arg, int* result, Process* proc) {
    *result = 0;

    if (IsHungUp(f))
        return op == TIOCSPGRP ? -ENOTTY : -EIO;

    int rc = DriverIoctl(f, op, arg, result, proc);
    if (rc != TTY_IOCTL_UNHANDLED)
        return rc;

    switch (op) {
    case TIOCGWINSZ: {
        winsize_t size = {0, 0, 0, 0};
        rc = GetSize(&size);
        if (rc < 0)
            return rc;
        if (!UserWrite(arg, &size, sizeof(winsize_t), proc))
            return -EFAULT;
        return 0;
    }
    case TIOCSWINSZ: {
        winsize_t size;
        if (!UserRead(arg, &size, sizeof(winsize_t), proc))
            return -EFAULT;
        return Resize(size);
    }
    case TCGETS:
        if (!UserWrite(arg, &m_termios, sizeof(termios_t), proc))
            return -EFAULT;
        return 0;
    case TCSETS:
    case TCSETSW:
    case TCSETSF: {
        if (rc = CheckBackgroundAccess(proc, TTYAccess::Change); rc < 0)
            return rc;
        termios_t termios;
        if (!UserRead(arg, &termios, sizeof(termios), proc))
            return -EFAULT;
        if (op != TCSETS) {
            if (rc = Drain(f); rc < 0)
                return rc;
        }
        ApplyTermios(termios, op == TCSETSF);
        rc = OnTermiosChanged(termios);
        return rc < 0 ? rc : 0;
    }
    case TCFLSH: {
        if (rc = CheckBackgroundAccess(proc, TTYAccess::Change); rc < 0)
            return rc;
        switch (static_cast<int>(IoctlValue(arg))) {
        case TCIFLUSH:
            FlushInput();
            return 0;
        case TCOFLUSH:
            FlushOutputQueue();
            return 0;
        case TCIOFLUSH:
            FlushInput();
            FlushOutputQueue();
            return 0;
        default:
            return -EINVAL;
        }
    }
    case TCSBRK:
        if (rc = CheckBackgroundAccess(proc, TTYAccess::Change); rc < 0)
            return rc;
        if (rc = Drain(f); rc < 0)
            return rc;
        if (IoctlValue(arg) == 0)
            SendBreak();
        return 0;
    case TCXONC:
        if (rc = CheckBackgroundAccess(proc, TTYAccess::Change); rc < 0)
            return rc;
        return SetFlow(static_cast<int>(IoctlValue(arg)));
    case TIOCOUTQ: {
        int count = static_cast<int>(OutputQueued());
        if (!UserWrite(arg, &count, sizeof(int), proc))
            return -EFAULT;
        return 0;
    }
    case TIOCSCTTY:
        if (f != nullptr && !OpenedForReading(f->openFlags) && (proc == nullptr || proc->GetCred().euid != 0))
            return -EPERM;
        return JobControl::SetCTTY(this, proc, IoctlValue(arg) == 1);
    case TIOCNOTTY:
        return JobControl::DropCTTY(this, proc);
    case TIOCGPGRP: {
        int64_t pg;
        if (rc = JobControl::GetForegroundPGRP(this, proc, &pg); rc < 0)
            return rc;
        int v = static_cast<int>(pg);
        if (!UserWrite(arg, &v, sizeof(int), proc))
            return -EFAULT;
        return 0;
    }
    case TIOCSPGRP: {
        int pg;
        if (!UserRead(arg, &pg, sizeof(int), proc))
            return -EFAULT;
        return JobControl::SetForegroundPGRP(this, proc, pg);
    }
    case TIOCGSID: {
        int64_t sid;
        if (rc = JobControl::GetSessionID(this, proc, &sid); rc < 0)
            return rc;
        int v = static_cast<int>(sid);
        if (!UserWrite(arg, &v, sizeof(int), proc))
            return -EFAULT;
        return 0;
    }
    case FIONREAD: {
        int count = static_cast<int>(m_readBuffer.size());
        if (!UserWrite(arg, &count, sizeof(count), proc))
            return -EFAULT;
        return 0;
    }
    case IOCTL_TTY_GET_NAME: {
        const char* name = GetName();
        if (name == nullptr)
            return -EIO;
        if (!UserWrite(arg, name, strlen(name) + 1, proc))
            return -EFAULT;
        return 0;
    }
    }

    return -ENOTTY;
}

uint32_t TTY::PollCore(TTYFile* f, uint32_t events) {
    const uint32_t mask = events | POLLERR | POLLHUP;
    if (IsHungUp(f))
        return TTY_POLL_HUNG & mask;

    uint32_t r = 0;
    if (!m_readBuffer.empty())
        r |= TTY_POLL_IN;
    if ((events & TTY_POLL_OUT) != 0 && CanWriteNow())
        r |= TTY_POLL_OUT;
    return r & mask;
}

int TTY::Drain(TTYFile* f) {
    while (true) {
        int wr = WaitOnce(TTY_POLL_OUT | POLLHUP, UINT64_MAX, [&]() {
            return OutputDrained() || IsHungUp(f);
        });
        if (wr != 0)
            return wr < 0 ? wr : 0;
    }
}

bool TTY::CanWriteNow() {
    Lock(TTYStream::OUT);
    FlushEchoesLocked();
    bool ok = m_echoLen == 0 && EffectiveRoomLocked() >= TTY_MIN_WRITE_ROOM;
    Unlock(TTYStream::OUT);
    return ok;
}

void TTY::InputConsumed() {
    int st = Processor::DisableInterrupts();
    spinlock_acquire(&m_inputLock);
    if (m_throttled && m_readBuffer.size() < TTY_UNTHROTTLE_THRESHOLD) {
        m_throttled = false;
        Unthrottle();
    }
    OnInputSpace();
    spinlock_release(&m_inputLock);
    Processor::EnableInterrupts(st);
}

bool TTY::HasInputRoomLocked(bool canon) const {
    size_t freeSlots = m_readBuffer.capacity() - m_readBuffer.size();
    return canon ? freeSlots >= TTY_INTERNAL_BUFFER_SIZE : freeSlots > 0;
}

void TTY::HandleSignalCharLocked(char c, int sig) {
    int64_t fg = GetForegroundPGID();
    if (fg > 0)
        Scheduler::SignalProcessGroup(fg, sig);

    const bool flush = (m_termios.c_lflag & NOFLSH) == 0;
    const bool ixon = (m_termios.c_iflag & IXON) != 0;
    if (flush)
        FlushInputLocked();
    if (flush | ixon) {
        Lock(TTYStream::OUT);
        if (flush) {
            DiscardOutput();
            m_echoLen = 0;
        }
        if (ixon)
            StartLocked();
        Unlock(TTYStream::OUT);
        if (flush)
            m_waitQueue.Trigger(TTY_POLL_OUT);
    }
    EchoChar(c);
}

void TTY::FlushOutputQueue() {
    Lock(TTYStream::OUT);
    DiscardOutput();
    Unlock(TTYStream::OUT);
    m_waitQueue.Trigger(TTY_POLL_OUT);
}

size_t TTY::ProcessOutputLocked(const char* s, size_t n, size_t room) {
    const tcflag_t oflag = m_termios.c_oflag;
    const bool opost = (oflag & OPOST) != 0;
    const bool onlcr = opost && (oflag & ONLCR) != 0;
    const bool ocrnl = opost && (oflag & OCRNL) != 0;

    char out[TTY_WRITE_CHUNK_SIZE];
    size_t o = 0;
    size_t i = 0;
    while (i < n) {
        char c = s[i];
        bool mapped = ocrnl && c == '\r';
        if (mapped)
            c = '\n';
        size_t need = (!mapped && c == '\n' && onlcr) ? 2 : 1;
        if (need > room)
            break;
        if (o + need > sizeof(out)) {
            EmitLocked(out, o);
            o = 0;
        }
        if (need == 2)
            out[o++] = '\r';
        out[o++] = c;
        room -= need;
        i++;
    }
    if (o > 0)
        EmitLocked(out, o);
    return i;
}

void TTY::EmitLocked(const char* s, size_t n) {
    TrackColumnLocked(s, n);
    PutChars(s, n);
}

void TTY::TrackColumnLocked(const char* s, size_t n) {
    for (size_t i = 0; i < n; i++) {
        unsigned char u = static_cast<unsigned char>(s[i]);
        if (m_colEsc == 1) {
            m_colEsc = (u == '[') ? 2 : 0;
            continue;
        }
        if (m_colEsc == 2) {
            if (u >= 0x40 && u <= 0x7E)
                m_colEsc = 0;
            continue;
        }
        switch (u) {
        case 0x1B:
            m_colEsc = 1;
            break;
        case '\r':
            m_column = 0;
            break;
        case '\b':
            if (m_column > 0)
                m_column--;
            break;
        case '\t':
            m_column = (m_column | 7) + 1;
            break;
        default:
            if (u >= 0x20 && u != 0x7F && (u & 0xC0) != 0x80) // skip controls and UTF-8 continuation bytes
                m_column++;
            break;
        }
    }
}

void TTY::EchoBytesLocked(const char* s, size_t n) {
    TrackColumnLocked(s, n);
    if (m_echoLen == 0 && EffectiveRoomLocked() >= n) {
        PutChars(s, n);
        FlushHW();
        return;
    }

    if (n >= TTY_ECHO_BUFFER_SIZE) {
        s += n - TTY_ECHO_BUFFER_SIZE;
        n = TTY_ECHO_BUFFER_SIZE;
        m_echoLen = 0;
    } else if (m_echoLen + n > TTY_ECHO_BUFFER_SIZE) {
        size_t drop = m_echoLen + n - TTY_ECHO_BUFFER_SIZE;
        memmove(m_echoBuf, m_echoBuf + drop, m_echoLen - drop);
        m_echoLen -= drop;
    }
    memcpy(m_echoBuf + m_echoLen, s, n);
    m_echoLen += n;
}

void TTY::FlushEchoesLocked() {
    if (m_echoLen == 0)
        return;
    size_t k = MIN(EffectiveRoomLocked(), m_echoLen);
    if (k == 0)
        return;
    PutChars(m_echoBuf, k);
    memmove(m_echoBuf, m_echoBuf + k, m_echoLen - k);
    m_echoLen -= k;
    FlushHW();
}

size_t TTY::EffectiveRoomLocked() {
    return m_stopped ? 0 : HWOutputRoom();
}

void TTY::StopLocked() {
    if (m_stopped)
        return;
    m_stopped = true;
    OnFlowChange(true);
}

void TTY::StartLocked() {
    if (!m_stopped || m_tcoStopped)
        return;
    m_stopped = false;
    OnFlowChange(false);
    FlushEchoesLocked();
    m_waitQueue.Trigger(TTY_POLL_OUT);
}

