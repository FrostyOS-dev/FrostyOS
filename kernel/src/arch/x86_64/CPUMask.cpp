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

#include <stdlib.h>
#include <string.h>
#include <util.h>

bool x86_64_CPUMask::Init(uint32_t cpuCapacity) {
    if (m_words != nullptr)
        return Capacity() >= cpuCapacity;
    if (cpuCapacity == 0)
        return false;

    uint32_t words = DIV_ROUNDUP(cpuCapacity, 64);
    size_t size = ALIGN_UP(words * sizeof(uint64_t), X86_64_CPU_MASK_ALIGN);

    void* memory = kmalloc_aligned(size, X86_64_CPU_MASK_ALIGN);
    if (memory == nullptr)
        return false;
    memset(memory, 0, size);

    m_words = static_cast<uint64_t*>(memory);
    m_wordCount = words;
    m_allocSize = size;
    return true;
}

void x86_64_CPUMask::Destroy() {
    if (m_words == nullptr)
        return;

    uint64_t* words = m_words;
    size_t size = m_allocSize;
    m_words = nullptr;
    m_wordCount = 0;
    m_allocSize = 0;
    kfree_aligned(words, size, X86_64_CPU_MASK_ALIGN);
}
