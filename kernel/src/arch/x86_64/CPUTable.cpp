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

#include "CPUMask.hpp"
#include "CPUTable.hpp"

#include "interrupts/NMI.hpp"

#include "interrupts/APIC/LocalAPIC.hpp"

namespace x86_64_CPUTable {
    namespace {
        struct Entry {
            Scheduler::ProcessorState* state;
            uint8_t apicID;
        };

        Entry g_entries[X86_64_MAX_CPUS];
        uint16_t g_apicToIndex[X86_64_MAX_CPUS];

        x86_64_CPUMask g_online;
        uint32_t g_capacity;
        bool g_reserved = false;
        uint32_t g_onlineCount = 0;
    }

    bool Reserve(uint32_t cpus) {
        if (cpus == 0 || cpus > X86_64_MAX_CPUS)
            return false;
        if (__atomic_load_n(&g_reserved, __ATOMIC_ACQUIRE))
            return cpus <= g_capacity;

        if (!g_online.Init(cpus) || !x86_64_Shootdown::Init(cpus)) {
            g_online.Destroy();
            return false;
        }

        g_capacity = cpus;
        __atomic_store_n(&g_reserved, true, __ATOMIC_RELEASE);

        MarkOnline(0); // bsp
        return true;
    }

    bool IsReserved() {
        return __atomic_load_n(&g_reserved, __ATOMIC_ACQUIRE);
    }

    uint32_t Capacity() {
        return g_capacity;
    }

    void Register(uint32_t index, uint8_t apicID, Scheduler::ProcessorState* state) {
        if (index >= X86_64_MAX_CPUS)
            return;
        g_entries[index].state = state;
        g_entries[index].apicID = apicID;
        __atomic_store_n(&g_apicToIndex[apicID], static_cast<uint16_t>(index + 1), __ATOMIC_RELEASE);
    }

    Scheduler::ProcessorState* GetState(uint32_t index) {
        return index < X86_64_MAX_CPUS ? g_entries[index].state : nullptr;
    }

    uint8_t GetAPICID(uint32_t index) {
        return index < X86_64_MAX_CPUS ? g_entries[index].apicID : 0xFF;
    }

    uint32_t IndexFromAPICID(uint8_t apicID) {
        uint16_t value = __atomic_load_n(&g_apicToIndex[apicID], __ATOMIC_ACQUIRE);
        return value == 0 ? X86_64_CPU_INVALID : static_cast<uint32_t>(value - 1);
    }

    uint32_t CurrentIndexNoGS() {
        if (g_BSP_LAPIC == nullptr)
            return X86_64_CPU_INVALID;
        uint8_t id = (g_BSP_LAPIC->ReadRegister(x86_64_LAPIC_Register::LAPIC_ID) >> 24) & 0xFF;
        return IndexFromAPICID(id);
    }

    void MarkOnline(uint32_t index) {
        if (!IsReserved() || index >= g_capacity || g_online.Test(index))
            return;
        g_online.Set(index);
        __atomic_add_fetch(&g_onlineCount, 1, __ATOMIC_SEQ_CST);
    }

    uint32_t OnlineCount() {
        return __atomic_load_n(&g_onlineCount, __ATOMIC_ACQUIRE);
    }

    const x86_64_CPUMask& OnlineMask() {
        return g_online;
    }
}