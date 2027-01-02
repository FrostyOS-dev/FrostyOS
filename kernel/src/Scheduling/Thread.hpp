/*
Copyright (©) 2025-2027  Frosty515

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

#ifndef _THREAD_HPP
#define _THREAD_HPP

#include <Spinlock.hpp>
#include <stdint.h>

#include <HAL/HAL.hpp>

#include <SystemCalls/Signal.hpp>

#include "ThreadList.hpp"

#define DEFAULT_USER_STACK_SIZE 1048576 /* 1MiB */

struct ThreadEntryPoint {
    void (*EntryPoint)(void*);
    void* Data;
};

class Process;
class PageMapper;

namespace Scheduler {
    struct ProcessorState;
}

enum class FutexWakeReason : uint8_t {
    None,
    Woken,
    TimedOut,
    Interrupted
};

class FutexWaitQueue;

struct EventWaitNode;

class Thread {
public:
    struct CPUInfo {
        Scheduler::ProcessorState* state;
        spinlock_t lock;
    };

    struct YieldCallback {
        void (*func)(Thread*, void*);
        void* data;
    };

    Thread();
    Thread(ThreadEntryPoint entryPoint, Process* parent = nullptr, uint64_t tid = UINT64_MAX);
    ~Thread();

    bool Init();
    bool Init(ThreadEntryPoint entryPoint, Process* parent = nullptr, uint64_t tid = UINT64_MAX);

    bool Delete(); // Assumed to be removed from scheduler, and not running

    static bool ExitCurrentThread(uint64_t code, bool deleteThis, bool deleteParent, bool removeProc);
    static Thread* GetCurrentThread();
    static Thread* CreateKernelThread(ThreadEntryPoint entry);
    [[noreturn]] static void ExitCurrentKernelThread();

    void SetEntryPoint(ThreadEntryPoint entryPoint);
    ThreadEntryPoint GetEntryPoint() const;

    void SetParent(Process* parent);
    Process* GetParent() const;

    void SetTID(uint64_t tid);
    uint64_t GetTID() const;

    void SetRegisters(CPU_Registers& registers);
    const CPU_Registers& GetRegisters() const;
    CPU_Registers& GetMutableRegisters();

    CPU_ExtraContext* GetExtraContext();

    bool CreateStacks();
    void SetStack(uint64_t stack);
    uint64_t GetStack() const;
    void SetKernelStack(uint64_t stack);
    uint64_t GetKernelStack() const;
    uint64_t GetOriginalStack() const;

    void SetThreadListData(ThreadListItemInternalData& data);
    ThreadListItemInternalData& GetThreadListData();

    void SetProcThreadListData(ThreadListItemInternalData& data);
    ThreadListItemInternalData& GetProcThreadListData();

    void SetTimeRemaining(uint64_t timeRemaining);
    uint64_t GetTimeRemaining() const;

    CPUInfo* GetCPUInfo();

    void SetInSchedList(bool inList);
    bool IsInSchedList() const;

    void SetInProcList(bool inList);
    bool IsInProcList() const;

    void SetDeleteProp(bool deleteSelf, bool deleteParent);
    bool ShouldDelete() const;
    bool ShouldDeleteParent() const;
    bool ShouldRemoveProc() const;
    bool PendingDelete() const;
    int64_t GetIntState() const;
    uint64_t GetExitCode() const;

    bool Fork(Thread* other, uint64_t newReturnValue, CPU_Registers* regs);

    int RaiseSignal(int signal, bool synchronous = false);
    int CheckSignals();
    int DispatchSignals(CPU_Registers* regs, CPU_ExtraContext* extra); // returns 0 when no signal is to be dispatched, signum when there is.
    int RestoreSignalContext(CPU_Registers* regs, CPU_ExtraContext* extra);
    void ChangeSignalMask(int how, sigset_t* newSet, sigset_t* oldSet);
    void GetPendingSignals(sigset_t* set);

    void SetReturnSignalMask(sigset_t* mask);

    sigset_t& GetBlockedSignals();
    sigset_t& GetPendingSignals();

    void AcquireSignalLock(); // uses a spinlock, but does NOT disable interrupts
    void ReleaseSignalLock();

    bool HasPendingUnblockedSignals();

    bool TryClaimWake();

    bool WakeFromEventWait();

    bool HasPendingKill();
    void WaitWhileStopped();

    uint64_t sleepRemainingTime;
    bool isSleeping;
    YieldCallback yieldCallback;

    FutexWaitQueue* blockedFutex = nullptr;
    FutexWakeReason wakeReason = FutexWakeReason::None;

    PageMapper* runMapper = nullptr;

    spinlock_t eventLock;
    bool eventWaitActive;
    EventWaitNode* activeEventNodes;

    bool blocked;

private:
    ThreadEntryPoint m_EntryPoint;
    Process* m_Parent;
    uint64_t m_TID;
    CPU_Registers m_Registers;
    CPU_ExtraContext m_extraContext;
    uint64_t m_Stack;
    uint64_t m_OriginalStack;
    uint64_t m_KernelStack;
    ThreadListItemInternalData m_ThreadListData;
    ThreadListItemInternalData m_ProcThreadListData;
    uint64_t m_TimeRemaining;
    CPUInfo m_CPUInfo;

    bool m_InSchedList;
    bool m_InProcList;

    struct {
        bool deleteThis;
        bool deleteParent;
        bool removeProc;
        bool pendingDelete;
        int64_t intState;
        uint64_t exitCode;
    } m_deleteProp;

    sigset_t m_blockedSignals;
    sigset_t m_pendingSignals;
    sigset_t m_returnSignals;
    bool m_hasReturnSignalMask;
    spinlock_t m_signalLock;
};

[[noreturn]] void Thread_ExitHelper(void* data);

#endif /* _THREAD_HPP */