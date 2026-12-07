/*
Copyright (©) 2025-2026  Frosty515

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

#include "Event.hpp"
#include "Process.hpp"
#include "Scheduler.hpp"
#include "Thread.hpp"
#include "ThreadList.hpp"

#include <errno.h>
#include <spinlock.h>
#include <string.h>
#include <util.h>

#include <HAL/HAL.hpp>
#include <HAL/Processor.hpp>

#include <Memory/PageMapper.hpp>
#include <Memory/VMM.hpp>

#include <SystemCalls/Futex.hpp>
#include <SystemCalls/Signal.hpp>

#ifdef __x86_64__
#include <arch/x86_64/Scheduling/TaskUtil.hpp>
#endif

Thread::Thread() : isSleeping(false), eventLock(SPINLOCK_DEFAULT_VALUE), eventWaitActive(false), activeEventNodes(nullptr), blocked(false), m_EntryPoint({nullptr, nullptr}), m_Parent(nullptr), m_TID(UINT64_MAX), m_Stack(0), m_OriginalStack(0), m_KernelStack(0), m_ThreadListData{nullptr, nullptr}, m_ProcThreadListData{nullptr, nullptr}, m_TimeRemaining(0), m_CPUInfo(nullptr, SPINLOCK_DEFAULT_VALUE), m_InSchedList(false), m_InProcList(false), m_deleteProp(false, false, true, false, -1, 0), m_blockedSignals{}, m_pendingSignals{}, m_returnSignals{}, m_hasReturnSignalMask(false), m_signalLock(SPINLOCK_DEFAULT_VALUE) {
    sleepRemainingTime = 0;
    yieldCallback = {nullptr, nullptr};
    m_InSchedList = false;
    m_InProcList = false;

}

Thread::Thread(ThreadEntryPoint entryPoint, Process* parent, uint64_t tid) : isSleeping(false), eventLock(SPINLOCK_DEFAULT_VALUE), eventWaitActive(false), activeEventNodes(nullptr), blocked(false), m_EntryPoint(entryPoint), m_Parent(parent), m_TID(tid), m_Stack(0), m_OriginalStack(0), m_KernelStack(0), m_ThreadListData{nullptr, nullptr}, m_ProcThreadListData{nullptr, nullptr}, m_TimeRemaining(0), m_CPUInfo(nullptr, SPINLOCK_DEFAULT_VALUE), m_InSchedList(false), m_InProcList(false), m_deleteProp(false, false, true, false, -1, 0), m_blockedSignals{}, m_pendingSignals{}, m_returnSignals{}, m_hasReturnSignalMask(false), m_signalLock(SPINLOCK_DEFAULT_VALUE) {
    sleepRemainingTime = 0;
    yieldCallback = {nullptr, nullptr};

    m_InSchedList = false;
    m_InProcList = false;
}

Thread::~Thread() {

}

bool Thread::Init() {
    if (m_Parent == nullptr)
        return false;

    return CreateStacks();
}

bool Thread::Init(ThreadEntryPoint entryPoint, Process* parent, uint64_t tid) {
    m_EntryPoint = entryPoint;
    m_Parent = parent;
    m_TID = tid;
    m_Stack = 0;
    return Init();
}

bool Thread::Delete() {
    if (m_Parent == nullptr)
        return false;

    VMM::VMM* vmm = m_Parent->GetVMM();
    if (vmm == nullptr)
        return false;

    if (!VMM::g_KVMM->FreePages(reinterpret_cast<void*>(m_KernelStack - KERNEL_STACK_SIZE)))
        return false;

    if (m_Parent->GetMode() == ProcessMode::USER && !vmm->FreePages(reinterpret_cast<void*>(m_OriginalStack - DEFAULT_USER_STACK_SIZE)))
        return false;

    if (blockedFutex != nullptr)
        blockedFutex->Remove(this, FutexWakeReason::Interrupted);

    m_Stack = 0;
    m_OriginalStack = 0;
    m_KernelStack = 0;
    return true;
}

bool Thread::ExitCurrentThread(uint64_t code, bool deleteThis, bool deleteParent, bool removeProc) {
    int exitIntState = Processor::DisableInterrupts();
    Thread* thread = Scheduler::RemoveCurrentThread(true);
    if (thread == nullptr) {
        Processor::EnableInterrupts(exitIntState);
        return false;
    }
    // Clear any pending yield callback to prevent use-after-free when thread is deleted
    thread->yieldCallback = {};
    thread->m_deleteProp = {deleteThis, deleteParent, removeProc, true, exitIntState, code};
    Scheduler::ProcessorState* state = GetCurrentProcessorState();
    Processor::SwapStack(Thread_ExitHelper, thread, state->kernelStack);
    Processor::EnableInterrupts(exitIntState);
    return false;
}

Thread* Thread::GetCurrentThread() {
    int intState = Processor::DisableInterrupts();
    Scheduler::ProcessorState* state = GetCurrentProcessorState();
    Thread* thread = state->currentThread;
    Processor::EnableInterrupts(intState);
    return thread;
}

Thread* Thread::CreateKernelThread(ThreadEntryPoint entry) {
    Thread* t = new Thread(entry, g_KProcess);
    if (!t->Init()) {
        delete t;
        return nullptr;
    }
    g_KProcess->AddThread(t);
    Scheduler::ScheduleThread(t);
    return t;
}

[[noreturn]] void Thread::ExitCurrentKernelThread() {
    ExitCurrentThread(0, true, false, false);
    PANIC("Failed to exit current kernel thread");
}

void Thread::SetEntryPoint(ThreadEntryPoint entryPoint) {
    m_EntryPoint = entryPoint;
}

ThreadEntryPoint Thread::GetEntryPoint() const {
    return m_EntryPoint;
}

void Thread::SetParent(Process* parent) {
    m_Parent = parent;
}

Process* Thread::GetParent() const {
    return m_Parent;
}

void Thread::SetTID(uint64_t tid) {
    m_TID = tid;
}

uint64_t Thread::GetTID() const {
    return m_TID;
}

void Thread::SetRegisters(CPU_Registers& registers) {
    memcpy(&m_Registers, &registers, sizeof(CPU_Registers));
}

const CPU_Registers& Thread::GetRegisters() const {
    return m_Registers;
}

CPU_Registers& Thread::GetMutableRegisters() {
    return m_Registers;
}

CPU_ExtraContext* Thread::GetExtraContext() {
    return &m_extraContext;
}

bool Thread::CreateStacks() {
    if (m_Parent == nullptr)
        return false;

    VMM::VMM* vmm = m_Parent->GetVMM();
    if (vmm == nullptr)
        return false;

    void* stack = VMM::g_KVMM->AllocateAnonPages(DIV_ROUNDUP(KERNEL_STACK_SIZE, PAGE_SIZE), VMM::DEFAULT_KALLOC_PHYS_FLAGS);
    if (stack == nullptr)
        return false;
    m_KernelStack = reinterpret_cast<uint64_t>(stack) + KERNEL_STACK_SIZE;

    if (m_Parent->GetMode() == ProcessMode::USER) {
        stack = vmm->AllocateAnonPages(DIV_ROUNDUP(DEFAULT_USER_STACK_SIZE, PAGE_SIZE), VMM::DEFAULT_ALLOC_FLAGS);
        if (stack == nullptr)
            return false;
        m_Stack = reinterpret_cast<uint64_t>(stack) + DEFAULT_USER_STACK_SIZE;
    } else
        m_Stack = m_KernelStack;

    m_OriginalStack = m_Stack;

    return true;
}

void Thread::SetStack(uint64_t stack) {
    m_Stack = stack;
}

uint64_t Thread::GetStack() const {
    return m_Stack;
}

void Thread::SetKernelStack(uint64_t stack) {
    m_KernelStack = stack;
}

uint64_t Thread::GetKernelStack() const {
    return m_KernelStack;
}

uint64_t Thread::GetOriginalStack() const {
    return m_OriginalStack;
}

void Thread::SetThreadListData(ThreadListItemInternalData& data) {
    m_ThreadListData = data;
}

void Thread::SetInSchedList(bool inList) {
    m_InSchedList = inList;
}

bool Thread::IsInSchedList() const {
    return m_InSchedList;
}

void Thread::SetInProcList(bool inList) {
    m_InProcList = inList;
}

bool Thread::IsInProcList() const {
    return m_InProcList;
}

ThreadListItemInternalData& Thread::GetThreadListData() {
    return m_ThreadListData;
}

void Thread::SetProcThreadListData(ThreadListItemInternalData& data) {
    m_ProcThreadListData = data;
}

ThreadListItemInternalData& Thread::GetProcThreadListData() {
    return m_ProcThreadListData;
}

void Thread::SetTimeRemaining(uint64_t timeRemaining) {
    m_TimeRemaining = timeRemaining;
}

uint64_t Thread::GetTimeRemaining() const {
    return m_TimeRemaining;
}

Thread::CPUInfo* Thread::GetCPUInfo() {
    return &m_CPUInfo;
}

void Thread::SetDeleteProp(bool deleteSelf, bool deleteParent) {
    m_deleteProp.deleteThis = deleteSelf;
    m_deleteProp.deleteParent = deleteParent;
}

bool Thread::ShouldDelete() const {
    return m_deleteProp.deleteThis;
}

bool Thread::ShouldDeleteParent() const {
    return m_deleteProp.deleteParent;
}

bool Thread::ShouldRemoveProc() const {
    return m_deleteProp.removeProc;
}

bool Thread::PendingDelete() const {
    return m_deleteProp.pendingDelete;
}

int64_t Thread::GetIntState() const {
    return m_deleteProp.intState;
}

uint64_t Thread::GetExitCode() const {
    return m_deleteProp.exitCode;
}

bool Thread::Fork(Thread* other, uint64_t newReturnValue, CPU_Registers* regs) {
    // start with the stacks, then copy everything else
    if (m_Parent == nullptr)
        return false;

    VMM::VMM* vmm = m_Parent->GetVMM();
    if (vmm == nullptr)
        return false;

    // Need to create a new kernel stack as it is kernel address space
    void* stack = VMM::g_KVMM->AllocateAnonPages(DIV_ROUNDUP(KERNEL_STACK_SIZE, PAGE_SIZE), VMM::DEFAULT_KALLOC_PHYS_FLAGS);
    if (stack == nullptr)
        return false;
    m_KernelStack = reinterpret_cast<uint64_t>(stack) + KERNEL_STACK_SIZE;

    // Don't need to create a new user stack as the entire user address space is duplicated
    m_Stack = other->m_Stack;
    m_OriginalStack = other->m_OriginalStack;

    m_EntryPoint = other->m_EntryPoint;
    m_TimeRemaining = 0;
    blocked = false;
    
    memcpy(&m_deleteProp, &other->m_deleteProp, sizeof(m_deleteProp));

    memcpy(&m_blockedSignals, &other->m_blockedSignals, sizeof(sigset_t));

    int state = Processor::DisableInterrupts();
    Processor* proc = GetCurrentProcessor();
    proc->SaveExtraContext(&other->m_extraContext);
    proc->InitExtraContext(&m_extraContext);
    proc->CopyExtraContext(&m_extraContext, &other->m_extraContext);
    Processor::EnableInterrupts(state);
    
    PageMapper* pageMapper = vmm->GetPageMapper();
    Processor::ForkRegisters(&m_Registers, regs, 0, pageMapper->GetPageTable());
    runMapper = pageMapper;

    return true;
}

int Thread::RaiseSignal(int signal, bool synchronous) {
    if (signal == 0 || signal >= NSIG)
        return -EINVAL;

    assert(m_Parent != nullptr);
    int state = Processor::DisableInterrupts();
    m_Parent->AcquireSignalLock();
    spinlock_acquire(&m_signalLock);

    if (synchronous) { // force the signal
        sigaction_t* act = m_Parent->GetSignalAction(signal);
        if (act->address == SIG_IGN || SIGNAL_GET(&m_blockedSignals, signal) > 0) {
            act->address = SIG_DFL;
            SIGNAL_CLEAR(&m_blockedSignals, signal);
        }
    }

    SIGNAL_SET(&m_pendingSignals, signal);
    sigaction_t* act = m_Parent->GetSignalAction(signal);
    void* addr = act->address;
    bool notIgnored = addr != SIG_IGN && (addr != SIG_DFL || g_signalDefaultActions[signal] != SIGACTION_IGN);
    bool wake = signal == SIGKILL || signal == SIGSTOP || (SIGNAL_GET(&m_blockedSignals, signal) == 0 && notIgnored);
    if (!wake && !notIgnored)
        SIGNAL_CLEAR(&m_pendingSignals, signal);

    spinlock_release(&m_signalLock);
    m_Parent->ReleaseSignalLock();

    if (wake) {
        if (blockedFutex != nullptr)
            blockedFutex->Remove(this, FutexWakeReason::Interrupted);
        spinlock_acquire(&eventLock);
        WakeFromEventWait();
        spinlock_release(&eventLock);
    }
    
    Processor::EnableInterrupts(state);
    return 0;
}

int Thread::CheckSignals() {
    while (true) {
        if (m_Parent->GetState() == ProcessState::STOPPED)
            WaitWhileStopped();

        int state = Processor::DisableInterrupts();
        sigset_t pending;
        GetPendingSignals(&pending); // Uses locks internally

        int signum = 0;
        if (SIGNAL_GET(&pending, SIGKILL) > 0)
            signum = SIGKILL;
        else {
            for (int i = 1; i < NSIG; i++) {
                if (SIGNAL_GET(&m_blockedSignals, i) == 0 && SIGNAL_GET(&pending, i) > 0) {
                    signum = i;
                    break;
                }
            }
        }

        if (signum != 0) {
            m_Parent->AcquireSignalLock();
            AcquireSignalLock();
            if (SIGNAL_GET(&m_pendingSignals, signum) > 0)
                SIGNAL_CLEAR(&m_pendingSignals, signum);
            else
                SIGNAL_CLEAR(&m_Parent->GetPendingSignals(), signum);
            ReleaseSignalLock();
            m_Parent->ReleaseSignalLock();
        }
        Processor::EnableInterrupts(state);

        if (signum == 0)
            return 0;

        void* handler = m_Parent->GetSignalAction(signum)->address;
        if (handler == SIG_IGN)
            continue;

        if (handler != SIG_DFL)
            return signum;

        switch (g_signalDefaultActions[signum]) {
        case SIGACTION_TERM:
        case SIGACTION_CORE:
            ExitCurrentThread(signum, true, m_Parent->GetMainThread() == this, true);
            continue;
        case SIGACTION_STOP:
            if (signum != SIGSTOP && Scheduler::IsProcessGroupOrphaned(m_Parent->GetPGID(), m_Parent->GetSID()))
                continue;
            m_Parent->Stop(signum);
            WaitWhileStopped();
            continue;
        default:
            continue;
        }

    }
}

int Thread::DispatchSignals(CPU_Registers* regs, CPU_ExtraContext* extra) {
    if (regs == nullptr || extra == nullptr || m_Parent == nullptr)
        return -EINVAL;

    // CheckSignals can block, so the registers must be saved
    CPU_Registers userRegs;
    memcpy(&userRegs, regs, sizeof(CPU_Registers));
    int signum = CheckSignals(); // CheckSignals returns the signal number if a user handler needs to be invoked
    memcpy(regs, &userRegs, sizeof(CPU_Registers));

    if (signum <= 0)
        return 0; // no userspace frame needs to be built

    sigaction_t* act = m_Parent->GetSignalAction(signum);
    if (act == nullptr)
        return -EINVAL;

    sigset_t oldBlocked;
    if (m_hasReturnSignalMask) {
        oldBlocked = m_returnSignals;
        m_hasReturnSignalMask = false;
    } else
        oldBlocked = m_blockedSignals;

    sigset_t newBlocked = m_blockedSignals;

    // Apply action's specific mask to the thread while running the handler
    for (int i = 1; i < NSIG; i++) {
        if (SIGNAL_GET(&act->mask, i) > 0)
            SIGNAL_SET(&newBlocked, i);
    }

    // Block the current signal during execution unless SA_NODEFER is specified
    if ((act->flags & SA_NODEFER) == 0)
        SIGNAL_SET(&newBlocked, signum);

    int rc = -ENOSYS;

#ifdef __x86_64__
    rc = x86_64_SetupSignalFrame(m_Parent, regs, extra, act, &oldBlocked, signum);
#endif /* __x86_64__ */

    if (rc != 0) {
        ExitCurrentThread(SIGSEGV, true, m_Parent->GetMainThread() == this, true);
        return -EFAULT;
    }

    ChangeSignalMask(SIG_SETMASK, &newBlocked, nullptr);

    // Reset signal action to default if requested
    if ((act->flags & SA_RESETHAND) > 0) {
        sigaction_t defAct;
        memset(&defAct, 0, sizeof(sigaction_t));
        defAct.address = SIG_DFL;
        m_Parent->SetSignalAction(signum, &defAct, nullptr);
    }

    return signum;
}

int Thread::RestoreSignalContext(CPU_Registers* regs, CPU_ExtraContext* extra) {
    if (regs == nullptr || extra == nullptr)
        return -EINVAL;

#ifdef __x86_64__
    uint64_t frameAddr = regs->RSP;

    x86_64_SignalFrame* kFrame = static_cast<x86_64_SignalFrame*>(__builtin_alloca(x86_64_SignalFrameSize()));
    int rc = x86_64_ReadSignalFrame(m_Parent, frameAddr, kFrame);
    if (rc != 0)
        return rc;

    Processor::DisableInterrupts();
    sigset_t restoredMask;
    x86_64_ApplySignalFrame(kFrame, regs, extra, &restoredMask);
    ChangeSignalMask(SIG_SETMASK, &restoredMask, nullptr);
    return ESUCCESS;
#else
    return -ENOSYS;
#endif /* __x86_64__ */
}

void Thread::ChangeSignalMask(int how, sigset_t* newSet, sigset_t* oldSet) {
    int state = Processor::DisableInterrupts();
    spinlock_acquire(&m_signalLock);

    if (oldSet != nullptr)
        *oldSet = m_blockedSignals;

    if (newSet != nullptr) {
        switch (how) {
        case SIG_BLOCK:
        case SIG_UNBLOCK: {
            for (int i = 1; i < NSIG; i++) {
                if (SIGNAL_GET(newSet, i) == 0)
                    continue;

                if (how == SIG_BLOCK && SIGNAL_GET(&m_blockedSignals, i) == 0)
                    SIGNAL_SET(&m_blockedSignals, i);
                else if (how == SIG_UNBLOCK && SIGNAL_GET(&m_blockedSignals, i) > 0)
                    SIGNAL_CLEAR(&m_blockedSignals, i);
            }
            break;
        }
        case SIG_SETMASK: {
            m_blockedSignals = *newSet;
            break;
        }
        }
    }

    spinlock_release(&m_signalLock);
    Processor::EnableInterrupts(state);
}

void Thread::GetPendingSignals(sigset_t* set) {
    assert(m_Parent != nullptr);
    int state = Processor::DisableInterrupts();
    m_Parent->AcquireSignalLock();
    spinlock_acquire(&m_signalLock);

    sigset_t& parentPending = m_Parent->GetPendingSignals();

    memset(set, 0, sizeof(sigset_t));

    for (int i = 1; i < NSIG; i++) {
        if (SIGNAL_GET(&parentPending, i) > 0)
            SIGNAL_SET(set, i);

        if (SIGNAL_GET(&m_pendingSignals, i) > 0)
            SIGNAL_SET(set, i);
    }

    spinlock_release(&m_signalLock);
    m_Parent->ReleaseSignalLock();
    Processor::EnableInterrupts(state);
}

void Thread::SetReturnSignalMask(sigset_t *mask) {
    spinlock_acquire(&m_signalLock);
    memcpy(&m_returnSignals, mask, sizeof(sigset_t));
    m_hasReturnSignalMask = true;
    spinlock_release(&m_signalLock);
}

sigset_t& Thread::GetBlockedSignals() {
    return m_blockedSignals;
}

sigset_t& Thread::GetPendingSignals() {
    return m_pendingSignals;
}

void Thread::AcquireSignalLock() {
    spinlock_acquire(&m_signalLock);
}

void Thread::ReleaseSignalLock() {
    spinlock_release(&m_signalLock);
}

bool Thread::HasPendingUnblockedSignals() {
    if (m_Parent == nullptr)
        return false;

    int state = Processor::DisableInterrupts();
    m_Parent->AcquireSignalLock();
    spinlock_acquire(&m_signalLock);

    sigset_t pending;
    sigset_t& parentPending = m_Parent->GetPendingSignals();

    memset(&pending, 0, sizeof(sigset_t));

    for (int i = 1; i < NSIG; i++) {
        if (SIGNAL_GET(&parentPending, i) > 0)
            SIGNAL_SET(&pending, i);

        if (SIGNAL_GET(&m_pendingSignals, i) > 0)
            SIGNAL_SET(&pending, i);
    }

    bool hasPending = false;
    for (int i = 1; i < NSIG; i++) {
        if (SIGNAL_GET(&m_blockedSignals, i) == 0 && SIGNAL_GET(&pending, i) > 0) {
            hasPending = true;
            break;
        }
    }

    spinlock_release(&m_signalLock);
    m_Parent->ReleaseSignalLock();
    Processor::EnableInterrupts(state);

    return hasPending;
}

bool Thread::TryClaimWake() {
    return __atomic_exchange_n(&blocked, false, __ATOMIC_ACQ_REL);
}

bool Thread::WakeFromEventWait() {
    if (!eventWaitActive || !TryClaimWake())
        return false;
    eventWaitActive = false;
    uint64_t rem = sleepRemainingTime;
    if (rem > 0 && rem != UINT64_MAX) {
        Scheduler::ProcessorState* ps = GetCPUInfo()->state;
        ps->sleepingThreads.lock();
        ps->sleepingThreads.remove(this);
        ps->sleepingThreads.unlock();
    }
    sleepRemainingTime = 0;
    yieldCallback = {};
    Scheduler::AddExistingThread(this);
    return true;
}

bool Thread::HasPendingKill() {
    if (m_Parent == nullptr)
        return false;
    int state = Processor::DisableInterrupts();
    m_Parent->AcquireSignalLock();
    spinlock_acquire(&m_signalLock);
    bool r = SIGNAL_GET(&m_pendingSignals, SIGKILL) > 0 || SIGNAL_GET(&m_Parent->GetPendingSignals(), SIGKILL) > 0;
    spinlock_release(&m_signalLock);
    m_Parent->ReleaseSignalLock();
    Processor::EnableInterrupts(state);
    return r;
}

void Thread::WaitWhileStopped() {
    while (m_Parent->GetState() == ProcessState::STOPPED) {
        if (HasPendingKill())
            return;

        EventWaitNode node = {};
        node.queue = &m_Parent->GetContinueQueue();
        node.requestedEvents = PROCESS_CONTINUE_EVENT;
        EventWaitNode* nodes[] = { &node };
        Event::RegisterWaitNodes(nodes, 1);
        if (m_Parent->GetState() == ProcessState::STOPPED)
            Event::BlockOnWaitNodes(nodes, 1, UINT64_MAX, true);
        Event::UnregisterWaitNodes(nodes, 1);
    }
    if (m_Parent->TakeContinueNotify())
        m_Parent->NotifyParentStateChange();
}

[[noreturn]] void Thread_ExitHelper(void* data) {
    Thread* thread = static_cast<Thread*>(data);
    if (!Scheduler::DeleteThread(thread))
        PANIC("Failed to delete thread on exit!");

    Scheduler::Yield(nullptr, false, nullptr, false);
    PANIC("Scheduler::Yield() returned!");
}
