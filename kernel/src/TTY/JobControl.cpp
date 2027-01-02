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

#include "JobControl.hpp"
#include "TTY.hpp"

#include <errno.h>
#include <Spinlock.hpp>
#include <stdint.h>

#include <HAL/Processor.hpp>

#include <Scheduling/Process.hpp>
#include <Scheduling/Scheduler.hpp>
#include <Scheduling/Thread.hpp>

#include <SystemCalls/File.hpp>
#include <SystemCalls/Signal.hpp>

spinlock_t JobControl::s_lock = SPINLOCK_DEFAULT_VALUE;

TTYRef JobControl::GetCTTY(Process* p) {
    if (p == nullptr)
        return nullptr;
    int st = AcquireLock();
    TTY* tty = LoadCTTY(p);
    if (tty != nullptr)
        tty->Retain();
    ReleaseLock(st);
    return TTYRef::Adopt(tty);
}

bool JobControl::IsCTTY(Process* p, TTY* tty) {
    return p != nullptr && tty != nullptr && LoadCTTY(p) == tty;
}

void JobControl::OnTTYOpen(TTY* tty, Process* p, int flags) {
    if (tty == nullptr || p == nullptr || (flags & O_NOCTTY) != 0 || !IsSessionLeader(p))
        return;

    int st = AcquireLock();
    if (LoadCTTY(p) == nullptr && tty->GetSession() == -1)
        AttachLocked(tty, p);
    ReleaseLock(st);
}

int JobControl::SetCTTY(TTY* tty, Process* p, bool steal) {
    if (tty == nullptr || p == nullptr)
        return -EINVAL;
    if (!IsSessionLeader(p))
        return -EPERM;

    TTYRef keep(tty);

    int rc = 0;
    Scheduler::LockProcessList();
    int st = AcquireLock();

    int64_t ttySID = tty->GetSession();
    if (ttySID == p->GetSID())
        rc = 0;
    else if (LoadCTTY(p) != nullptr)
        rc = -EPERM;
    else {
        if (ttySID != -1) {
            if (!steal || p->GetCred().euid != 0)
                rc = -EPERM;
            else
                ClearSessionLocked(ttySID, tty);
        }
        if (rc == 0)
            AttachLocked(tty, p);
    }

    ReleaseLock(st);
    Scheduler::UnlockProcessList();
    return rc;
}

int JobControl::DropCTTY(TTY* tty, Process* p) {
    if (!IsCTTY(p, tty))
        return -ENOTTY;
    if (IsSessionLeader(p))
        Disassociate(p, false);
    ReleaseOwn(p);
    return 0;
}

int JobControl::GetForegroundPGRP(TTY* tty, Process* p, int64_t* out, bool viaMaster) {
    if (!viaMaster && !IsCTTY(p, tty))
        return -ENOTTY;
    int64_t fg = tty->GetForegroundPGID();
    *out = fg > 0 ? fg : 0;
    return 0;
}

int JobControl::SetForegroundPGRP(TTY* tty, Process* p, int64_t pgid) {
    if (tty == nullptr || p == nullptr)
        return -EINVAL;

    int rc = CheckBackgroundAccess(tty, p, TTYAccess::Change);
    if (rc < 0)
        return rc == -EIO ? -ENOTTY : rc;
    if (pgid < 0)
        return -EINVAL;

    Scheduler::LockProcessList();
    int st = AcquireLock();

    int64_t sid = p->GetSID();
    if (LoadCTTY(p) != tty || tty->GetSession() != sid)
        rc = -ENOTTY;
    else {
        int64_t groupSID = -1;
        if (pgid > 0) {
            Scheduler::g_Processes.ForEach([&](int64_t, Process* q) -> bool {
                if (q->GetPGID() == pgid && q->GetState() != ProcessState::ZOMBIE) {
                    groupSID = q->GetSID();
                    return false;
                }
                return true;
            });
        }
        if (groupSID == -1)
            rc = -ESRCH;
        else if (groupSID != sid)
            rc = -EPERM;
        else {
            __atomic_store_n(&tty->m_foregroundPGID, pgid, __ATOMIC_RELEASE);
            rc = 0;
        }
    }

    ReleaseLock(st);
    Scheduler::UnlockProcessList();
    return rc;
}

int JobControl::GetSessionID(TTY* tty, Process* p, int64_t* out, bool viaMaster) {
    if (!viaMaster && !IsCTTY(p, tty))
        return -ENOTTY;
    int64_t sid = tty->GetSession();
    if (sid == -1)
        return -ENOTTY;
    *out = sid;
    return 0;
}

int JobControl::CheckBackgroundAccess(TTY* tty, Process* p, TTYAccess kind) {
    if (p == nullptr || !IsCTTY(p, tty))
        return 0;

    int64_t fg = tty->GetForegroundPGID();
    if (fg <= 0 || p->GetPGID() == fg)
        return 0;
    if (kind == TTYAccess::Write && (tty->m_termios.c_lflag & TOSTOP) == 0)
        return 0;

    int sig = (kind == TTYAccess::Read) ? SIGTTIN : SIGTTOU;
    Thread* t = Thread::GetCurrentThread();
    bool ignored = p->GetSignalAction(sig)->address == SIG_IGN;
    bool blocked = t != nullptr && SIGNAL_GET(&t->GetBlockedSignals(), sig) != 0;
    if (ignored || blocked)
        return (kind == TTYAccess::Read) ? -EIO : 0;
    if (Scheduler::IsProcessGroupOrphaned(p->GetPGID(), p->GetSID()))
        return -EIO;
    Scheduler::SignalProcessGroup(p->GetPGID(), sig);
    return -EINTR;
}

void JobControl::HangupSession(TTY* tty) {
    if (tty == nullptr)
        return;

    TTYRef keep(tty);
    int64_t leaderPID = -1;

    Scheduler::LockProcessList();
    int st = AcquireLock();

    int64_t sid = tty->GetSession();
    int64_t pgrp = tty->GetForegroundPGID();
    if (sid != -1) {
        Scheduler::g_Processes.ForEach([&](int64_t, Process* q) -> bool {
            if (q->GetSID() != sid)
                return true;
            if (LoadCTTY(q) == tty) {
                StoreCTTY(q, nullptr);
                tty->Release();
            }
            if (q->GetPID() == sid) {
                leaderPID = sid;
                q->m_ttyOldPGRP = pgrp > 0 ? pgrp : -1;
            }
            return true;
        });
        SetTTYSession(tty, -1, -1);
    }

    ReleaseLock(st);
    Scheduler::UnlockProcessList();

    if (leaderPID > 0) {
        Process* leader = Scheduler::GetProcess(leaderPID);
        if (leader != nullptr) {
            leader->RaiseSignal(SIGHUP);
            leader->RaiseSignal(SIGCONT);
        }
    }
}

void JobControl::InheritLocked(Process* child, Process* parent) {
    int st = AcquireLock();
    TTY* tty = LoadCTTY(parent);
    if (tty != nullptr)
        tty->Retain();
    StoreCTTY(child, tty);
    child->m_ttyOldPGRP = -1;
    ReleaseLock(st);
}

void JobControl::TransferLocked(Process* from, Process* to) {
    int st = AcquireLock();
    TTY* tty = LoadCTTY(from);
    StoreCTTY(from, nullptr);
    StoreCTTY(to, tty);
    to->m_ttyOldPGRP = from->m_ttyOldPGRP;
    from->m_ttyOldPGRP = -1;
    ReleaseLock(st);
}

void JobControl::OnSetSID(Process* p) {
    ReleaseOwn(p);
    int st = AcquireLock();
    p->m_ttyOldPGRP = -1;
    ReleaseLock(st);
}

void JobControl::OnProcessExit(Process* p) {
    if (IsSessionLeader(p))
        Disassociate(p, true);
    ReleaseOwn(p);
}

void JobControl::OnProcessDestroy(Process* p) {
    ReleaseOwn(p);
}

int JobControl::AcquireLock() {
    int st = Processor::DisableInterrupts();
    spinlock_acquire(&s_lock);
    return st;
}

void JobControl::ReleaseLock(int state) {
    spinlock_release(&s_lock);
    Processor::EnableInterrupts(state);
}

TTY* JobControl::LoadCTTY(Process* p) {
    return __atomic_load_n(&p->m_ctty, __ATOMIC_ACQUIRE);
}

void JobControl::StoreCTTY(Process* p, TTY* tty) {
    __atomic_store_n(&p->m_ctty, tty, __ATOMIC_RELEASE);
}

void JobControl::SetTTYSession(TTY* tty, int64_t sid, int64_t pgid) {
    __atomic_store_n(&tty->m_session, sid, __ATOMIC_RELEASE);
    __atomic_store_n(&tty->m_foregroundPGID, pgid, __ATOMIC_RELEASE);
}

bool JobControl::IsSessionLeader(Process* p) {
    return p->GetPID() == p->GetSID();
}

void JobControl::AttachLocked(TTY* tty, Process* p) {
    tty->Retain();
    StoreCTTY(p, tty);
    p->m_ttyOldPGRP = -1;
    SetTTYSession(tty, p->GetSID(), p->GetPGID());
}

void JobControl::ClearSessionLocked(int64_t sid, TTY* tty) {
    Scheduler::g_Processes.ForEach([&](int64_t, Process* q) -> bool {
        if (q->GetSID() == sid && LoadCTTY(q) == tty) {
            StoreCTTY(q, nullptr);
            tty->Release();
        }
        return true;
    });
}

void JobControl::Disassociate(Process* leader, bool onExit) {
    TTYRef tty = GetCTTY(leader);

    if (tty) {
        int64_t fg = tty->GetForegroundPGID();
        if (fg > 0) {
            Scheduler::SignalProcessGroup(fg, SIGHUP);
            if (!onExit)
                Scheduler::SignalProcessGroup(fg, SIGCONT);
        }
    } else {
        if (onExit) {
            int st = AcquireLock();
            int64_t old = leader->m_ttyOldPGRP;
            leader->m_ttyOldPGRP = -1;
            ReleaseLock(st);
            if (old > 0) {
                Scheduler::SignalProcessGroup(old, SIGHUP);
                Scheduler::SignalProcessGroup(old, SIGCONT);
            }
        }
        return;
    }

    Scheduler::LockProcessList();
    int st = AcquireLock();
    leader->m_ttyOldPGRP = -1;
    TTY* cur = LoadCTTY(leader);
    if (cur != nullptr && cur == tty.Get()) {
        if (cur->GetSession() == leader->GetSID())
            SetTTYSession(cur, -1, -1);
        ClearSessionLocked(leader->GetSID(), cur);
    }
    ReleaseLock(st);
    Scheduler::UnlockProcessList();
}

void JobControl::ReleaseOwn(Process* p) {
    int st = AcquireLock();
    TTY* tty = LoadCTTY(p);
    StoreCTTY(p, nullptr);
    ReleaseLock(st);
    if (tty != nullptr)
        tty->Release();
}
