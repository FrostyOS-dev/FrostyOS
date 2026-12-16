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

#ifndef _SCHEDULER_HPP
#define _SCHEDULER_HPP

#include <stdint.h>

#include <DataStructures/LinkedList.hpp>

#include <HAL/HAL.hpp>
#include <HAL/Processor.hpp>

#include "Thread.hpp"
#include "Process.hpp"
#include "ThreadList.hpp"

#define NICE_LEVELS 16
#define DEFAULT_NICE 8
#define DEFAULT_TIMESLICE 10

class TTY;
class PageMapper;

namespace Scheduler {
    
    struct ProcessorState {
        ProcessorState* self;
        uint64_t id;
        Processor* processor;
        void* taskKernelStack;
        CPU_Registers registers;
        void* kernelStack;
        Thread* currentThread; // must only be modified by the processor that owns this state. Reads must be done with the lock held
        Thread* idleThread;
        uint32_t runCounts[NICE_LEVELS]; // share locks with thread lists
        ThreadList threads[NICE_LEVELS];
        ThreadList sleepingThreads;
        uint32_t isIdle;
        uint32_t startAllowed;
        spinlock_t lock;
        
        ProcessorState* next;
        ProcessorState* prev;

        PageMapper* activeMapper;
    };

    struct OrphanCandidate {
        int64_t pgid;
        int64_t sid;
        bool wasOrphaned;
    };

    extern ProcessorState g_BSPState;
    extern AVLTree::IntrusiveTree<Process, Process::GetNodeOffset()> g_Processes;

    void LockProcessList();
    void UnlockProcessList();
    
    [[noreturn]] void RunThread(Thread* thread, bool interrupt, bool noSignals = false); // Interrupts must be disabled when this function is called
    void SaveThreadFromINT(Thread* thread, void* data);
    
    
    void AddProcessor(ProcessorState* processor);
    ProcessorState* GetProcessor(uint64_t id);
    void RemoveProcessor(uint64_t id);
    uint64_t GetProcessorCount();
    
    void AddProcess(Process* process, Process* inheritCTTYFrom = nullptr);
    void ReplaceProcess(Process* old, Process* replacement); // atomic swap, moves the ctty
    Process* GetProcess(int64_t pid);
    void RemoveProcess(int64_t pid);

    uint64_t AssignTID();

    bool CanSignalProcess(Process* sender, Process* target, int signal); // sender == nullptr: kernel
    int SignalProcessGroup(int64_t pgid, int signal, Process* sender = nullptr);
    bool ProcessGroupExists(int64_t pgid, int64_t sid = -1);

    bool IsProcessGroupOrphaned(int64_t pgid, int64_t sid);
    int SnapshotOrphanCandidates(Process* subject, OrphanCandidate* out, int max);
    void CheckOrphanTransitions(const OrphanCandidate* c, int n);
    void ReparentChildren(Process* dying);
    
    void ScheduleThread(Thread* thread, ProcessorState* state = nullptr);
    bool AddExistingThread(Thread* thread);

    void CreateIdleThread(); // on the current processor, must be called on BSP first
    bool RemoveThread(Thread* thread, ProcessorState* state = nullptr, bool stop = true, bool lockCPUInfo = true); // If state is nullptr, checks all, otherwise, only checks the provided CPU
    Thread* RemoveCurrentThread(bool lock = false); // ProcessorState and the thread's CPUInfo are assumed to both be locked, and will not be unlocked by this. returns the current thread prior to this being called.

    bool DeleteThread(Thread* thread); // Adds the thread to a list of threads to be deleted, already assumed to be removed

    void SleepCurrentThread(uint64_t ms);

    void TimerTick(uint64_t msSinceLast, void* data);
    bool SaveOnInt(void* data);

    void Yield(Thread* oldThread = nullptr, bool forceSwitch = false, void* data = nullptr, bool swapStack = true); // data != nullptr means this is run in an interrupt context
    
    void PickNext(bool lockState = true);
    Thread* StealThreadFromOther(ProcessorState* current, int* niceOut = nullptr);
    
    void InitBSPState();
    ProcessorState* InitNewProcessor(Processor* proc);

    [[noreturn]] void Start(bool AP = false);
    void WaitForStart(ProcessorState* state = nullptr);

    bool isRunning();

    [[noreturn]] void IdleTask(void*); // implemented in arch-specific code

    [[noreturn]] void HandleDeadThreads(void*); // just an infinite loop waiting to delete threads

    typedef void (*ProcessExitHookFunc)(Process* proc, void* ctx);
    bool RegisterProcessExitHook(ProcessExitHookFunc fn, void* ctx);
    bool UnregisterProcessExitHook(ProcessExitHookFunc fn, void* ctx);
    void RunProcessExitHooks(Process* proc); // only called by HandleDeadThreads
    
} // namespace Scheduler

extern "C" Scheduler::ProcessorState* GetCurrentProcessorState(); // implemented in arch-specific code
extern "C" void Scheduler_SaveAndYield(Thread* currentThread); // implemented in arch-specific code

extern "C" [[noreturn]] void Scheduler_YieldAfterSave(Thread* currentThread, CPU_Registers* regs); // wrapper around Scheduler::Yield that can be called more easily from assembly

extern "C" void Scheduler_PrepForTimerTick(uint64_t msSinceLast, void* data); // implemented in arch-specific code, should be called with interrupts disabled.

#endif /* _SCHEDULER_HPP */