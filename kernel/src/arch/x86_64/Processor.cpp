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

#include "Processor.hpp"

#include "ArchDefs.h"
#include "CPUID.h"
#include "CPUTable.hpp"
#include "GDT.hpp"
#include "MSR.h"
#include "PIT.hpp"
#include "Serial.hpp"
#include "Syscall.hpp"
#include "TSC.hpp"

#include "interrupts/IDT.hpp"
#include "interrupts/IRQ.hpp"
#include "interrupts/NMI.hpp"

#include "interrupts/APIC/IOAPIC.hpp"

#include "Memory/PagingInit.hpp"
#include "Memory/PagingUtil.hpp"

#include "Scheduling/Task.hpp"
#include "Scheduling/TaskUtil.hpp"

#include <stdint.h>
#include <string.h>
#include <spinlock.h>
#include <util.h>

#include <kernel.hpp>

#include <HAL/HAL.hpp>
#include <HAL/Processor.hpp>

#include <Memory/PagingUtil.hpp>
#include <Memory/VMM.hpp>

#include <Scheduling/Process.hpp>
#include <Scheduling/Scheduler.hpp>

// X87, SSE, AVX
#define XCR0_MASK 7

x86_64_Processor g_x86_64_BSP(true);
Processor* g_BSP = &g_x86_64_BSP;

// Implemented in assembly
extern "C" void x86_64_SIMDInit(uint64_t xcr0);

x86_64_Processor::x86_64_Processor(bool BSP) : apLock(SPINLOCK_LOCKED_VALUE), m_IRQData(nullptr), m_LAPIC(nullptr), m_TSCAvailable(false) {
    m_BSP = BSP; // member of parent class
}

x86_64_Processor::~x86_64_Processor() {

}

[[noreturn]] void x86_64_Processor::Init(uint64_t stackTop) {
    if (m_BSP)
        PANIC("BSP called Init() without arguments");

    memset(&m_TSS, 0, sizeof(x86_64_TSS));
    x86_64_InitGDT(m_GDT, &m_TSS);

    x86_64_SetGSBases(0, (uint64_t)m_state);

    FillCPUInfo();

    m_LAPIC->Init(true);

    m_TSCAvailable = x86_64_TSCInit(this);

    m_state->kernelStack = reinterpret_cast<void*>(stackTop);
    InitTSS(m_state);

    // SIMD init
    x86_64_SIMDInit(m_info.SIMDInfo.XCR0 & XCR0_MASK);
    if (m_info.SIMDInfo.saveMethod == x86_64_SIMDSaveMethod::XSAVE) {
        x86_64_CPUIDResult result = x86_64_CPUID(0xD, 0);
        m_info.SIMDInfo.XSAVESize = result.EBX;
    } else
        m_info.SIMDInfo.XSAVESize = 512;

    x86_64_CPUTable::MarkOnline(static_cast<uint32_t>(m_state->id));
    x86_64_FlushTLB();

    spinlock_release(&apLock);

    Scheduler::WaitForStart(m_state);

    if (!m_LAPIC->InitTimer())
        PANIC("AP LAPIC timer init failed");

    x86_64_LocalNMI::Init();

    assert(x86_64_InitSyscall());

    Scheduler::CreateIdleThread();

    Scheduler::Start(true);
}

void x86_64_Processor::Init(uint64_t HHDMOffset, MemoryMapEntry** memoryMap, uint64_t memoryMapEntryCount, PagingMode pagingMode, uint64_t kernelVirtual, uint64_t kernelPhysical) {
    if (!m_BSP)
        PANIC("AP called Init() with arguments");

    memset(&m_TSS, 0, sizeof(x86_64_TSS));
    x86_64_InitGDT(m_GDT, &m_TSS);
    x86_64_InitIDT();

    FillCPUInfo();
    
    Scheduler::InitBSPState();
    x86_64_SetGSBases(0, (uint64_t)&Scheduler::g_BSPState);
    m_state = &Scheduler::g_BSPState;

    // SIMD init
    x86_64_SIMDInit(m_info.SIMDInfo.XCR0 & XCR0_MASK);
    if (m_info.SIMDInfo.saveMethod == x86_64_SIMDSaveMethod::XSAVE) {
        x86_64_CPUIDResult result = x86_64_CPUID(0xD, 0);
        m_info.SIMDInfo.XSAVESize = result.EBX;
    } else
        m_info.SIMDInfo.XSAVESize = 512;

    x86_64_IRQ_EarlyInit();
    x86_64_InitPaging(HHDMOffset, memoryMap, memoryMapEntryCount, pagingMode, kernelVirtual, kernelPhysical);
    g_KProcess->SetVMM(VMM::g_KVMM);

    uint64_t kernelStack = (uint64_t)VMM::g_KVMM->AllocateAnonPages(KERNEL_STACK_SIZE / PAGE_SIZE, VMM::DEFAULT_KALLOC_PHYS_FLAGS) + KERNEL_STACK_SIZE;
    Scheduler::g_BSPState.kernelStack = (void*)kernelStack;
    InitTSS(&Scheduler::g_BSPState);

    x86_64_LocalNMI::Init();

    Scheduler::CreateIdleThread();

    x86_64_IRQ_FullInit();
}

void x86_64_Processor::InitBSPLate() {
    if (!m_BSP)
        return;

    if (!x86_64_CPUTable::IsReserved())
        x86_64_CPUTable::Reserve(static_cast<uint32_t>(Scheduler::GetProcessorCount()));

    x86_64_IDT_SetISTS();
    assert(x86_64_InitSyscall());
}

void x86_64_Processor::InitStage2() {
    x86_64_InitSerial();
}

void x86_64_Processor::InitTSS(Scheduler::ProcessorState* state) {
    m_TSS.RSP[0] = (uint64_t)state->kernelStack;
    m_TSS.IST[0] = (uint64_t)VMM::g_KVMM->AllocateAnonPages(KERNEL_STACK_SIZE / PAGE_SIZE, VMM::DEFAULT_KALLOC_PHYS_FLAGS) + KERNEL_STACK_SIZE;
    m_TSS.IST[1] = (uint64_t)VMM::g_KVMM->AllocateAnonPages(KERNEL_STACK_SIZE / PAGE_SIZE, VMM::DEFAULT_KALLOC_PHYS_FLAGS) + KERNEL_STACK_SIZE;
    if (state->kernelStack == 0 || m_TSS.IST[0] == 0 || m_TSS.IST[1] == 0)
        PANIC("Failed to allocate stack for TSS");

    x86_64_LoadTSS(x86_64_TSS_SEGMENT);
}

void x86_64_Processor::InitTime() {
    m_TSCAvailable = x86_64_TSCInit(this);
    if (!m_LAPIC->InitTimer() && m_BSP) {
        printf("Warning: Local APIC timer is unavailable, falling back to the PIT\n");
        
        x86_64_PIT_Init();
        x86_64_UnmaskGSI(x86_64_GetGSIFromSource(0));
    }
}

void x86_64_Processor::Halt(bool wait) {
    x86_64_Processor* proc = static_cast<x86_64_Processor*>(GetCurrentProcessor());
    if (this == proc) {
        x86_64_DisableInterrupts();
        while (true) {
            __asm__ volatile ("hlt");
        }
    }

    x86_64_LocalNMI::Raise(proc, this, x86_64_NMIType::HALT, nullptr, wait);
}

void x86_64_Processor::HaltAllExclSelf(bool wait) {
    if (m_LAPIC != nullptr) { // If its null, then we just have to assume any other potential CPUs aren't running.
        x86_64_GlobalNMI::ForceAllowRaise();
        x86_64_GlobalNMI::Raise(m_LAPIC, x86_64_NMIType::HALT, nullptr, 0, true);
    }
}

void x86_64_Processor::Yield(bool forceSwitch) {
    x86_64_Processor* proc = static_cast<x86_64_Processor*>(GetCurrentProcessor());
    if (this == proc)
        Scheduler::Yield(nullptr, forceSwitch, nullptr);

    x86_64_LocalNMI::Raise(proc, this, x86_64_NMIType::YIELD, &forceSwitch, true);
}

void x86_64_Processor::SwitchKernelStack(uint64_t stack) {
    Scheduler::ProcessorState* state = GetCurrentProcessorState();
    m_TSS.RSP[0] = (uint64_t)stack;
    state->taskKernelStack = (void*)stack;
}

void x86_64_Processor::InitExtraContext(CPU_ExtraContext* extraContext) {
    extraContext->fsBase = 0;
    extraContext->gsBase = 0;

    extraContext->SIMDSaveRegion = kmalloc_aligned(m_info.SIMDInfo.XSAVESize, m_info.SIMDInfo.saveMethod == x86_64_SIMDSaveMethod::XSAVE ? 64 : 16);
    assert(extraContext->SIMDSaveRegion != nullptr);
    memset(extraContext->SIMDSaveRegion, 0, m_info.SIMDInfo.XSAVESize);

    // Initialise the x87 FPU state to what it would be after the FNINIT instruction
    FXSaveRegion* save = static_cast<FXSaveRegion*>(extraContext->SIMDSaveRegion);
    save->MXCSR = 0x1F80;
    save->FCW = 0x37F;
}

void x86_64_Processor::DestroyExtraContext(CPU_ExtraContext* extraContext) {
    kfree_aligned(extraContext->SIMDSaveRegion, m_info.SIMDInfo.XSAVESize, m_info.SIMDInfo.saveMethod == x86_64_SIMDSaveMethod::XSAVE ? 64 : 16);
}

void x86_64_Processor::SaveExtraContext(CPU_ExtraContext* extraContext) {
    extraContext->fsBase = x86_64_ReadMSR(MSR_FS_BASE);
    extraContext->gsBase = x86_64_ReadMSR(MSR_KERNEL_GS_BASE);

    if (m_info.SIMDInfo.saveMethod == x86_64_SIMDSaveMethod::XSAVE)
        __asm__ volatile ("xsaveq %0" :: "m"(*(char*)extraContext->SIMDSaveRegion), "d"(-1), "a"(-1) : "memory");
    else
        __asm__ volatile ("fxsaveq %0" :: "m"(*(char*)extraContext->SIMDSaveRegion) : "memory");
}

void x86_64_Processor::RestoreExtraContext(CPU_ExtraContext* extraContext) {
    x86_64_WriteMSR(MSR_FS_BASE, extraContext->fsBase);
    x86_64_WriteMSR(MSR_KERNEL_GS_BASE, extraContext->gsBase);

    if (m_info.SIMDInfo.saveMethod == x86_64_SIMDSaveMethod::XSAVE)
        __asm__ volatile ("xrstorq %0" :: "m"(*(char*)extraContext->SIMDSaveRegion), "d"(-1), "a"(-1) : "memory");
    else
        __asm__ volatile ("fxrstorq %0" :: "m"(*(char*)extraContext->SIMDSaveRegion) : "memory");
}

void x86_64_Processor::CopyExtraContext(CPU_ExtraContext* dst, const CPU_ExtraContext* src) {
    dst->fsBase = src->fsBase;
    dst->gsBase = src->gsBase;
    memcpy(dst->SIMDSaveRegion, src->SIMDSaveRegion, m_info.SIMDInfo.XSAVESize);
}

void x86_64_Processor::FillCPUInfo() {
    // start with max CPUID leaf and vendor string
    x86_64_CPUIDResult result = x86_64_CPUID(0, 0);
    m_info.maxCPUID = result.EAX;
    
    memcpy(&m_info.vendorStr[0], &result.EBX, 4);
    memcpy(&m_info.vendorStr[4], &result.EDX, 4);
    memcpy(&m_info.vendorStr[8], &result.ECX, 4);

#define VENDOR_STR_CMP(a) strncmp(m_info.vendorStr, a, 12) == 0

    if (VENDOR_STR_CMP("GenuineIntel"))
        m_info.vendor = x86_VENDOR_INTEL;
    else if (VENDOR_STR_CMP("CyrixInstead"))
        m_info.vendor = x86_VENDOR_CYRIX;
    else if (VENDOR_STR_CMP("AuthenticAMD"))
        m_info.vendor = x86_VENDOR_AMD;
    else if (VENDOR_STR_CMP("UMC UMC UMC "))
        m_info.vendor = x86_VENDOR_UMC;
    else if (VENDOR_STR_CMP("CentaurHauls"))
        m_info.vendor = x86_VENDOR_CENTAUR;
    else if (VENDOR_STR_CMP("GenuineTMx86"))
        m_info.vendor = x86_VENDOR_TRANSMETA;
    else if (VENDOR_STR_CMP("Geode by NSC"))
        m_info.vendor = x86_VENDOR_NSC;
    else if (VENDOR_STR_CMP("HygonGenuine"))
        m_info.vendor = x86_VENDOR_HYGON;
    else if (VENDOR_STR_CMP("  Shanghai  "))
        m_info.vendor = x86_VENDOR_ZHAOXIN;
    else if (VENDOR_STR_CMP("Vortex86 SoC"))
        m_info.vendor = x86_VENDOR_VORTEX;
    else
        m_info.vendor = x86_VENDOR_UNKNOWN;

#undef VENDOR_STR_CMP

    // next get max extended CPUID leaf and model string
    result = x86_64_CPUID(0x80000000, 0);
    m_info.maxExtendedCPUID = result.EAX;

    for (int i = 0; i < 3; i++) {
        result = x86_64_CPUID(0x80000002 + i, 0);

        memcpy(&m_info.modelStr[i * 16], &result.EAX, 4);
        memcpy(&m_info.modelStr[i * 16 + 4], &result.EBX, 4);
        memcpy(&m_info.modelStr[i * 16 + 8], &result.ECX, 4);
        memcpy(&m_info.modelStr[i * 16 + 12], &result.EDX, 4);
    }

    // now check if we are running on a hypervisor, and the hypervisor string
    result = x86_64_CPUID(1, 0);

    if ((result.ECX & (1 << 31)) > 0) {
        x86_64_CPUIDResult result2 = x86_64_CPUID(0x40000000, 0);
        m_info.maxHypervisorCPUID = result2.EAX;

        memcpy(&m_info.hypervisorStr[0], &result2.EBX, 4);
        memcpy(&m_info.hypervisorStr[4], &result2.ECX, 4);
        memcpy(&m_info.hypervisorStr[8], &result2.EDX, 4);

#define HYPER_STR_CMP(a) strncmp(m_info.hypervisorStr, a, 12) == 0

        if (HYPER_STR_CMP("TCGTCGTCGTCG"))
            m_info.hypervisor = x86_HYPER_QEMU;
        else if (HYPER_STR_CMP("KVMKVMKVM   "))
            m_info.hypervisor = x86_HYPER_KVM;
        else if (HYPER_STR_CMP("VMwareVMware"))
            m_info.hypervisor = x86_HYPER_VMWARE;
        else if (HYPER_STR_CMP("VboxVboxVbox"))
            m_info.hypervisor = x86_HYPER_VIRTUALBOX;
        else if (HYPER_STR_CMP("XenVMMXenVMM"))
            m_info.hypervisor = x86_HYPER_XEN;
        else if (HYPER_STR_CMP("Microsoft Hv"))
            m_info.hypervisor = x86_HYPER_HYPERV;
        else if (HYPER_STR_CMP(" prl hyperv "))
            m_info.hypervisor = x86_HYPER_PARALLELS;
        else
            m_info.hypervisor = x86_HYPER_UNKNOWN;

#undef HYPER_STR_CMP
    } else
        m_info.hypervisor = x86_HYPER_NONE;

    // Now get all the SIMD info
    result = x86_64_CPUID(1, 0);
    m_info.SIMDInfo.FPU = (result.EDX & 1) > 0;
    m_info.SIMDInfo.MMX = (result.EDX & (1 << 23)) > 0;
    m_info.SIMDInfo.SSE = (result.EDX & (1 << 25)) > 0;
    m_info.SIMDInfo.SSE2 = (result.EDX & (1 << 26)) > 0;
    m_info.SIMDInfo.SSE3 = (result.ECX & (1 << 0)) > 0;
    m_info.SIMDInfo.SSSE3 = (result.ECX & (1 << 9)) > 0;
    m_info.SIMDInfo.SSE41 = (result.ECX & (1 << 19)) > 0;
    m_info.SIMDInfo.SSE42 = (result.ECX & (1 << 20)) > 0;
    m_info.SIMDInfo.AVX = (result.ECX & (1 << 28)) > 0;
    m_info.SIMDInfo.FXSR = (result.EDX & (1 << 24)) > 0;
    m_info.SIMDInfo.XSAVE = (result.ECX & (1 << 26)) > 0;

    if (!m_info.SIMDInfo.FPU || !m_info.SIMDInfo.MMX || !m_info.SIMDInfo.SSE || !m_info.SIMDInfo.SSE2 || !m_info.SIMDInfo.FXSR)
        PANIC("Minimum of SSE2 support is required!");

    if (m_info.maxCPUID >= 0x7) {
        result = x86_64_CPUID(7, 0);
        m_info.SIMDInfo.AVX2 = (result.EBX & (1 << 5)) > 0;
    } else
        m_info.SIMDInfo.AVX2 = false;

    if (m_info.maxCPUID >= 0xD && m_info.SIMDInfo.XSAVE) {
        m_info.SIMDInfo.saveMethod = x86_64_SIMDSaveMethod::XSAVE;

        result = x86_64_CPUID(0xD, 0);
        m_info.SIMDInfo.XCR0 = ((uint64_t)result.EDX << 32) | result.EAX;
    } else {
        m_info.SIMDInfo.saveMethod = x86_64_SIMDSaveMethod::FXSAVE;
        m_info.SIMDInfo.XCR0 = 0;
    }
}

void x86_64_Processor::SetIRQData(x86_64_ProcessorIRQData* data) {
    m_IRQData = data;
}

x86_64_ProcessorIRQData* x86_64_Processor::GetIRQData() {
    return m_IRQData;
}

void x86_64_Processor::SetLAPIC(x86_64_LAPIC* lapic) {
    m_LAPIC = lapic;
}

x86_64_LAPIC* x86_64_Processor::GetLAPIC() const {
    return m_LAPIC;
}

void x86_64_Processor::SetCPUState(Scheduler::ProcessorState* state) {
    m_state = state;
}

const x86_64_CPUInfo* x86_64_Processor::GetCPUInfo() const {
    return &m_info;
}

// Static methods from parent class

int Processor::DisableInterrupts() {
    int64_t state = 0;
    __asm__ volatile ("pushf; pop %0; cli;" : "=r"(state));
    return state & (1 << 9);
}

void Processor::EnableInterrupts(int state) {
    if (state == -1 || (state & (1 << 9)) > 0)
        x86_64_EnableInterrupts();
}

void Processor::SwapStack(void (*func)(void*), void* data, void* stack) {
    if (func == nullptr || stack == nullptr)
        return;
    x86_64_SwapStack(func, data, stack);
}

void Processor::SwapStackWithReturn(void (*func)(uint64_t, void*), uint64_t a, void* b, void* stack) {
    if (func == nullptr || stack == nullptr)
        return;
    x86_64_SwapStackWithReturn(func, a, b, stack);
}

void Processor::ForkRegisters(CPU_Registers* regs, CPU_Registers* old, uint64_t newReturnValue, void* pageTable) {
    memcpy(regs, old, sizeof(CPU_Registers));
    regs->RAX = newReturnValue;
    regs->CR3 = (uint64_t)from_HHDM(pageTable);
    regs->CS = x86_64_GDT_USER_CODE_SEGMENT | 3;
    regs->SS = x86_64_GDT_USER_DATA_SEGMENT | 3;
}


void x86_64_AP_Init(x86_64_Processor* proc, uint64_t stackTop) {
    return proc->Init(stackTop);
}
