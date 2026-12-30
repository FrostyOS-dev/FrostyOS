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

#ifndef _x86_64_CPU_MASK_HPP
#define _x86_64_CPU_MASK_HPP

#include <stddef.h>
#include <stdint.h>

#define X86_64_CPU_MASK_ALIGN 64

class x86_64_CPUMask {
public:
    x86_64_CPUMask() : m_words(nullptr), m_wordCount(0), m_allocSize(0) {}
    ~x86_64_CPUMask() { Destroy(); }

    x86_64_CPUMask(const x86_64_CPUMask&) = delete;
    x86_64_CPUMask& operator=(const x86_64_CPUMask&) = delete;

    bool Init(uint32_t cpuCapacity);
    void Destroy();

    bool IsInitialised() const { return m_words != nullptr; }
    uint32_t WordCount() const { return m_wordCount; }
    uint32_t Capacity() const { return m_wordCount * 64; }

    void Set(uint32_t cpu) {
        if (cpu >= Capacity())
            return;
        __atomic_fetch_or(&m_words[cpu >> 6], UINT64_C(1) << (cpu & 63), __ATOMIC_SEQ_CST);
    }

    void Clear(uint32_t cpu) {
        if (cpu >= Capacity())
            return;
        __atomic_fetch_and(&m_words[cpu >> 6], ~(UINT64_C(1) << (cpu & 63)), __ATOMIC_SEQ_CST);
    }

    bool Test(uint32_t cpu) const {
        if (cpu >= Capacity())
            return false;
        return (__atomic_load_n(&m_words[cpu >> 6], __ATOMIC_ACQUIRE) & (UINT64_C(1) << (cpu & 63))) != 0;
    }

    uint64_t LoadWord(uint32_t index) const {
        if (index >= m_wordCount)
            return 0;
        return __atomic_load_n(&m_words[index], __ATOMIC_ACQUIRE);
    }

    void StoreWord(uint32_t index, uint64_t value) {
        if (index >= m_wordCount)
            return;
        __atomic_store_n(&m_words[index], value, __ATOMIC_RELEASE);
    }

    bool Any() const {
        for (uint32_t i = 0; i < m_wordCount; i++) {
            if (__atomic_load_n(&m_words[i], __ATOMIC_ACQUIRE) != 0)
                return true;
        }
        return false;
    }

    template <typename F>
    void ForEach(F&& fn) const {
        for (uint32_t w = 0; w < m_wordCount; w++) {
            uint64_t value = LoadWord(w);
            while (value != 0) {
                uint32_t bit = static_cast<uint32_t>(__builtin_ctzll(value));
                value &= value - 1;
                fn((w << 6) | bit);
            }
        }
    }

private:
    uint64_t* m_words;
    uint32_t m_wordCount;
    size_t m_allocSize;
};

#endif /* _x86_64_CPU_MASK_HPP */