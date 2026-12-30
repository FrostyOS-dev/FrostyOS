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

#include "FADT.hpp"
#include "HPET.hpp"
#include "Init.hpp"
#include "MADT.hpp"
#include "MCFG.hpp"

#include "../HAL.hpp"
#include "../Processor.hpp"

#include <stdio.h>
#include <util.h>

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"

#include <uacpi/context.h>
#include <uacpi/event.h>
#include <uacpi/status.h>
#include <uacpi/uacpi.h>
#include <uacpi/utilities.h>

#pragma GCC diagnostic pop

#include <Memory/PagingUtil.hpp>
#include <Memory/PMM.hpp>

namespace ACPI {
    static void* g_rsdp = nullptr;

    void EarlyInit(void* RSDP) {
        g_rsdp = from_HHDM(RSDP);

#ifdef UACPI_BAREBONES_MODE
        
        uacpi_context_set_log_level(UACPI_LOG_INFO);

        uacpi_status rc = uacpi_setup_early_table_access(to_HHDM(g_PMM->AllocatePage()), PAGE_SIZE);
        if (uacpi_unlikely_error(rc)) {
            printf("Failed to setup early table access: %d\n", rc);
            PANIC("ACPI: Failed to setup early table access");
        }

#else

        uacpi_status rc = uacpi_initialize(0);
        if (uacpi_unlikely_error(rc)) {
            printf("Failed to initialize uACPI: %d\n", rc);
            PANIC("ACPI: Failed to initialize uACPI");
        }

        if (!InitMADT()) {
            printf("MADT init failed.\n");
            PANIC("Failed to initialise MADT table");
        }

        if (!InitMCFG()) {
            printf("MCFG init failed.\n");
            PANIC("Failed to initialise MCFG table");
        }

        if (!InitHPET()) {
            printf("HPET init failed.\n");
            PANIC("Failed to initialise HPET table");
        }

        if (!InitFADT()) {
            printf("FADT init failed.\n");
            PANIC("Failed to initialise FADT table");
        }

        printf("ACPI: Early init complete\n");
#endif
    }

    void Stage2Init() {
#ifndef UACPI_BAREBONES_MODE
        int state = Processor::DisableInterrupts();
        uacpi_status rc = uacpi_namespace_load();
        if (uacpi_unlikely_error(rc)) {
            printf("Failed to load ACPI namespace: %d\n", rc);
            PANIC("ACPI: Failed to load ACPI namespace");
        }
        Processor::EnableInterrupts(state);

        rc = uacpi_namespace_initialize();
        if (uacpi_unlikely_error(rc)) {
            printf("Failed to initialize ACPI namespace: %d\n", rc);
            PANIC("ACPI: Failed to initialize ACPI namespace");
        }

#ifdef __x86_64__

        rc = uacpi_set_interrupt_model(UACPI_INTERRUPT_MODEL_IOAPIC);
        if (uacpi_unlikely_error(rc)) {
            printf("Failed to set ACPI interrupt model\n");
            PANIC("ACPI: Failed to set ACPI interrupt model");
        }

#endif /* __x86_64__ */

        rc = uacpi_finalize_gpe_initialization();
        if (uacpi_unlikely_error(rc)) {
            printf("Failed to finalise ACPI GPE Initialisation\n");
            PANIC("ACPI: Failed to finialise GPE Initialisation");
        }

        printf("ACPI: Stage 2 init complete\n");
#endif /* UACPI_BAREBONES_MODE */
    }

    void* GetRSDP() {
        return g_rsdp;
    }
}
