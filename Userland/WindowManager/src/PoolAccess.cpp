/*
Copyright (©) 2027  Frosty515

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

#include "PoolAccess.hpp"

#include <atomic>
#include <errno.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>

#include <sys/mman.h>

namespace WM {
    static std::atomic<uintptr_t> g_base = 0;
    static std::atomic<size_t> g_size = 0;
    static std::atomic<bool> g_faulted = false;
    static_assert(std::atomic<uintptr_t>::is_always_lock_free && std::atomic<size_t>::is_always_lock_free && std::atomic<bool>::is_always_lock_free);

    static void OnSigBus(int, siginfo_t* info, void*) {
        int savedErrno = errno;
        uintptr_t base = g_base;
        uintptr_t address = reinterpret_cast<uintptr_t>(info->si_addr);

        bool fixed = base != 0 && address >= base && address - base < g_size && mmap(reinterpret_cast<void*>(base), g_size, PROT_READ, MAP_PRIVATE | MAP_FIXED | MAP_ANONYMOUS, -1, 0) != MAP_FAILED;
        if (fixed)
            g_faulted = true;
        else
            signal(SIGBUS, SIG_DFL);

        errno = savedErrno;
    }

    bool PoolAccess::InstallHandler() {
        struct sigaction sa = {};
        sa.sa_sigaction = OnSigBus;
        sa.sa_flags = SA_SIGINFO;
        sigemptyset(&sa.sa_mask);
        return sigaction(SIGBUS, &sa, nullptr) == 0;
    }

    PoolAccess::PoolAccess(const LibWM::SharedMemory& pool) {
        g_faulted = false;
        g_size = pool.Size();
        g_base = reinterpret_cast<uintptr_t>(pool.Data());
        std::atomic_signal_fence(std::memory_order_seq_cst);
    }

    PoolAccess::~PoolAccess() {
        std::atomic_signal_fence(std::memory_order_seq_cst);
        g_base = 0;
    }

    bool PoolAccess::Faulted() const {
        std::atomic_signal_fence(std::memory_order_seq_cst);
        return g_faulted;
    }
}
