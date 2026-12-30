; Copyright (©) 2024-2026  Frosty515

; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

; This program is distributed in the hope that it will be useful,
; but WITHOUT ANY WARRANTY; without even the implied warranty of
; MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
; GNU General Public License for more details.

; You should have received a copy of the GNU General Public License
; along with this program.  If not, see <https://www.gnu.org/licenses/>.

[bits 64]

global spinlock_acquire
spinlock_acquire:
    push rbp
    mov rbp, rsp
.check:
    lock bts QWORD [rdi], 0
    jc .spin_with_pause
    mov rsp, rbp
    pop rbp
    ret

.spin_with_pause:
    pause
    test QWORD [rdi], 1
    jnz .spin_with_pause
    jmp .check

global spinlock_release
spinlock_release:
    push rbp
    mov rbp, rsp
    mov QWORD [rdi], 0
    mov rsp, rbp
    pop rbp
    ret

global spinlock_acquire_int
spinlock_acquire_int:
    push rbp
    mov rbp, rsp
    pushf
    pop rax
    and eax, 1 << 9
    cli
.check:
    lock bts QWORD [rdi], 0
    jc .spin_with_pause
    or DWORD [rdi], eax
    mov rsp, rbp
    pop rbp
    ret

.spin_with_pause:
    pause
    test QWORD [rdi], 1
    jnz .spin_with_pause
    jmp .check

global spinlock_release_int
spinlock_release_int:
    push rbp
    mov rbp, rsp
    mov rax, QWORD [rdi]
    mov QWORD [rdi], 0
    test rax, 1 << 9
    jz .end
    sti
.end:
    mov rsp, rbp
    pop rbp
    ret
