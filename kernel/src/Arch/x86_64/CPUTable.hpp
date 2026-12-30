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

#ifndef _x86_64_CPU_TABLE_HPP
#define _x86_64_CPU_TABLE_HPP

#include <stdint.h>

#include "CPUMask.hpp"

namespace Scheduler {
    struct ProcessorState;
}

#define X86_64_MAX_CPUS 256
#define X86_64_CPU_INVALID UINT32_MAX

namespace x86_64_CPUTable {
    bool Reserve(uint32_t cpus);
    bool IsReserved();
    uint32_t Capacity();

    void Register(uint32_t index, uint8_t apicID, Scheduler::ProcessorState* state);
    Scheduler::ProcessorState* GetState(uint32_t index);
    uint8_t GetAPICID(uint32_t index);
    uint32_t IndexFromAPICID(uint8_t apicID);

    uint32_t CurrentIndexNoGS();

    void MarkOnline(uint32_t index);
    uint32_t OnlineCount();
    const x86_64_CPUMask& OnlineMask();
}

#endif /* _x86_64_CPU_TABLE_HPP */