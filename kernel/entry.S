/* SPDX-License-Identifier: GPL-2.0-or-later */
.intel_syntax noprefix

.section .text.entry, "ax", @progbits
.global _start
_start:
    /* RDI is the boot info and stays where it is, as the first argument. */
    cli
    cld
    lea rsp, [rip + stack_top]
    xor ebp, ebp
    call kernel_main
    ud2

.text
/* void load_segments(const struct table_pointer *gdt, const struct table_pointer *idt) */
.global load_segments
load_segments:
    lgdt [rdi]
    lidt [rsi]
    mov eax, 0x10
    mov ds, eax
    mov es, eax
    mov ss, eax
    xor eax, eax
    mov fs, eax
    mov gs, eax
    pop rax
    push 0x08
    push rax
    retfq

/* Every stub has the same size: number n is at exception_stubs + 16 * n. The CPU pushes an error code for
   some of them only. */
.balign 16
.global exception_stubs
exception_stubs:
.set vector, 0
.rept 32
    .balign 16
    .if !(vector == 8 || (vector >= 10 && vector <= 14) || vector == 17 || vector == 21 || vector == 29 || vector == 30)
    push 0
    .endif
    push vector
    jmp exception_common
    .set vector, vector + 1
.endr

.balign 16
exception_common:
    mov rdi, rsp
    cld
    and rsp, -16
    call exception_report
    ud2

.section .note.GNU-stack, "", @progbits
