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

#ifndef _TTY_HPP
#define _TTY_HPP

#include <spinlock.h>
#include <stddef.h>
#include <stdint.h>

#include <DataStructures/Buffer.hpp>
#include <DataStructures/Ref.hpp>

#include <HAL/drivers/Device.hpp>
#include <HAL/drivers/DeviceManager.hpp>

#include <HAL/Processor.hpp>

#include <Scheduling/Event.hpp>

#include "Termios.hpp"

#define DEBUG_MIRRORING_DEFAULT_ENABLED true

#define TTY_INTERNAL_BUFFER_SIZE 512
#define TTY_READ_BUFFER_SIZE 4096
#define TTY_REPLY_BUFFER_SIZE 32
#define TTY_ECHO_BUFFER_SIZE 256
#define TTY_WRITE_CHUNK_SIZE 64

#define TTY_THROTTLE_THRESHOLD 128
#define TTY_UNTHROTTLE_THRESHOLD 128
#define TTY_MIN_WRITE_ROOM 2

#define TTY_IOCTL_UNHANDLED 1

#define TTY_ENTRY_EOL 0x100
#define TTY_ENTRY_EOF 0x200

#define IOCTL_TTY_GET_NAME 0x464F5354474E

enum class TTYStream {
    IN,
    OUT,
    DEBUG,
    INVALID
};

enum class TTYType {
    Graphical,
    Serial,
    PTY,
    Invalid
};

enum class TTYAccess {
    Read,
    Write,
    Change
};

class Process;
class JobControl;
struct TTYFile;

typedef int (*termiosCallback)(void* data, termios_t* termios);

class TTY : public Device {
public:
    TTY();
    TTY(TTYType type);
    virtual ~TTY();

    void Init();

    int Init(DeviceManager::DeviceInfo* info) override;

    // Device-level entry points: no open file description
    int Open(int flags, const Credential& cred) override;
    int Close(int flags, const Credential& cred) override;
    int Read(void* out, size_t size, int flags, uint64_t offset, size_t* bytesRead, const Credential& cred) override;
    int Write(const void* in, size_t size, int flags, uint64_t offset, size_t* bytesWritten, const Credential& cred) override;
    int Mmap(uint64_t offset, size_t size, VMM::MemoryObject** obj, const Credential& cred) override;
    int Munmap() override;
    int Ioctl(size_t op, void* arg, int* result, Process* proc, const Credential& cred) override;
    int Isatty() override;
    EventWaitQueue* GetPollQueue(uint32_t events) override;
    uint32_t PollReady(uint32_t events) override;

    // Per-open-file-description entry points. priv is a TTYFile.
    int OpenFile(int flags, const Credential& cred, void** priv) override;
    int CloseFile(void* priv, int flags, const Credential& cred) override;
    int ReadFile(void* priv, void* out, size_t size, int flags, uint64_t offset, size_t* bytesRead, const Credential& cred) override;
    int WriteFile(void* priv, const void* in, size_t size, int flags, uint64_t offset, size_t* bytesWritten, const Credential& cred) override;
    int IoctlFile(void* priv, size_t op, void* arg, int* result, Process* proc, const Credential& cred) override;
    EventWaitQueue* GetPollQueueFile(void* priv, uint32_t events) override;
    uint32_t PollReadyFile(void* priv, uint32_t events) override;

    int IoctlNoFile(size_t op, void* arg, int* result, Process* proc);

    // Kernel API
    int Read(char* buf, size_t size, size_t* realCount = nullptr, bool nonBlock = false);
    int Write(const char* buf, size_t size, bool flush = false, size_t* realCount = nullptr);
    int WriteDebug(const char* buf, size_t size);

    // Driver API
    size_t ReceiveInput(const char* data, size_t n);
    void InputBytes(const char* data, size_t n);
    size_t InputRoom() const;
    void OutputSpaceAvailable();
    void Hangup();
    int Resize(const winsize_t& size);
    int SetFlow(int action);
    void SendXChar(char c);
    bool IsHungUp(const TTYFile* file) const;

    void FlushOutput();

    void Lock(TTYStream stream) const;
    void Unlock(TTYStream stream) const;
    void ForceUnlockAll() const;

    // Debug mirroring is for mirroring any writes to the debug backend. Reads are not mirrored.
    void EnableDebugMirroring();
    void DisableDebugMirroring();
    bool IsDebugMirroring() const;

    TTYType GetType() const;
    void SetType(TTYType type);

    static bool CanRead(TTYStream stream);
    static bool CanWrite(TTYStream stream);

    int64_t GetSession() const;
    int64_t GetForegroundPGID() const;
    int CheckBackgroundAccess(Process* proc, TTYAccess kind);

    bool ApplicationCursorKeys() const;
    void SetApplicationCursorKeys(bool on);

    void ResetTerminalState();

    void NotifySizeChanged();

    virtual const char* GetName() = 0;

protected:
    // Output hooks, called with output lock held
    virtual void PutChars(const char* s, size_t n) = 0;
    virtual void FlushHW() {}
    virtual size_t HWOutputRoom() { return SIZE_MAX; }
    virtual bool OutputDrained() { return true; } // no lock held
    virtual size_t OutputQueued() { return 0; }   // no lock held
    virtual void DiscardOutput() {}
    virtual void HWSendXChar(char c);
    virtual void SendBreak() {}                   // no lock held
    virtual void OnFlowChange(bool stopped) {}
    virtual uint64_t GetColumn() { return m_column; }
    virtual bool AtWrapPoint() { return false; }
    virtual void ResetOutputState() {}

    // Input hooks, called with input lock held
    virtual void Throttle() {}
    virtual void Unthrottle() {}
    virtual void OnInputSpace() {}

    // Lifecycle/control hooks, no locks held
    virtual int OnOpen(TTYFile* file, int flags) { return 0; }
    virtual void OnClose(TTYFile* file) {}
    virtual void OnHangup() {}
    virtual int DriverIoctl(TTYFile* file, size_t op, void* arg, int* result, Process* proc) { return TTY_IOCTL_UNHANDLED; }
    virtual int OnTermiosChanged(const termios_t&) { return 0; }
    virtual int GetSize(winsize_t*) = 0;
    virtual int SetSize(const winsize_t*) = 0;

    uint8_t EchoChar(char c); // echo c per termios flags, returns columns occupied
    bool EraseBufferedChar(); // remove last char of the pending line and erase its echo

    bool HandleInputLocked(char c);
    void ApplyTermios(const termios_t& t, bool flushInput);
    void FlushInput();
    void FlushInputLocked();
    void CommitLineLocked();
    void CommitPartialLineLocked();
    void RetagPendingAsLineLocked();

    termios_t DefaultTermios();

    void QueueReply(const char* s, size_t n);
    size_t TakeReplies(char* out, size_t max);

    bool m_debugMirroring;

    termios_t m_termios;

    char m_internalBuffer[TTY_INTERNAL_BUFFER_SIZE];
    uint8_t m_internalWidths[TTY_INTERNAL_BUFFER_SIZE];
    uint64_t m_internalBufferOffset;

    // interrupt-safe SPMC ringbuffer
    RingBuffer<uint16_t, TTY_READ_BUFFER_SIZE> m_readBuffer;
    Mutex m_readLock;

    EventWaitQueue m_waitQueue;

    int64_t m_session;
    int64_t m_foregroundPGID;

    spinlock_t m_inputLock;
    mutable spinlock_t m_outputLock;
    mutable int m_outputIntState;

    char m_replyBuffer[TTY_REPLY_BUFFER_SIZE];
    size_t m_replyLen;

    DeviceManager::DeviceInfo* m_info;

    bool m_appCursor = false;

private:
    friend class JobControl;

    template <typename Ready>
    int WaitOnce(uint32_t events, uint64_t timeoutMS, Ready ready) {
        EventWaitNode node = {};
        node.queue = &m_waitQueue;
        node.requestedEvents = events;
        EventWaitNode* nodePtr = &node;
        Event::RegisterWaitNodes(&nodePtr, 1);
        if (ready()) {
            Event::UnregisterWaitNodes(&nodePtr, 1);
            return 1;
        }
        int rc = Event::BlockOnWaitNodes(&nodePtr, 1, timeoutMS);
        Event::UnregisterWaitNodes(&nodePtr, 1);
        return rc < 0 ? rc : 0;
    }

    static Process* CurrentProcess();

    int ReadEntry(TTYFile* f, void* out, size_t size, int flags, size_t* bytesRead);
    int WriteEntry(TTYFile* f, const void* in, size_t size, int flags, size_t* bytesWritten);
    int ReadCore(TTYFile* f, char* buf, size_t size, size_t* realCount, bool nonBlock);
    int WriteCore(TTYFile* f, const char* buf, size_t size, bool nonBlock, size_t* realCount);
    int IoctlCore(TTYFile* f, size_t op, void* arg, int* result, Process* proc);
    uint32_t PollCore(TTYFile* f, uint32_t events);

    int Drain(TTYFile* f);
    bool CanWriteNow();
    void InputConsumed();
    bool HasInputRoomLocked(bool canon) const;
    void HandleSignalCharLocked(char c, int sig);
    void FlushOutputQueue();

    size_t ProcessOutputLocked(const char* s, size_t n, size_t room);
    void EmitLocked(const char* s, size_t n);
    void TrackColumnLocked(const char* s, size_t n);
    void EchoBytesLocked(const char* s, size_t n);
    void FlushEchoesLocked();
    size_t EffectiveRoomLocked();
    void StopLocked();
    void StartLocked();

    TTYType m_type;

    Mutex m_writeLock;
    uint32_t m_hangupGen = 0;

    bool m_throttled = false;

    bool m_stopped = false;
    bool m_tcoStopped = false;
    uint64_t m_column = 0;
    uint8_t m_colEsc = 0;
    char m_echoBuf[TTY_ECHO_BUFFER_SIZE];
    size_t m_echoLen = 0;
};
;

typedef Ref<TTY> TTYRef;

struct TTYFile {
    TTYRef tty;
    uint32_t hangupGen = 0;
    int openFlags = 0;
};

extern TTY* g_CurrentTTY;
extern TTY* g_KTTY;

#endif /* _TTY_HPP */