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

#include "Panic.hpp"
#include "ArchDefs.h"
#include "Stack.hpp"
#include "Processor.hpp"

#include "interrupts/ISR.hpp"
#include "interrupts/NMI.hpp"

#include <stdio.h>

#include <KernelSymbols.hpp>

#include <Scheduling/Scheduler.hpp>

#include <tty/FBConsole.hpp>
#include <tty/TTY.hpp>

char const* g_x86_64_PanicReason;

x86_64_Registers g_x86_64_PanicRegisters;

extern "C" [[noreturn]] void __attribute__((no_sanitize("undefined"))) x86_64_Panic(const char* message, void* registers, bool type) {
    x86_64_DisableInterrupts();

    x86_64_Processor* proc = static_cast<x86_64_Processor*>(GetCurrentProcessor());
    if (proc == nullptr)
        proc = &g_x86_64_BSP;

    x86_64_LAPIC* lapic = proc->GetLAPIC();
    if (lapic != nullptr) { // If its null, then we just have to assume any other potential CPUs aren't running.
        x86_64_GlobalNMI::ForceAllowRaise();
        x86_64_GlobalNMI::Raise(lapic, x86_64_NMIType::HALT);
    }

    x86_64_ISR_Frame* isrFrame = nullptr;
    if (type)
        isrFrame = (x86_64_ISR_Frame*)registers;
    x86_64_Registers* regs;
    if (type) {
        x86_64_Convert_ISRRegs_To_StandardRegs((x86_64_ISR_Frame*)registers, &g_x86_64_PanicRegisters);
        regs = &g_x86_64_PanicRegisters;
    }
    else
        regs = (x86_64_Registers*)registers;

    if (message == nullptr)
        message = g_x86_64_PanicReason;

    stdio_force_unlock(); // Everything must be unlocked
    g_KFBConsole->PanicTakeover();

    g_CurrentTTY->DisableDebugMirroring();

    // all to debug first
    dbgputs("KERNEL PANIC!\n");
    if (type)
        dbgputs("Exception: ");
    dbgprintf("%s\n", message);

    dbgprintf("Currently running on CPU %lu\n", GetCurrentProcessorState()->id);

    dbgprintf("RAX=%016lx  RBX=%016lx  RCX=%016lx  RDX=%016lx\n", regs->RAX, regs->RBX, regs->RCX, regs->RDX);
    dbgprintf("RSI=%016lx  RDI=%016lx  RSP=%016lx  RBP=%016lx\n", regs->RSI, regs->RDI, regs->RSP, regs->RBP);
    dbgprintf("R8 =%016lx  R9 =%016lx  R10=%016lx  R11=%016lx\n", regs->R8 , regs->R9 , regs->R10, regs->R11);
    dbgprintf("R12=%016lx  R13=%016lx  R14=%016lx  R15=%016lx\n", regs->R12, regs->R13, regs->R14, regs->R15);
    dbgprintf("RIP=%016lx  RFL=%016lx\n", regs->RIP, regs->RFLAGS);
    dbgprintf("CS=%04x  SS=%04x\n", regs->CS, regs->SS);
    if (type /* interrupt */) {
        dbgprintf("INT=%016lx  ERR=%016lx\n", isrFrame->INT, isrFrame->ERR);
        if (isrFrame->INT == 13 || isrFrame->INT == 14)
            dbgprintf("CR2=%016lx  ", isrFrame->CR2);
    }
    dbgprintf("CR3=%016lx\n", regs->CR3);
    dbgprintf("Stack trace:\n%016lx", regs->RIP);
    if (g_KSymTable != nullptr) {
        void* baseAddress = nullptr;
        const char* symbol = g_KSymTable->FindSymbol((void*)regs->RIP, &baseAddress);
        if (symbol != nullptr)
            dbgprintf(": <%s+0x%lx>\n", symbol, (uint64_t)regs->RIP - (uint64_t)baseAddress);
        else
            dbgputc('\n');
    } else
        dbgputc('\n');
    x86_64_WalkStackFrames(regs->RBP, [](x86_64_StackFrame* frame) __attribute__((no_sanitize("undefined"))) -> void {
        dbgprintf("%016lx", frame->RIP);
        if (g_KSymTable != nullptr) {
            void* baseAddress = nullptr;
            const char* symbol = g_KSymTable->FindSymbol((void*)frame->RIP, &baseAddress);
            if (symbol != nullptr)
                dbgprintf(": <%s+0x%lx>\n", symbol, (uint64_t)frame->RIP - (uint64_t)baseAddress);
            else
                dbgputc('\n');
        } else
            dbgputc('\n');
    });
    
    
    // now to stdout
    puts("KERNEL PANIC!\n");
    if (type)
        puts("Exception: ");
    printf("%s\n", message);

    printf("RAX=%016lx  RBX=%016lx  RCX=%016lx  RDX=%016lx\n", regs->RAX, regs->RBX, regs->RCX, regs->RDX);
    printf("RSI=%016lx  RDI=%016lx  RSP=%016lx  RBP=%016lx\n", regs->RSI, regs->RDI, regs->RSP, regs->RBP);
    printf("R8 =%016lx  R9 =%016lx  R10=%016lx  R11=%016lx\n", regs->R8 , regs->R9 , regs->R10, regs->R11);
    printf("R12=%016lx  R13=%016lx  R14=%016lx  R15=%016lx\n", regs->R12, regs->R13, regs->R14, regs->R15);
    printf("RIP=%016lx  RFL=%016lx\n", regs->RIP, regs->RFLAGS);
    printf("CS=%04x  SS=%04x\n", regs->CS, regs->SS);
    if (type /* interrupt */) {
        printf("INT=%016lx  ERR=%016lx\n", isrFrame->INT, isrFrame->ERR);
        if (isrFrame->INT == 13 || isrFrame->INT == 14)
            printf("CR2=%016lx  ", isrFrame->CR2);
    }
    printf("CR3=%016lx\n", regs->CR3);
    printf("Stack trace:\n%016lx", regs->RIP);
    if (g_KSymTable != nullptr) {
        void* baseAddress = nullptr;
        const char* symbol = g_KSymTable->FindSymbol((void*)regs->RIP, &baseAddress);
        if (symbol != nullptr)
            printf(": <%s+0x%lx>\n", symbol, (uint64_t)regs->RIP - (uint64_t)baseAddress);
        else
            putc('\n');
    } else
        putc('\n');
    x86_64_WalkStackFrames(regs->RBP, [](x86_64_StackFrame* frame) __attribute__((no_sanitize("undefined"))) -> void {
        printf("%016lx", frame->RIP);
        if (g_KSymTable != nullptr) {
            void* baseAddress = nullptr;
            const char* symbol = g_KSymTable->FindSymbol((void*)frame->RIP, &baseAddress);
            if (symbol != nullptr)
                printf(": <%s+0x%lx>\n", symbol, (uint64_t)frame->RIP - (uint64_t)baseAddress);
            else
                putc('\n');
        } else
            putc('\n');
    });

    while (true) {
        __asm__ volatile ("hlt");
    }
}