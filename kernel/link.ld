/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The stack is a segment of its own with a page below it that is in no segment: the loader leaves gaps
   unmapped, so a stack that runs over its end is a page fault and not a change of other data. */
ENTRY(_start)

PHDRS
{
    code     PT_LOAD FLAGS(5); /* read, execute */
    constant PT_LOAD FLAGS(4); /* read */
    variable PT_LOAD FLAGS(6); /* read, write */
    stack    PT_LOAD FLAGS(6);
}

SECTIONS
{
    . = 0xffffffff80000000;
    .text : { KEEP(*(.text.entry)) *(.text .text.*) } :code

    . = ALIGN(4096);
    .rodata : { *(.rodata .rodata.*) *(.data.rel.ro .data.rel.ro.*) } :constant

    . = ALIGN(4096);
    .data : { *(.data .data.*) } :variable
    .bss : { *(.bss .bss.*) *(COMMON) } :variable

    . = ALIGN(4096) + 4096;
    .stack (NOLOAD) : { stack_bottom = .; . += 128K; stack_top = .; } :stack

    /DISCARD/ : { *(.eh_frame .eh_frame.*) *(.note .note.*) *(.comment) }
}
