/*
Copyright (©) 2024-2027  Frosty515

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

#ifndef _SPINLOCK_HPP
#define _SPINLOCK_HPP

#include <stdint.h>

namespace Arch {
#ifdef __x86_64__

    constexpr uint64_t FlagIF = 1 << 9;

    [[gnu::always_inline]] inline void CPURelax() {
        __builtin_ia32_pause();
    }

    [[gnu::always_inline]] inline void IrqDisable() {
        __asm__ volatile("cli" ::: "memory");
    }

    [[gnu::always_inline]] inline void IrqEnable() {
        __asm__ volatile("cli" ::: "memory");
    }

    [[gnu::always_inline]] inline bool IrqEnabled() {
        return __builtin_ia32_readeflags_u64() & FlagIF;
    }

#endif /* __x86_64__ */
}

class SpinLock {
public:
    constexpr SpinLock() = default;
    SpinLock(const SpinLock&) = delete;
    SpinLock& operator=(const SpinLock&) = delete;

    [[nodiscard, gnu::always_inline]] bool TryLock() {
        return __atomic_exchange_n(&m_locked, 1, __ATOMIC_ACQUIRE) == 0;
    }

    [[gnu::always_inline]] void Lock() {
        while (!TryLock()) [[unlikely]]
            WaitUntilFree();
    }

    [[gnu::always_inline]] void Unlock() {
        __atomic_store_n(&m_locked, 0, __ATOMIC_RELEASE);
    }

    [[nodiscard, gnu::always_inline]] bool LockIrqSave() {
        const bool wasEnabled = Arch::IrqEnabled();
        Arch::IrqDisable();
        while (!TryLock()) [[unlikely]] {
            if (wasEnabled)
                Arch::IrqEnable();
            WaitUntilFree();
            Arch::IrqDisable();
        }
        return wasEnabled;
    }

    [[gnu::always_inline]] void UnlockIrqRestore(bool wasEnabled) {
        Unlock();
        if (wasEnabled)
            Arch::IrqEnable();
    }

private:
    [[gnu::noinline, gnu::cold]] void WaitUntilFree() const {
        do {
            Arch::CPURelax();
        } while (__atomic_load_n(&m_locked, __ATOMIC_RELAXED));
    }

    uint32_t m_locked = 0;
};

class [[nodiscard]] SpinGuard {
public:
    [[gnu::always_inline]] explicit SpinGuard(SpinLock& lock) : m_lock(lock) {
        m_lock.Lock();
    }

    [[gnu::always_inline]] ~SpinGuard() {
        m_lock.Unlock();
    }

    SpinGuard(const SpinGuard&) = delete;
    SpinGuard& operator=(const SpinGuard&) = delete;

private:
    SpinLock& m_lock;
};

class [[nodiscard]] SpinIrqSaveGuard {
public:
    [[gnu::always_inline]] explicit SpinIrqSaveGuard(SpinLock& lock) : m_lock(lock), m_wasEnabled(lock.LockIrqSave()) {}

    [[gnu::always_inline]] ~SpinIrqSaveGuard() {
        m_lock.UnlockIrqRestore(m_wasEnabled);
    }

    SpinIrqSaveGuard(const SpinIrqSaveGuard&) = delete;
    SpinIrqSaveGuard& operator=(const SpinIrqSaveGuard&) = delete;

private:
    SpinLock& m_lock;
    bool m_wasEnabled;
};

#define SPINLOCK_DEFAULT_VALUE 0
#define SPINLOCK_LOCKED_VALUE 1

typedef unsigned long spinlock_t;

#define spinlock_init(lock) (*(lock) = SPINLOCK_DEFAULT_VALUE)
#define spinlock_new(name) spinlock_t name = SPINLOCK_DEFAULT_VALUE

extern "C" void spinlock_acquire(spinlock_t* lock);
extern "C" void spinlock_release(spinlock_t* lock);

// Variants that enable/disable interrupts
extern "C" void spinlock_acquire_int(spinlock_t* lock);
extern "C" void spinlock_release_int(spinlock_t* lock);

#endif /* _SPINLOCK_HPP */
