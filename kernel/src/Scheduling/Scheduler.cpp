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
#include "Semaphore.hpp"
#include "Thread.hpp"
#include "ThreadList.hpp"

#include <assert.h>
#include <errno.h>
#include <spinlock.h>
#include <string.h>

#include <DataStructures/LinkedList.hpp>

#include <Memory/PageMapper.hpp>
#include <Memory/PagingUtil.hpp>
#include <Memory/VMM.hpp>

#include <HAL/HAL.hpp>
#include <HAL/Processor.hpp>
#include <HAL/Time.hpp>

#include <tty/TTY.hpp>

#ifdef __x86_64__
#include <arch/x86_64/Memory/PagingInit.hpp>
#include <arch/x86_64/Memory/PageMapper.hpp>

#include <arch/x86_64/Scheduling/Task.hpp>
#include <arch/x86_64/Scheduling/TaskUtil.hpp>
#endif

#define MAX_RUN_COUNT 2

namespace Scheduler {

    ProcessorState g_BSPState;

    AVLTree::IntrusiveTree<Process, Process::GetNodeOffset()> g_Processes;
    spinlock_t g_processLock;

    Process g_IdleProcess(ProcessMode::KERNEL, nullptr, 0);
    uint64_t g_LastPID = 0;
    uint64_t g_LastTID = 0;
    uint64_t g_isRunning = 0;
    spinlock_t g_ProcessorsLock = SPINLOCK_DEFAULT_VALUE;
    spinlock_t g_StealLock = SPINLOCK_DEFAULT_VALUE;
    uint64_t g_processorCount = 1;

    ThreadList g_deadThreads;
    Semaphore g_deadThreadsSemaphore(0, 1);

    void LockProcessList() {
        spinlock_acquire_int(&g_processLock);
    }

    void UnlockProcessList() {
        spinlock_release(&g_processLock);
    }

    [[noreturn]] void RunThread(Thread* thread, bool interrupt, bool noSignals) {
        Processor::DisableInterrupts();
        ProcessorState* state = GetCurrentProcessorState();
        Process* parent = thread->GetParent();
#ifdef __x86_64__
        x86_64_PageMapper::Activate(static_cast<x86_64_PageMapper*>(thread->runMapper), thread->GetRegisters().CR3);
#endif
        if (parent != nullptr && parent->GetMode() == ProcessMode::USER) {
            state->processor->SwitchKernelStack(thread->GetKernelStack());
            state->processor->RestoreExtraContext(thread->GetExtraContext());
#ifdef __x86_64__
            x86_64_SwitchTask(&thread->GetRegisters());
        } else if (interrupt)
            x86_64_SwitchTask(&thread->GetRegisters());
        else
            x86_64_KernelSwitchTask(&(thread->GetRegisters()));
#endif
    }

    void SaveThreadFromINT(Thread* thread, void* data) {
        ProcessorState* state = GetCurrentProcessorState();
        Process* parent = thread->GetParent();
        if (parent != nullptr && parent->GetMode() == ProcessMode::USER)
            state->processor->SaveExtraContext(thread->GetExtraContext());
#ifdef __x86_64__
        x86_64_CopyFromISRFrame((x86_64_ISR_Frame*)data, &(thread->GetMutableRegisters()));
#endif
    }


    void AddProcessor(ProcessorState* processor) {
        // use BSP state as a list head
        ProcessorState* head = &g_BSPState;

        spinlock_acquire(&g_ProcessorsLock);

        while (head->next != nullptr)
            head = head->next;

        head->next = processor;
        processor->prev = head;
        processor->next = nullptr;

        processor->id = head->id + 1;
        processor->isIdle = 0;
        processor->startAllowed = 0;
        memset(processor->runCounts, 0, sizeof(processor->runCounts));
        processor->currentThread = nullptr;
        processor->activeMapper = nullptr;
        memset(&(processor->registers), 0, sizeof(processor->registers));

        g_processorCount++;

        spinlock_release(&g_ProcessorsLock);
    }

    ProcessorState* GetProcessor(uint64_t id) {
        spinlock_acquire(&g_ProcessorsLock);
        ProcessorState* head = &g_BSPState;
        while (head != nullptr) {
            if (head->id == id) {
                spinlock_release(&g_ProcessorsLock);
                return head;
            }
            head = head->next;
        }
        spinlock_release(&g_ProcessorsLock);
        return nullptr;
    }

    void RemoveProcessor(uint64_t id) {
        ProcessorState* head = &g_BSPState;
        spinlock_acquire(&g_ProcessorsLock);
        while (head != nullptr) {
            if (head->id == id) {
                if (head->prev != nullptr)
                    head->prev->next = head->next;
                if (head->next != nullptr)
                    head->next->prev = head->prev;
                g_processorCount--;
                spinlock_release(&g_ProcessorsLock);
                return;
            }
            head = head->next;
        }
        spinlock_release(&g_ProcessorsLock);
    }

    uint64_t GetProcessorCount() {
        return g_processorCount;
    }

    void AddProcess(Process* process) {
        if (process->GetPID() < 0) {
            process->SetPID(__atomic_fetch_add(&g_LastPID, 1, __ATOMIC_ACQ_REL));
            if (process->GetPGID() == -1) {
                process->SetPGID(process->GetPID());
                process->SetSID(process->GetPID());
            }
        }

        LockProcessList();
        g_Processes.Insert(process, process->GetPID());
        UnlockProcessList();
    }

    Process* GetProcess(int64_t pid) {
        LockProcessList();
        Process* process = g_Processes.Find((uint64_t)pid);
        UnlockProcessList();
        return process;
    }

    void RemoveProcess(int64_t pid) {
        Process* process = GetProcess(pid);
        if (process == nullptr)
            return;
        LockProcessList();
        g_Processes.Remove(process);
        UnlockProcessList();
    }

    uint64_t AssignTID() {
        return __atomic_fetch_add(&g_LastTID, 1, __ATOMIC_ACQ_REL);
    }

    bool CanSignalProcess(Process* sender, Process* target, int signal) {
        if (sender == nullptr)
            return true;
        const Credential& s = sender->GetCred();
        const Credential& t = target->GetCred();
        if (s.euid == 0)
            return true;
        if (signal == SIGCONT && sender->GetSID() == target->GetSID())
            return true;
        return s.uid == t.uid || s.uid == t.suid || s.euid == t.uid || s.euid == t.suid;
    }

    int SignalProcessGroup(int64_t pgid, int signal, Process* sender) {
        if (pgid <= 0)
            return -EINVAL;

        int found = 0;
        int permitted = 0;
        int n = 0;
        constexpr int MAXP = 64;
        int64_t pids[MAXP];

        LockProcessList();
        g_Processes.ForEach([&](int64_t pid, Process* p) -> bool {
            if (p->GetPGID() != pgid || p->GetState() == ProcessState::ZOMBIE)
                return true;
            found++;
            if (!CanSignalProcess(sender, p, signal))
                return true;
            permitted++;
            if (n < MAXP)
                pids[n++] = pid;
            return true;
        });
        UnlockProcessList();

        if (signal != 0) {
            for (int i = 0; i < n; i++) {
                Process* p = GetProcess(pids[i]);
                if (p != nullptr)
                    p->RaiseSignal(signal);
            }
        }

        if (found == 0)
            return -ESRCH;
        if (permitted == 0)
            return -EPERM;
        return 0;
    }

    bool ProcessGroupExists(int64_t pgid, int64_t sid) {
        bool exists = false;
        LockProcessList();
        g_Processes.ForEach([&](int64_t, Process* p) -> bool {
            if (p->GetPGID() == pgid && p->GetState() != ProcessState::ZOMBIE && (sid == -1 || p->GetSID() == sid)) {
                exists = true;
                return false;
            }
            return true;
        });
        UnlockProcessList();
        return exists;
    }

    void SetSessionTTY(int64_t sid, TTY* tty) {
        LockProcessList();
        g_Processes.ForEach([&](int64_t, Process* p) -> bool {
            if (p->GetSID() == sid)
                p->SetControllingTTY(tty);
            return true;
        });
        UnlockProcessList();
    }

    static inline bool IsDead(Process* p) {
        return p->GetState() == ProcessState::ZOMBIE || p->IsExiting();
    }

    static bool IsGroupOrphanedLocked(int64_t pgid, int64_t sid) {
        int64_t ppids[32];
        int n = 0;
        bool overflow = false;
        g_Processes.ForEach([&](int64_t, Process* p) -> bool {
            if (p->GetPGID() != pgid || IsDead(p))
                return true;
            if (n == 32) {
                overflow = true;
                return false;
            }
            ppids[n++] = p->GetPPID();
            return true;
        });
        if (overflow)
            return false;

        bool orphaned = true;
        g_Processes.ForEach([&](int64_t, Process* q) -> bool {
            if (IsDead(q) || q->GetPGID() == pgid || q->GetSID() != sid)
                return true;
            for (int i = 0; i < n; i++) {
                if (ppids[i] == q->GetPID()) {
                    orphaned = false;
                    return false;
                }
            }
            return true;
        });
        return orphaned;
    }

    bool IsProcessGroupOrphaned(int64_t pgid, int64_t sid) {
        LockProcessList();
        bool r = IsGroupOrphanedLocked(pgid, sid);
        UnlockProcessList();
        return r;
    }

    int SnapshotOrphanCandidates(Process* subject, OrphanCandidate* out, int max) {
        int64_t sid = subject->GetSID();
        int64_t ownPGID = subject->GetPGID();
        int n = 0;
        auto add = [&](int64_t pgid) {
            for (int i = 0; i < n; i++)
                if (out[i].pgid == pgid)
                    return;
            if (n < max)
                out[n++] = { pgid, sid, false };
        };

        LockProcessList();
        add(ownPGID);
        g_Processes.ForEach([&](int64_t, Process* p) -> bool {
            if (p != subject && p->GetPPID() == subject->GetPID() && !IsDead(p) && p->GetSID() == sid)
                add(p->GetPGID());
            return true;
        });
        for (int i = 0; i < n; i++)
            out[i].wasOrphaned = IsGroupOrphanedLocked(out[i].pgid, out[i].sid);
        UnlockProcessList();
        return n;
    }

    void CheckOrphanTransitions(const OrphanCandidate* c, int n) {
        for (int i = 0; i < n; i++) {
            if (c[i].wasOrphaned)
                continue;
            bool now, hasStopped = false;
            LockProcessList();
            now = IsGroupOrphanedLocked(c[i].pgid, c[i].sid);
            if (now) {
                g_Processes.ForEach([&](int64_t, Process* p) -> bool {
                    if (p->GetPGID() == c[i].pgid && !IsDead(p) && p->GetState() == ProcessState::STOPPED) {
                        hasStopped = true;
                        return false;
                    }
                    return true;
                });
            }
            UnlockProcessList();
            if (now && hasStopped) {
                SignalProcessGroup(c[i].pgid, SIGHUP);
                SignalProcessGroup(c[i].pgid, SIGCONT);
            }
        }
    }

    void ReparentChildren(Process* dying) {
        const int64_t initPID = 1;
        if (dying->GetPID() == initPID)
            return;
        bool zombies = false;
        LockProcessList();
        g_Processes.ForEach([&](int64_t, Process* p) -> bool {
            if (p != dying && p->GetPPID() == dying->GetPID()) {
                p->SetPPID(initPID);
                if (p->GetState() == ProcessState::ZOMBIE)
                    zombies = true;
            }
            return true;
        });
        UnlockProcessList();
        if (zombies) {
            Process* init = GetProcess(initPID);
            if (init != nullptr)
                init->GetChildWaitQueue().Trigger(PROCESS_EXIT_EVENT);
        }
    }

    void ScheduleThread(Thread* thread, ProcessorState* state) {
        Process* process = thread->GetParent();
        if (process == nullptr)
            return;

        uint64_t nice = process->GetNice();
        if (nice >= NICE_LEVELS)
            return;

        thread->SetTimeRemaining(DEFAULT_TIMESLICE);
        thread->sleepRemainingTime = 0;

        PageMapper* mapper = g_KPageMapper;
        VMM::VMM* vmm = process->GetVMM();
        if (vmm != nullptr) {
            PageMapper* temp = vmm->GetPageMapper();
            if (temp != nullptr)
                mapper = temp;
        }

#ifdef __x86_64__
        x86_64_SetThreadRegisters(&(thread->GetMutableRegisters()), thread->GetStack(), thread->GetEntryPoint(), process->GetMode(), mapper);
#endif
        thread->runMapper = mapper;

        if (process->GetMode() == ProcessMode::USER)
            GetCurrentProcessorState()->processor->InitExtraContext(thread->GetExtraContext());

        if (state == nullptr)
            state = GetCurrentProcessorState();

        ThreadList& list = state->threads[nice];
        list.lock();
        spinlock_acquire(&thread->GetCPUInfo()->lock);
        thread->GetCPUInfo()->state = state;
        spinlock_release(&thread->GetCPUInfo()->lock);
        list.pushBack(thread);
        list.unlock();
    }

    bool AddExistingThread(Thread* thread) {
        Process* process = thread->GetParent();
        if (process == nullptr)
            return false;

        uint64_t nice = process->GetNice();
        if (nice >= NICE_LEVELS)
            return false;

        ProcessorState* state = GetCurrentProcessorState();
        if (state == nullptr)
            return false;

        thread->SetTimeRemaining(DEFAULT_TIMESLICE);
        thread->sleepRemainingTime = 0;

        ThreadList& list = state->threads[nice];
        list.lock();
        spinlock_acquire(&thread->GetCPUInfo()->lock);
        thread->GetCPUInfo()->state = state;
        spinlock_release(&thread->GetCPUInfo()->lock);
        // Clear the thread's link pointers before adding to ensure clean state
        ThreadListItemInternalData cleanData = {nullptr, nullptr};
        thread->SetThreadListData(cleanData);
        list.pushBack(thread);
        list.unlock();

        return true;
    }

    void CreateIdleThread() {
        ProcessorState* state = GetCurrentProcessorState();
        if (state == nullptr)
            return;

        if (state->id == g_BSPState.id)
            g_IdleProcess.SetVMM(VMM::g_KVMM);

        Thread* thread = new Thread({IdleTask, nullptr}, &g_IdleProcess, AssignTID());
        if (!thread->Init()) {
            delete thread;
            return;
        }

        thread->GetCPUInfo()->state = state;

#ifdef __x86_64__
        x86_64_SetThreadRegisters(&(thread->GetMutableRegisters()), thread->GetStack(), thread->GetEntryPoint(), ProcessMode::KERNEL, g_KPageMapper);
#endif

        spinlock_acquire(&state->lock);
        state->idleThread = thread;
        spinlock_release(&state->lock);
    }

    Thread* RemoveCurrentThread(bool lock) {
        ProcessorState* state = GetCurrentProcessorState();
        if (lock)
            spinlock_acquire(&state->lock);
        Thread* thread = state->currentThread;
        state->currentThread = nullptr;
        if (lock)
            spinlock_release(&state->lock);
        return thread;
    }

    bool DeleteThread(Thread* thread) {
        g_deadThreads.lock();
        g_deadThreads.pushBack(thread);
        g_deadThreads.unlock();
        g_deadThreadsSemaphore.Signal();
        return true;
    }

    void SleepCurrentThread(uint64_t ms) {
        if (ms == 0)
            return;
        int intState = Processor::DisableInterrupts();
        Thread* thread = RemoveCurrentThread(true);
        if (thread == nullptr) {
            Processor::EnableInterrupts(intState);
            return;
        }

        spinlock_acquire(&thread->eventLock);
        thread->sleepRemainingTime = ms;
        thread->isSleeping = true;
        thread->yieldCallback = {[](Thread*, void* data) -> void {
            spinlock_release((spinlock_t*)data);
        }, &thread->eventLock};
        __atomic_store_n(&thread->blocked, true, __ATOMIC_RELEASE);

        Scheduler_SaveAndYield(thread);
        Processor::EnableInterrupts(intState);
    }

    void TimerTick(uint64_t msSinceLast, void* data) {
        ProcessorState* state = GetCurrentProcessorState();
        if (state == nullptr)
            return;

        if (state->startAllowed == 0)
            return;

        state->sleepingThreads.lock();
        state->sleepingThreads.Enumerate([](Thread* thread, void* data) -> ThreadList::IteratorDecision {
            uint64_t msSinceLast = *static_cast<uint64_t*>(data);
            ProcessorState* state = GetCurrentProcessorState();
            if (msSinceLast >= thread->sleepRemainingTime) {
                if (!thread->TryClaimWake())
                    return ThreadList::IteratorDecision::Continue;

                thread->sleepRemainingTime = 0;
                thread->isSleeping = false;
                state->sleepingThreads.remove(thread);

                int oldNice = thread->GetParent()->GetNice();

                ThreadList& list = state->threads[oldNice];
                list.lock();
                list.pushBack(thread);
                list.unlock();
            } else
                thread->sleepRemainingTime -= msSinceLast;
            return ThreadList::IteratorDecision::Continue;
        }, &msSinceLast);
        state->sleepingThreads.unlock();

        int oldNice = -1;
        
        Thread* oldThread = state->currentThread;
        if (oldThread != nullptr) {
            SaveThreadFromINT(oldThread, data);
            uint64_t timeRemaining = oldThread->GetTimeRemaining();
            if (msSinceLast >= timeRemaining)
                oldThread->SetTimeRemaining(0);
            else
                oldThread->SetTimeRemaining(timeRemaining - msSinceLast);
            if (oldThread->GetTimeRemaining() > 0 && state->isIdle == 0)
                return;

            if (state->isIdle == 0) {
                oldNice = oldThread->GetParent()->GetNice();

                ThreadList& list = state->threads[oldNice];
                list.lock();
                list.pushBack(oldThread);
                list.unlock();
            }
            state->currentThread = nullptr;
        }

        PickNext(false);

        if (state->currentThread == nullptr)
            PANIC("Scheduler: Nothing to run on timer tick");

        state->currentThread->SetTimeRemaining(DEFAULT_TIMESLICE);

        HAL_EndTimerTick();
        RunThread(state->currentThread, true);
    }

    bool SaveOnInt(void *data) {
        ProcessorState* state = GetCurrentProcessorState();
        if (state == nullptr || state->currentThread == nullptr)
            return false;
        SaveThreadFromINT(state->currentThread, data);
        return true;
    }

    struct YieldData {
        void* data;
        Thread* oldThread;
    };

    void Yield_Internal(uint64_t, void*);

    void Yield(Thread* oldThread, bool forceSwitch, void* data, bool swapStack) {
        ProcessorState* state = GetCurrentProcessorState();
        YieldData d = {data, oldThread};
        if (swapStack)
            Processor::SwapStackWithReturn(&Yield_Internal, forceSwitch, &d, state->kernelStack);
        else
            Yield_Internal(forceSwitch, &d);
    }

    void Yield_Internal(uint64_t forceSwitchInt, void* fullData) {
        Processor::DisableInterrupts();
        ProcessorState* state = GetCurrentProcessorState();
        assert(state != nullptr);

        YieldData* d = static_cast<YieldData*>(fullData);
        bool forceSwitch = forceSwitchInt > 0;
        Thread* oldThread = d->oldThread;
        void* data = d->data;

        __asm__ volatile ("" ::: "memory");

        spinlock_acquire(&state->lock);

        if (oldThread != nullptr) {
            Thread::YieldCallback cb = oldThread->yieldCallback;
            oldThread->yieldCallback = {};
            if (oldThread->sleepRemainingTime > 0 && oldThread->sleepRemainingTime != UINT64_MAX) {
                state->sleepingThreads.lock();
                state->sleepingThreads.pushBack(oldThread);
                state->sleepingThreads.unlock();
            }
            if (cb.func != nullptr)
                cb.func(oldThread, cb.data);
            oldThread = nullptr;
        } else {
            oldThread = state->currentThread;
            if (oldThread != nullptr && forceSwitch) {
                if (data != nullptr)
                    SaveThreadFromINT(oldThread, data);

                int oldNice = oldThread->GetParent()->GetNice();
                ThreadList& list = state->threads[oldNice];
                list.lock();
                list.pushBack(oldThread);
                list.unlock();
                state->currentThread = nullptr;
            }
        }

        if (oldThread == nullptr || forceSwitch)
            PickNext(false);

        if (state->currentThread == nullptr) {
            // No thread was selected to run; release the lock and panic.
            spinlock_release(&(state->lock));
            PANIC("Scheduler::Yield: Nothing to run!");
        }

        state->currentThread->SetTimeRemaining(DEFAULT_TIMESLICE);

        spinlock_release(&(state->lock));
        RunThread(state->currentThread, data != nullptr);
    }

    void PickNext(bool lockState) { // the actual algorithm
        ProcessorState* state = GetCurrentProcessorState();
        if (state == nullptr)
            return;

        Thread* thread = nullptr;
        int nice = -1;
        int lastNice = -1;
        
        // go forwards through nice levels
        for (int i = 0; i < NICE_LEVELS; i++) {
            ThreadList& list = state->threads[i];
            list.lock();
            if (list.getCount() == 0 || (state->runCounts[i] >= MAX_RUN_COUNT && i != 0 && thread != nullptr)) {
                list.unlock();
                continue;
            }
            
            if (thread != nullptr)
                state->threads[nice].unlock();
            else if (state->runCounts[i] >= MAX_RUN_COUNT)
                state->runCounts[i] = 0;
            thread = list.getHead();
            nice = i;
        }

        lastNice = nice;

        bool normal = true;
        bool idle = false;

        if (thread == nullptr) {
            thread = StealThreadFromOther(state, &nice);
            if (thread == nullptr) {
                thread = state->idleThread;
                idle = true;
            } else {
                Thread::CPUInfo* info = thread->GetCPUInfo(); // already locked by above function
                info->state = state;
                spinlock_release(&info->lock);
            }
            if (thread == nullptr)
                PANIC("Scheduler: Nothing to run on current CPU");
            normal = false;
        }
        
        if (!idle && nice >= 0)
            state->runCounts[nice]++;
        if (normal)
            state->threads[nice].popFront();
        if (lastNice >= 0)
            state->threads[lastNice].unlock();

        for (int i = nice + 1; i < NICE_LEVELS; i++) {
            if (state->runCounts[i] >= MAX_RUN_COUNT)
                state->runCounts[i] = 0;
        }

        if (lockState)
            spinlock_acquire(&(state->lock));

        state->isIdle = thread == state->idleThread ? 1 : 0;

        state->currentThread = thread;

        if (lockState)
            spinlock_release(&(state->lock));
    }

    Thread* StealThreadFromOther(ProcessorState* current, int* niceOut) {
        spinlock_acquire(&g_StealLock);
        ProcessorState* state;
        for (state = &g_BSPState; state != nullptr; state = state->next) {
            if (state->id == current->id)
                continue;
            
            Thread* thread = nullptr;
            int nice = -1;
            
            // go forwards through nice levels
            for (int i = 0; i < NICE_LEVELS; i++) {
                ThreadList& list = state->threads[i];
                list.lock();
                if (list.getCount() == 0 || (current->runCounts[i] >= MAX_RUN_COUNT && i != 0 && thread != nullptr)) {
                    list.unlock();
                    continue;
                }
                
                if (thread != nullptr)
                    state->threads[nice].unlock();
                else if (current->runCounts[i] >= MAX_RUN_COUNT)
                    current->runCounts[i] = 0;
                thread = list.getHead();
                nice = i;
            }

            if (thread != nullptr) {
                spinlock_acquire(&thread->GetCPUInfo()->lock);
                if (niceOut != nullptr)
                    *niceOut = nice;
                Thread* t2 = state->threads[nice].popFront();
                assert(t2 == thread);
                state->threads[nice].unlock();
                spinlock_release(&g_StealLock);
                return thread;
            } else if (nice >= 0)
                state->threads[nice].unlock();
        }
        spinlock_release(&g_StealLock);
        return nullptr;
    }

    void InitBSPState() {
        g_BSPState.self = &g_BSPState;
        g_BSPState.id = 0;
        g_BSPState.processor = g_BSP;
        g_BSPState.currentThread = nullptr;
        g_BSPState.activeMapper = nullptr;
        g_BSPState.isIdle = 0;
        g_BSPState.startAllowed = 0;
        for (uint32_t i = 0; i < NICE_LEVELS; i++)
            g_BSPState.runCounts[i] = 0;
    }

    ProcessorState* InitNewProcessor(Processor* proc) {
        ProcessorState* state = new ProcessorState();
        state->self = state;
        state->processor = proc;
        AddProcessor(state);
        return state;
    }

    [[noreturn]] void Start(bool AP) {
        PickNext();
        ProcessorState* current = GetCurrentProcessorState();
        assert(current != nullptr);

        if (!AP) {
            current->startAllowed = 1;
            g_isRunning = 1;

            ProcessorState* state = &g_BSPState;
            for (uint64_t i = 0; i < g_processorCount; i++, state = state->next) {
                if (state == nullptr)
                    break; // shouldn't happen, but just to be safe
                if (state->id == current->id)
                    continue;

                state->startAllowed = 1;
            }

        }

        RunThread(current->currentThread, false);
    }

    void WaitForStart(ProcessorState* state) {
        if (state == nullptr)
            state = GetCurrentProcessorState();

        while (state->startAllowed == 0)
            PAUSE();
    }

    bool isRunning() {
        return g_isRunning > 0;
    }

    [[noreturn]] void HandleDeadThreads(void*) {
        while (true) {
            Thread* thread = nullptr;
            while (true) {
                g_deadThreads.lock();
                thread = g_deadThreads.popFront();
                g_deadThreads.unlock();
                
                if (thread == nullptr)
                    break;

                Process* proc = thread->GetParent(); 
                bool shouldDeleteParent = thread->ShouldDeleteParent();
                bool shouldRemoveProc = thread->ShouldRemoveProc();
                bool shouldDelete = thread->ShouldDelete();
                bool finalExit = proc != nullptr && shouldDeleteParent && shouldRemoveProc;

                OrphanCandidate orphanCands[16];
                int orphanCount = 0;
                if (finalExit) {
                    orphanCount = SnapshotOrphanCandidates(proc, orphanCands, 16);
                    proc->MarkExiting();
                    RunProcessExitHooks(proc);
                }

                if (proc != nullptr) {
                    if (thread == proc->GetMainThread())
                        proc->SetExitStatus(thread->GetExitCode());
                    proc->RemoveThread(thread);
                    if (proc->GetMode() == ProcessMode::USER)
                        GetCurrentProcessor()->DestroyExtraContext(thread->GetExtraContext());
                }
                thread->Delete();

                if (shouldDelete)
                    delete thread;

                if (shouldDeleteParent) {
                    proc->Delete();

                    if (shouldRemoveProc) {
                        TTY* tty = proc->GetControllingTTY();
                        if (tty != nullptr && proc->GetPID() == proc->GetSID()) {
                            if (tty->GetSession() == proc->GetSID()) {
                                int64_t fg = tty->GetForegroundPGID();
                                if (fg > 0) {
                                    SignalProcessGroup(fg, SIGHUP);
                                    SignalProcessGroup(fg, SIGCONT);
                                }
                                tty->DetachSession();
                            }
                            SetSessionTTY(proc->GetSID(), nullptr);
                        }

                        ReparentChildren(proc);
                        CheckOrphanTransitions(orphanCands, orphanCount);

                        int64_t ppid = proc->GetPPID();
                        proc->SetState(ProcessState::ZOMBIE); // last use of proc: waitpid may free it from now on

                        Process* parent = GetProcess(ppid);
                        if (parent != nullptr) {
                            parent->GetChildWaitQueue().Trigger(PROCESS_EXIT_EVENT);
                            parent->RaiseSignal(SIGCHLD);
                        }
                    } else
                        delete proc; // execve
                }
            }
            g_deadThreadsSemaphore.Wait(); // nothing to delete, wait until next is ready
        }
    }

    namespace {
        constexpr size_t MAX_EXIT_HOOKS = 8;

        struct ExitHook {
            ProcessExitHookFunc fn;
            void* ctx;
        };

        ExitHook g_exitHooks[MAX_EXIT_HOOKS];
        spinlock_t g_exitHooksLock = SPINLOCK_DEFAULT_VALUE;
    }

    bool RegisterProcessExitHook(ProcessExitHookFunc fn, void* ctx) {
        if (fn == nullptr)
            return false;

        bool ok = false;
        spinlock_acquire_int(&g_exitHooksLock);

        for (size_t i = 0; i < MAX_EXIT_HOOKS; i++) {
            if (g_exitHooks[i].fn == fn && g_exitHooks[i].ctx == ctx) {
                spinlock_release_int(&g_exitHooksLock);
                return false;
            }
        }

        for (size_t i = 0; i < MAX_EXIT_HOOKS; i++) {
            if (g_exitHooks[i].fn == nullptr) {
                g_exitHooks[i] = {fn, ctx};
                ok = true;
                break;
            }
        }

        spinlock_release_int(&g_exitHooksLock);
        return ok;
    }

    bool UnregisterProcessExitHook(ProcessExitHookFunc fn, void* ctx) {
        bool found = false;
        spinlock_acquire_int(&g_exitHooksLock);
        for (size_t i = 0; i < MAX_EXIT_HOOKS; i++) {
            if (g_exitHooks[i].fn == fn && g_exitHooks[i].ctx == ctx) {
                g_exitHooks[i] = {nullptr, nullptr};
                found = true;
                break;
            }
        }
        spinlock_release_int(&g_exitHooksLock);
        return found;
    }

    void RunProcessExitHooks(Process* proc) {
        ExitHook local[MAX_EXIT_HOOKS];
        size_t count = 0;

        spinlock_acquire_int(&g_exitHooksLock);
        for (size_t i = 0; i < MAX_EXIT_HOOKS; i++) {
            if (g_exitHooks[i].fn != nullptr)
                local[count++] = g_exitHooks[i];
        }
        spinlock_release_int(&g_exitHooksLock);

        for (size_t i = 0; i < count; i++)
            local[i].fn(proc, local[i].ctx);
    }

} // namespace Scheduler

[[noreturn]] void Scheduler_YieldAfterSave(Thread* currentThread, CPU_Registers* regs) {
    memcpy(&currentThread->GetMutableRegisters(), regs, sizeof(CPU_Registers));
    Scheduler::ProcessorState* state = GetCurrentProcessorState();
    Process* parent = currentThread->GetParent();
    if (parent != nullptr && parent->GetMode() == ProcessMode::USER)
        state->processor->SaveExtraContext(currentThread->GetExtraContext());
    Scheduler::Yield(currentThread);
    PANIC("Scheduler::Yield returned");
}
