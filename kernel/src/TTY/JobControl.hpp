/*
Copyright (©) 2026-2027  Frosty515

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

#ifndef _TTY_JOB_CONTROL_HPP
#define _TTY_JOB_CONTROL_HPP

#include <Spinlock.hpp>
#include <stdint.h>

#include "TTY.hpp"

class Process;

class JobControl {
public:
    static TTYRef GetCTTY(Process* p);
    static bool IsCTTY(Process* p, TTY* tty);

    static void OnTTYOpen(TTY* tty, Process* p, int flags);
    static int SetCTTY(TTY* tty, Process* p, bool steal);
    static int DropCTTY(TTY* tty, Process* p);
    static int GetForegroundPGRP(TTY* tty, Process* p, int64_t* out, bool viaMaster = false);
    static int SetForegroundPGRP(TTY* tty, Process* p, int64_t pgid);
    static int GetSessionID(TTY* tty, Process* p, int64_t* out, bool viaMaster = false);
    static int CheckBackgroundAccess(TTY* tty, Process* p, TTYAccess kind);
    static void HangupSession(TTY* tty);

    static void InheritLocked(Process* child, Process* parent);
    static void TransferLocked(Process* from, Process* to);
    static void OnSetSID(Process* p);
    static void OnProcessExit(Process* p);
    static void OnProcessDestroy(Process* p);

private:
    static int AcquireLock();
    static void ReleaseLock(int state);

    static TTY* LoadCTTY(Process* p);
    static void StoreCTTY(Process* p, TTY* tty);
    static void SetTTYSession(TTY* tty, int64_t sid, int64_t pgid);

    static bool IsSessionLeader(Process* p);
    static void AttachLocked(TTY* tty, Process* p);
    static void ClearSessionLocked(int64_t sid, TTY* tty);
    static void Disassociate(Process* leader, bool onExit);
    static void ReleaseOwn(Process* p);

    static spinlock_t s_lock;
};

#endif /* _TTY_JOB_CONTROL_HPP */