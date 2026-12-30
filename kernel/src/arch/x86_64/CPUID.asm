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

global x86_64_CPUID

x86_64_CPUID:
    push rbp
    mov rbp, rsp

    push rbx

    xor rax, rax
    xor rcx, rcx

    mov eax, edi
    mov ecx, esi
    cpuid

    shl rbx, 32
    or rax, rbx

    shl rdx, 32
    or rdx, rcx

    pop rbx

    mov rsp, rbp
    pop rbp
    ret
