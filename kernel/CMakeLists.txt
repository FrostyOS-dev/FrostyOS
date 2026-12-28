# Copyright (©) 2024-2026  Frosty515

# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.

# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.

# You should have received a copy of the GNU General Public License
# along with this program.  If not, see <https://www.gnu.org/licenses/>.

find_program(SHELL sh)
if(NOT SHELL)
    message(FATAL_ERROR "sh not found")
endif()

include(${CMAKE_CURRENT_SOURCE_DIR}/dependencies/uACPI/uacpi.cmake)

add_library(uacpi STATIC ${UACPI_SOURCES})

set_target_properties(uacpi PROPERTIES CXX_STANDARD 23)
set_target_properties(uacpi PROPERTIES CXX_STANDARD_REQUIRED ON)
set_target_properties(uacpi PROPERTIES CXX_EXTENSIONS OFF)
set_target_properties(uacpi PROPERTIES C_STANDARD 23)
set_target_properties(uacpi PROPERTIES C_EXTENSIONS OFF)
set_target_properties(uacpi PROPERTIES C_STANDARD_REQUIRED ON)

target_include_directories(uacpi PRIVATE ${UACPI_INCLUDES})

target_compile_definitions(uacpi PRIVATE UACPI_FORMATTED_LOGGING=1)
target_compile_definitions(uacpi PRIVATE UACPI_NATIVE_ALLOC_ZEROED=1)
target_compile_definitions(uacpi PRIVATE UACPI_SIZED_FREES=1)

target_compile_options(uacpi
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-mcmodel=kernel>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C,ASM_NASM>:-g>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-Wall>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-Wextra>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-Wno-pedantic>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-Wno-strict-aliasing>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-Wno-pointer-arith>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-Wno-unused-parameter>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-Wno-switch>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-Wno-packed-bitfield-compat>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-Wno-address-of-packed-member>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-nostdlib>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-ffreestanding>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-fno-pie>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-fstack-protector>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-mgeneral-regs-only>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-mno-red-zone>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-O2>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-fno-omit-frame-pointer>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-fno-asynchronous-unwind-tables>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fno-rtti>
)

if(FROSTYOS_ARCHITECTURE STREQUAL "x86_64")
    set(kernel_sources
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/interrupts/APIC/IOAPIC.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/interrupts/APIC/IPI.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/interrupts/APIC/LocalAPIC.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/interrupts/IDT.asm
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/interrupts/IDT.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/interrupts/IRQ.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/interrupts/ISR.asm
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/interrupts/ISR.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/interrupts/NMI.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/interrupts/PIC.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/Memory/PageFault.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/Memory/PageMapper.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/Memory/PageTables.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/Memory/PagingInit.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/Memory/PagingUtil.asm
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/Memory/PagingUtil.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/Memory/PAT.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/Scheduling/Task.asm
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/Scheduling/TaskUtil.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/8042PS2Controller.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/APTrampoline.asm
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/ArchDefs.asm
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/CMOS.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/CPUID.asm
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/CPUMask.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/CPUTable.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/E9.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/GDT.asm
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/GDT.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/IO.asm
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/KernelSymbols.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/MSR.asm
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/Panic.asm
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/Panic.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/PIT.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/Processor.asm
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/Processor.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/Serial.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/Stack.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/start.asm
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/Syscall.asm
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/Syscall.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/TSC.asm
        ${CMAKE_CURRENT_SOURCE_DIR}/src/arch/x86_64/TSC.cpp
    )

    set(kernel_lib_sources
        ${kernel_lib_sources}
        ${CMAKE_CURRENT_SOURCE_DIR}/lib/src/arch/x86_64/math.asm
        ${CMAKE_CURRENT_SOURCE_DIR}/lib/src/arch/x86_64/spinlock.asm
        ${CMAKE_CURRENT_SOURCE_DIR}/lib/src/arch/x86_64/util.asm
    )
endif()

set(kernel_sources
    ${kernel_sources}
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Exec/ELF.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/fs/DevTempFS/DevTempFS.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/fs/TempFS/TempFS.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/fs/TempFS/TempFSPager.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/fs/FDManager.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/fs/FileDescriptor.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/fs/InitRAMFS.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/fs/Pipe.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/fs/VFS.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Graphics/Framebuffer.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Graphics/VGAFont.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/ACPI/FADT.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/ACPI/HPET.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/ACPI/Init.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/ACPI/MADT.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/ACPI/MCFG.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/ACPI/Sleep.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/ACPI/uACPIAPI.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/drivers/BasicDevices/NullDevice.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/drivers/BasicDevices/ZeroDevice.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/drivers/Input/PS2/PS2Controller.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/drivers/Input/PS2/PS2Keyboard.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/drivers/Input/PS2/PS2Mouse.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/drivers/Input/InputClient.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/drivers/Input/InputDevice.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/drivers/Input/InputEvent.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/drivers/Video/BochsGraphics/BGADisplay.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/drivers/Video/BochsGraphics/BGAVideoDevice.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/drivers/Video/FBDev/FBDevice.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/drivers/Video/FBVideo/FBDisplay.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/drivers/Video/FBVideo/FBPager.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/drivers/Video/FBVideo/FBVideoDevice.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/drivers/Video/Display.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/drivers/Video/EDID.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/drivers/Video/ModeList.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/drivers/Video/StandardTimings.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/drivers/Video/VideoDevice.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/drivers/Video/VideoFS.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/drivers/Video/VideoIoctl.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/drivers/DeviceManager.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/drivers/HPET.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/drivers/PCI.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/drivers/SerialDevice.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/drivers/VMTestDevice.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/HAL.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/Power.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/HAL/Time.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Memory/FrameTable.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Memory/Heap.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Memory/ObjectPages.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Memory/PageIndex.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Memory/Pager.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Memory/PagingUtil.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Memory/PhysMap.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Memory/PMM.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Memory/VMCounters.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Memory/VMM.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Memory/VMRegionAllocator.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Memory/VMSelfTest.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Net/Socket.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Net/UnixSocket.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/sanitisers/sanitisers.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/sanitisers/ubsan.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Scheduling/Event.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Scheduling/Process.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Scheduling/Scheduler.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Scheduling/Semaphore.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Scheduling/Thread.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Scheduling/ThreadList.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/SystemCalls/File.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/SystemCalls/Futex.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/SystemCalls/Memory.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/SystemCalls/Process.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/SystemCalls/Signal.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/SystemCalls/Socket.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/SystemCalls/SystemCall.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/SystemCalls/Time.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/tty/Input/KBDInputSource.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/tty/Input/KBDTranslator.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/tty/PTY/PTMXDevice.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/tty/PTY/PTY.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/tty/CTTYDevice.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/tty/FBConsole.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/tty/GraphicalTTY.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/tty/JobControl.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/tty/SerialTTY.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/tty/Termios.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/tty/TTY.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/debug.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/kernel.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/KernelSymbols.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/limine_entry.cpp
)

set(kernel_lib_sources
    ${kernel_lib_sources}
    ${CMAKE_CURRENT_SOURCE_DIR}/lib/src/DataStructures/AVLTree.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/lib/src/DataStructures/Bitmap.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/lib/src/DataStructures/Buffer.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/lib/src/DataStructures/LinkedList.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/lib/src/assert.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/lib/src/errno.c
    ${CMAKE_CURRENT_SOURCE_DIR}/lib/src/icxxabi.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/lib/src/math.c
    ${CMAKE_CURRENT_SOURCE_DIR}/lib/src/new.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/lib/src/stack_protector.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/lib/src/stdio.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/lib/src/stdlib.c
    ${CMAKE_CURRENT_SOURCE_DIR}/lib/src/string.c
    ${CMAKE_CURRENT_SOURCE_DIR}/lib/src/util.c
)

add_executable(kernel ${kernel_sources} ${kernel_lib_sources})

set_target_properties(kernel PROPERTIES CXX_STANDARD 23)
set_target_properties(kernel PROPERTIES CXX_STANDARD_REQUIRED ON)
set_target_properties(kernel PROPERTIES CXX_EXTENSIONS OFF)
set_target_properties(kernel PROPERTIES C_STANDARD 23)
set_target_properties(kernel PROPERTIES C_EXTENSIONS OFF)
set_target_properties(kernel PROPERTIES C_STANDARD_REQUIRED ON)

target_include_directories(kernel PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_include_directories(kernel PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/lib/include)
target_include_directories(kernel PRIVATE ${UACPI_INCLUDES})
target_include_directories(kernel PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/headers)

set(LINKER_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/kernel.ld)

target_link_options(kernel
    PUBLIC -T
    PUBLIC ${LINKER_SCRIPT}
    PUBLIC -static
    PUBLIC -Bsymbolic
    PUBLIC -ffreestanding
    PUBLIC -nostdlib
    PUBLIC -nodefaultlibs
    PUBLIC -zmax-page-size=0x1000
    PRIVATE -mno-red-zone
)

target_compile_definitions(kernel PRIVATE _FROSTYOS_BUILD_TARGET=kernel)
target_compile_definitions(kernel PRIVATE VM_TEST=1)

target_compile_definitions(kernel PRIVATE UACPI_FORMATTED_LOGGING=1)
target_compile_definitions(kernel PRIVATE UACPI_NATIVE_ALLOC_ZEROED=1)
target_compile_definitions(kernel PRIVATE UACPI_SIZED_FREES=1)

target_compile_options(kernel
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-mcmodel=kernel>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C,ASM_NASM>:-g>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-Wall>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-Wextra>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-Wpedantic>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-Wno-strict-aliasing>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-Wno-pointer-arith>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-Wno-unused-parameter>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-Wno-switch>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-Wno-packed-bitfield-compat>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-Wno-address-of-packed-member>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-nostdlib>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-ffreestanding>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-fno-pie>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-fstack-protector>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-mgeneral-regs-only>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-mno-red-zone>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-O2>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-fno-omit-frame-pointer>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX,C>:-fno-asynchronous-unwind-tables>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wno-sized-deallocation>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fno-rtti>
    PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fsized-deallocation>
)

set_target_properties(kernel PROPERTIES LINK_DEPENDS ${LINKER_SCRIPT})

target_link_libraries(kernel PRIVATE uacpi gcc)

target_compile_definitions(kernel PRIVATE _IS_IN_KERNEL=1)

if (FROSTYOS_BUILD_TARGET STREQUAL "kernel")
    if (NOT FROSTYOS_HOST_TOOLS OR NOT FROSTYOS_BOOT)
        message(FATAL_ERROR "FROSTYOS_HOST_TOOLS / FROSTYOS_BOOT unset: cofigure via the superbuild")
    endif()
    if (NOT CMAKE_NM OR NOT CMAKE_STRIP)
        message(FATAL_ERROR "binutils not found next to ${CMAKE_C_COMPILER}")
    endif()

    set(BUILDSYMBOLTABLE ${FROSTYOS_HOST_TOOLS}/bin/buildsymboltable)

    add_dependencies(kernel limine_include)

    add_custom_command(
        OUTPUT ${FROSTYOS_BOOT}/FrostyOS/kernel.elf ${FROSTYOS_BOOT}/FrostyOS/ksymbols.map
        COMMAND ${SHELL} -c "\"$0\" -C -f bsd -n \"$1\" | \"$2\" - > \"$3\""
                ${CMAKE_NM} $<TARGET_FILE:kernel> ${BUILDSYMBOLTABLE} ${FROSTYOS_BOOT}/FrostyOS/ksymbols.map
        COMMAND ${CMAKE_STRIP} --strip-debug $<TARGET_FILE:kernel> -o ${FROSTYOS_BOOT}/FrostyOS/kernel.elf
        DEPENDS kernel ${BUILDSYMBOLTABLE}
        VERBATIM)
    add_custom_target(install_kernel DEPENDS ${FROSTYOS_BOOT}/FrostyOS/kernel.elf)
endif()

install(DIRECTORY headers/ DESTINATION data/include/)
