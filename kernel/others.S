/* SPDX-License-Identifier: GPL-2.0-or-later */
/* How every other CPU gets from its first instruction to C. */
.intel_syntax noprefix

/* Offsets in struct others_start, which checks them. */
.set start_arrived, 0
.set start_low_cr3, 4
.set start_cr0, 8
.set start_cr4, 12
.set start_cr3, 16
.set start_entry, 24
.set start_jump32, 32
.set start_jump64, 40
.set start_gdt, 46

/* This part is copied to a page below 1 MiB. The CPU begins there with 16 bits and CS = address / 16. The
   struct is at the beginning of the next half page. */
.set start, 2048
.set OTHERS_MOST, 256

.section .rodata.others, "a", @progbits
.balign 16
.global others_code
others_code:
.code16
    cli
    cld
    mov ax, cs
    mov ds, ax
    /* Before anything can go wrong: a CPU that is counted here and does not reach C is lost on the way. */
    lock inc dword ptr [start + start_arrived]
    xor ebx, ebx
    mov bx, ax
    shl ebx, 4
    lgdt [start + start_gdt]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    jmp fword ptr [start + start_jump32]

.code32
.global others_code32
others_code32:
    mov eax, 0x10
    mov ds, eax
    mov es, eax
    mov ss, eax
    mov eax, [ebx + start + start_cr4]
    mov cr4, eax
    mov eax, [ebx + start + start_low_cr3]
    mov cr3, eax
    mov ecx, 0xc0000080             /* EFER */
    rdmsr
    or eax, 1 << 8 | 1 << 11        /* long mode, no execute */
    wrmsr
    /* The value of the first CPU. After INIT the caches are off, which ends here too. */
    mov eax, [ebx + start + start_cr0]
    mov cr0, eax
    jmp fword ptr [ebx + start + start_jump64]

.code64
.global others_code64
others_code64:
    mov rax, [rbx + start + start_entry]
    jmp rax
.global others_code_end
others_code_end:

.text
/* In the upper half, still with the tables of the copy. */
.global others_entry
others_entry:
    mov rax, [rbx + start + start_cr3]
    mov cr3, rax
    mov edi, 1
    lock xadd [rip + others_tickets], edi
    cmp edi, OTHERS_MOST
    jae 1f
    mov eax, edi
    shl rax, 12
    lea rsp, [rip + others_stacks + 4096]
    add rsp, rax
    xor ebp, ebp
    call others_main
1:  cli
    hlt
    jmp 1b

.section .note.GNU-stack, "", @progbits
