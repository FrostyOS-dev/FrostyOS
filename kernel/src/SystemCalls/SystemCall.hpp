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

#ifndef _SYSTEM_CALL_HPP
#define _SYSTEM_CALL_HPP

#include <stddef.h>
#include <stdint.h>

#include <HAL/HAL.hpp>

class Process;

uint64_t HandleSystemCall(uint64_t num, uint64_t arg1, uint64_t arg2, uint64_t arg3, uint64_t arg4, uint64_t arg5, CPU_Registers* state);

bool UserRead(const void* userBuf, void* kBuf, size_t size, Process* currentProc);
bool UserWrite(void* userBuf, const void* kBuf, size_t size, Process* currentProc);
bool UserReadString(const char* userStr, char** kBuf, size_t* size, Process* currentProc);
bool UserReadAtomic32(const uint32_t* userBuf, uint32_t* kBuf, Process* currentProc);

#define ENUMERATE_SYSTEM_CALLS(SC) \
    SC(EXIT, exit) \
    SC(OPENAT, openat) \
    SC(CLOSE, close) \
    SC(READ, read) \
    SC(WRITE, write) \
    SC(SEEK, seek) \
    SC(MMAP, mmap) \
    SC(MUNMAP, munmap) \
    SC(MPROTECT, mprotect) \
    SC(SETTCB, settcb) \
    SC(GETPID, getpid) \
    SC(GETPPID, getppid) \
    SC(GETTID, gettid) \
    SC(GETRESUID, getresuid) \
    SC(GETRESGID, getresgid) \
    SC(CLOCKGET, clockget) \
    SC(ISATTY, isatty) \
    SC(GETDENTS, getdents) \
    SC(FORK, fork) \
    SC(EXEC, exec) \
    SC(FUTEX, futex) \
    SC(GETCWD, getcwd) \
    SC(SYMLINKAT, symlinkat) \
    SC(SIGACTION, sigaction) \
    SC(SIGPENDING, sigpending) \
    SC(SIGPROCMASK, sigprocmask) \
    SC(SIGRETURN, sigreturn) \
    SC(KILL, kill) \
    SC(CHDIR, chdir) \
    SC(FCHDIR, fchdir) \
    SC(IOCTL, ioctl) \
    SC(FSTATAT, fstatat) \
    SC(WAITPID, waitpid) \
    SC(MKDIRAT, mkdirat) \
    SC(POLL, poll) \
    SC(PPOLL, ppoll) \
    SC(FCHMODAT, fchmodat) \
    SC(FCHOWNAT, fchownat) \
    SC(SETRESUID, setresuid) \
    SC(SETRESGID, setresgid) \
    SC(UNLINKAT, unlinkat) \
    SC(FCNTL, fcntl) \
    SC(DUP, dup) \
    SC(DUP2, dup2) \
    SC(TRUNCATE, truncate) \
    SC(FTRUNCATE, ftruncate) \
    SC(SETPGID, setpgid) \
    SC(GETPGID, getpgid) \
    SC(SETSID, setsid) \
    SC(GETSID, getsid) \
    SC(SLEEP, sleep) \
    SC(PIPE, pipe) \
    SC(FACCESSAT, faccessat) \
    SC(UMASK, umask) \
    SC(DBGPRINTLN, dbgprintln) \
    SC(RENAMEAT, renameat) \
    SC(READLINKAT, readlinkat) \
    SC(SOCKET, socket) \
    SC(SOCKETPAIR, socketpair) \
    SC(BIND, bind) \
    SC(LISTEN, listen) \
    SC(ACCEPT, accept) \
    SC(CONNECT, connect) \
    SC(SENDMSG, sendmsg) \
    SC(RECVMSG, recvmsg) \
    SC(SHUTDOWN, shutdown) \
    SC(SOCKNAME, sockname) \
    SC(PEERNAME, peername) \
    SC(GETSOCKOPT, getsockopt) \
    SC(SETSOCKOPT, setsockopt) \
    SC(UTIMENSAT, utimensat) \
    SC(PREAD, pread) \
    SC(PWRITE, pwrite) \
    SC(LINKAT, linkat)

enum SystemCalls : uint64_t {
#define ENUMERATE_CALL(u, l) SYS_##u,
    ENUMERATE_SYSTEM_CALLS(ENUMERATE_CALL)
#undef ENUMERATE_CALL
};

#define SYSTEM_CALL_COUNT 74

void sys_dbgprintln(const char* msg, size_t length);

#endif /* _SYSTEM_CALL_HPP */