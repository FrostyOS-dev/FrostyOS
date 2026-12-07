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

#include "NMI.hpp"

#include "APIC/IPI.hpp"

#include "../ArchDefs.h"
#include "../CPUMask.hpp"
#include "../CPUTable.hpp"
#include "../Processor.hpp"

#include "../Memory/PagingUtil.hpp"

#include "../Scheduling/TaskUtil.hpp"

#include <spinlock.h>
#include <string.h>
#include <util.h>

#include <HAL/Processor.hpp>

#include <Scheduling/Scheduler.hpp>

namespace x86_64_GlobalNMI {
    struct GlobalNMIData {
        x86_64_NMIType type;
        x86_64_NMI_InvPagesData invPagesData;
        bool yieldData;
        uint64_t cpuCount;
        uint64_t maxCPUCount;
        spinlock_t lock;
        spinlock_t raiseLock;
    };

    GlobalNMIData g_NMIData = {x86_64_NMIType::NONE, {0, 0}, false, 0, 0, SPINLOCK_DEFAULT_VALUE, SPINLOCK_DEFAULT_VALUE};

    void ForceAllowRaise() {
        spinlock_release(&g_NMIData.raiseLock);
    }

    void SetData(x86_64_NMIType type, void* data, uint64_t cpuCount) {
        spinlock_acquire(&g_NMIData.lock);
        g_NMIData.type = type;
        switch (type) {
        case x86_64_NMIType::INVPAGES:
            memcpy(&g_NMIData.invPagesData, data, sizeof(x86_64_NMI_InvPagesData));
            break;
        case x86_64_NMIType::YIELD:
            PANIC("Yield NMIs are unsupported");
            break;
        default:
            break;
        }
        if (cpuCount == 0)
            cpuCount = Scheduler::GetProcessorCount() - 1; // Don't raise on current cpu
        __atomic_store_n(&g_NMIData.cpuCount, 0, __ATOMIC_SEQ_CST);
        __atomic_store_n(&g_NMIData.maxCPUCount, cpuCount, __ATOMIC_SEQ_CST);
        spinlock_release(&g_NMIData.lock);
    }

    void WaitForCPUs(uint64_t count) {
        if (count == 0)
            count = __atomic_load_n(&g_NMIData.maxCPUCount, __ATOMIC_SEQ_CST);

        int flags = Processor::DisableInterrupts();

        while (__atomic_load_n(&g_NMIData.cpuCount, __ATOMIC_SEQ_CST) < count)
            __asm__ volatile ("pause" ::: "memory");

        Processor::EnableInterrupts(flags);
    }

    void Raise(x86_64_LAPIC* lapic, x86_64_NMIType type, void* data, uint64_t cpuCount, bool wait) {
        if (cpuCount == 0)
            cpuCount = Scheduler::GetProcessorCount() - 1; // Don't raise on current cpu
        if (cpuCount == 0)
            return;
        spinlock_acquire_int(&g_NMIData.raiseLock);
        SetData(type, data, cpuCount);
        x86_64_IPI::RaiseIPI(lapic, 0, 0, x86_64_IPI::DeliveryMode::NMI, x86_64_IPI::TriggerMode::Edge, x86_64_IPI::DestMode::Physical, x86_64_IPI::DestShort::AllExcSelf);
        if (wait)
            WaitForCPUs(cpuCount);
        spinlock_release_int(&g_NMIData.raiseLock);
    }

}

namespace x86_64_LocalNMI { // for NMIs on a specific CPU
    struct LocalNMIData {
        x86_64_NMIType type;
        x86_64_NMI_InvPagesData invPagesData;
        bool yieldData;
        spinlock_t lock;
        uint64_t handled;
    };

    void Init() {
        x86_64_Processor* proc = static_cast<x86_64_Processor*>(GetCurrentProcessor());
        if (proc == nullptr)
            return;

        proc->NMIData = new LocalNMIData {x86_64_NMIType::NONE, {0, 0}, false, SPINLOCK_DEFAULT_VALUE, 0};
    }

    void Raise(x86_64_Processor* current, Scheduler::ProcessorState* target, x86_64_NMIType type, void* data, bool wait) {
        if (target == nullptr || target->processor == nullptr)
            return;
        return Raise(current, static_cast<x86_64_Processor*>(target->processor), type, data, wait);
    }

    void Raise(x86_64_Processor* current, x86_64_Processor* target, x86_64_NMIType type, void* data, bool wait) {
        if (current == nullptr || target == nullptr)
            return;

        spinlock_acquire_int(&x86_64_GlobalNMI::g_NMIData.raiseLock);

        x86_64_LAPIC* currentLAPIC = current->GetLAPIC();
        if (currentLAPIC == nullptr) {
            spinlock_release_int(&x86_64_GlobalNMI::g_NMIData.raiseLock);
            return;
        }

        if (target == nullptr) {
            spinlock_release_int(&x86_64_GlobalNMI::g_NMIData.raiseLock);
            return;
        }

        x86_64_LAPIC* targetLAPIC = target->GetLAPIC();
        if (targetLAPIC == nullptr) {
            spinlock_release_int(&x86_64_GlobalNMI::g_NMIData.raiseLock);
            return; 
        }

        LocalNMIData* NMIData = static_cast<LocalNMIData*>(target->NMIData);
        if (NMIData == nullptr) {
            spinlock_release_int(&x86_64_GlobalNMI::g_NMIData.raiseLock);
            return; 
        }

        spinlock_acquire(&NMIData->lock);
        NMIData->type = type;
        switch (type) {
        case x86_64_NMIType::INVPAGES:
            memcpy(&NMIData->invPagesData, data, sizeof(x86_64_NMI_InvPagesData));
            break;
        case x86_64_NMIType::YIELD:
            PANIC("Yield NMIs are unsupported");
            break;
        default:
            break;
        }
        __atomic_store_n(&NMIData->handled, 0, __ATOMIC_SEQ_CST);
        spinlock_release(&NMIData->lock);

        x86_64_IPI::RaiseIPI(currentLAPIC, targetLAPIC->GetID(), 0, x86_64_IPI::DeliveryMode::NMI, x86_64_IPI::TriggerMode::Edge, x86_64_IPI::DestMode::Physical, x86_64_IPI::DestShort::None);
        
        if (wait) {
            int flags = Processor::DisableInterrupts();

            while (__atomic_load_n(&NMIData->handled, __ATOMIC_SEQ_CST) == 0)
                __asm__ volatile ("pause" ::: "memory");

            Processor::EnableInterrupts(flags);
        }

        spinlock_release_int(&x86_64_GlobalNMI::g_NMIData.raiseLock);
    }
}

namespace x86_64_Shootdown {
    namespace {
        struct Request {
            uint64_t start;
            uint64_t pageCount;
        };

        Request g_request = {0, 0};
        x86_64_CPUMask g_pending;
        x86_64_CPUMask g_targets;

        constexpr uint64_t ACK_SPIN_LIMIT = 1UL << 28;

        bool HasOtherCPU(const x86_64_CPUMask& mask, uint32_t self) {
            for (uint32_t w = 0; w < mask.WordCount(); w++) {
                uint64_t value = mask.LoadWord(w);
                if (w == (self >> 6))
                    value &= ~(1UL << (self & 63));
                if (value != 0)
                    return true;
            }
            return false;
        }
    }

    bool Init(uint32_t cpuCapacity) {
        return g_pending.Init(cpuCapacity) && g_targets.Init(cpuCapacity);
    }

    void Perform(const x86_64_CPUMask* scope, uint64_t start, uint64_t pageCount) {
        if (!x86_64_CPUTable::IsReserved() || !g_pending.IsInitialised())
            return; // single-CPU early boot

        Scheduler::ProcessorState* state = GetCurrentProcessorState();
        if (state == nullptr)
            return;

        x86_64_LAPIC* lapic = static_cast<x86_64_Processor*>(state->processor)->GetLAPIC();
        if (lapic == nullptr)
            return;

        const x86_64_CPUMask& online = x86_64_CPUTable::OnlineMask();
        const x86_64_CPUMask& source = scope != nullptr ? *scope : online;
        const uint32_t self = static_cast<uint32_t>(state->id);
        const uint32_t words = g_targets.WordCount();

        __atomic_thread_fence(__ATOMIC_SEQ_CST);

        if (!HasOtherCPU(source, self))
            return;

        spinlock_acquire(&x86_64_GlobalNMI::g_NMIData.raiseLock);

        bool broadcast = Scheduler::isRunning() && x86_64_CPUTable::OnlineCount() == Scheduler::GetProcessorCount();
        bool any = false;
        for (uint32_t w = 0; w < words; w++) {
            uint64_t keep = ~UINT64_C(0);
            if (w == (self >> 6))
                keep = ~(UINT64_C(1) << (self & 63));
            uint64_t targets = source.LoadWord(w) & keep;
            if (targets != (online.LoadWord(w) & keep))
                broadcast = false;
            g_targets.StoreWord(w, targets);
            if (targets != 0)
                any = true;
        }

        if (!any) {
            spinlock_release(&x86_64_GlobalNMI::g_NMIData.raiseLock);
            return;
        }

        __atomic_store_n(&g_request.start, start, __ATOMIC_RELAXED);
        __atomic_store_n(&g_request.pageCount, pageCount, __ATOMIC_RELAXED);
        for (uint32_t w = 0; w < words; w++)
            g_pending.StoreWord(w, g_targets.LoadWord(w));
        __atomic_thread_fence(__ATOMIC_SEQ_CST);

        using namespace x86_64_IPI;
        if (broadcast)
            RaiseIPI(lapic, 0, 0, DeliveryMode::NMI, TriggerMode::Edge, DestMode::Physical, DestShort::AllExcSelf);
        else {
            g_targets.ForEach([&](uint32_t cpu) {
                RaiseIPI(lapic, x86_64_CPUTable::GetAPICID(cpu), 0, DeliveryMode::NMI, TriggerMode::Edge, DestMode::Physical, DestShort::None);
            });
        }

        uint64_t spins = 0;
        while (g_pending.Any()) {
            PAUSE();
            if (++spins >= ACK_SPIN_LIMIT) {
                PANIC("TLB shootdown timed out");
            }
        }

        spinlock_release(&x86_64_GlobalNMI::g_NMIData.raiseLock);
    }

    bool HandleNMI() {
        if (!g_pending.IsInitialised())
            return false;

        uint32_t cpu = x86_64_CPUTable::CurrentIndexNoGS();
        if (cpu == X86_64_CPU_INVALID || !g_pending.Test(cpu))
            return false; // not for this cpu

        uint64_t start = __atomic_load_n(&g_request.start, __ATOMIC_RELAXED);
        uint64_t count = __atomic_load_n(&g_request.pageCount, __ATOMIC_RELAXED);

        x86_64_InvalidatePages(start, count * PAGE_SIZE);

        g_pending.Clear(cpu);
        return true;
    }
}

bool x86_64_HandleNMI(x86_64_ISR_Frame* frame) {
    using namespace x86_64_GlobalNMI;

    bool status = x86_64_Shootdown::HandleNMI();
    if (status && *reinterpret_cast<volatile x86_64_NMIType*>(&g_NMIData.type) == x86_64_NMIType::NONE)
        return true;

    spinlock_acquire(&g_NMIData.lock);
    if (g_NMIData.type != x86_64_NMIType::NONE) {
        status = true;
        x86_64_NMIType type = g_NMIData.type;
        switch (type) {
        case x86_64_NMIType::HALT: {
            if (!Scheduler::isRunning() || !Scheduler::SaveOnInt(frame)) {
                x86_64_DisableInterrupts();
                uint64_t count = __atomic_add_fetch(&g_NMIData.cpuCount, 1, __ATOMIC_SEQ_CST);
                if (count == __atomic_load_n(&g_NMIData.maxCPUCount, __ATOMIC_SEQ_CST)) {
                    g_NMIData.type = x86_64_NMIType::NONE;
                    g_NMIData.maxCPUCount = 0;
                }
                spinlock_release(&g_NMIData.lock);
                while (true)
                    __asm__ volatile ("hlt");
            }
            x86_64_CreateHaltISRFrame(frame);
            break;
        }
        case x86_64_NMIType::INVPAGES:
            x86_64_InvalidatePages(g_NMIData.invPagesData.start, g_NMIData.invPagesData.pageCount * PAGE_SIZE);
            break;
        case x86_64_NMIType::YIELD: {
            PANIC("Yield NMIs are unsupported");
            break;
        }
        }
        uint64_t count = __atomic_add_fetch(&g_NMIData.cpuCount, 1, __ATOMIC_SEQ_CST);
        if (count == __atomic_load_n(&g_NMIData.maxCPUCount, __ATOMIC_SEQ_CST)) {
            g_NMIData.type = x86_64_NMIType::NONE;
            g_NMIData.maxCPUCount = 0;
        }
        spinlock_release(&g_NMIData.lock);
    } else {
        spinlock_release(&g_NMIData.lock);
        x86_64_Processor* proc = static_cast<x86_64_Processor*>(GetCurrentProcessor());
        if (proc != nullptr && proc->NMIData != nullptr) {
            using namespace x86_64_LocalNMI;
            LocalNMIData* data = static_cast<LocalNMIData*>(proc->NMIData);
            spinlock_acquire(&data->lock);
            if (data->type != x86_64_NMIType::NONE) {
                status = true;
                switch (data->type) {
                case x86_64_NMIType::HALT:
                    if (!Scheduler::isRunning() || !Scheduler::SaveOnInt(frame)) {
                        x86_64_DisableInterrupts();
                        __atomic_store_n(&data->handled, 1, __ATOMIC_SEQ_CST);
                        spinlock_release(&data->lock);
                        while (true)
                            __asm__ volatile ("hlt");
                    }
                    x86_64_CreateHaltISRFrame(frame);
                    break;
                case x86_64_NMIType::INVPAGES:
                    x86_64_InvalidatePages(data->invPagesData.start, data->invPagesData.pageCount * PAGE_SIZE);
                    break;
                case x86_64_NMIType::YIELD:
                    Scheduler::Yield(nullptr, data->yieldData, frame);
                    break;
                }
                __atomic_store_n(&data->handled, 1, __ATOMIC_SEQ_CST);
            }
            spinlock_release(&data->lock);
        }
    }
    return status;
}
