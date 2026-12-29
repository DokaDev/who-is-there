/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "exceptions.h"

#include <stdint.h>

#include "cpu.h"
#include "print.h"

enum { VECTORS = 32, DOUBLE_FAULT = 8 };

struct [[gnu::packed]] table_pointer {
    uint16_t limit;
    uint64_t base;
};

struct [[gnu::packed]] task_state {
    uint32_t reserved0;
    uint64_t stack_for_ring[3];
    uint64_t reserved1;
    uint64_t stack_for_gate[7];
    uint64_t reserved2;
    uint16_t reserved3;
    uint16_t io_map;
};
static_assert(sizeof(struct task_state) == 104);

struct pushed {
    uint64_t vector, error, rip, cs, flags, rsp, ss;
};

extern const uint8_t exception_stubs[VECTORS][16];
void load_segments(const struct table_pointer *gdt, const struct table_pointer *idt);
[[noreturn]] void exception_report(const struct pushed *pushed);

static struct task_state task_state;
/* Nothing, code, data, two for the task state. */
static uint64_t gdt[5] = {0, 0x00af9b000000ffff, 0x00cf93000000ffff};
/* The other CPUs have no task state and so no stack of their own for a double fault. A gate that asks for one
   would make a triple fault out of it. */
static uint64_t gates[VECTORS][2], gates_other[VECTORS][2];
alignas(16) static uint8_t double_fault_stack[4096];

static void set_gate(uint64_t gate[static 2], unsigned vector, unsigned stack) {
    uint64_t address = (uint64_t)exception_stubs[vector];
    gate[0] = (address & 0xffff) | 0x08 << 16 | (uint64_t)stack << 32 | 0x8e00ull << 32 |
              (address >> 16 & 0xffff) << 48;
    gate[1] = address >> 32;
}

static void load(uint64_t table[static VECTORS][2]) {
    struct table_pointer gdt_pointer = {sizeof gdt - 1, (uint64_t)gdt};
    struct table_pointer idt_pointer = {VECTORS * 16 - 1, (uint64_t)table};
    load_segments(&gdt_pointer, &idt_pointer);
}

void exceptions_init(void) {
    for (unsigned vector = 0; vector < VECTORS; vector++) {
        set_gate(gates[vector], vector, vector == DOUBLE_FAULT ? 1 : 0);
        set_gate(gates_other[vector], vector, 0);
    }
    task_state.stack_for_gate[0] = (uint64_t)(double_fault_stack + sizeof double_fault_stack);
    task_state.io_map = sizeof task_state;
    uint64_t base = (uint64_t)&task_state;
    gdt[3] = (sizeof task_state - 1) | (base & 0xffffff) << 16 | 0x89ull << 40 | (base >> 24 & 0xff) << 56;
    gdt[4] = base >> 32;
    load(gates);
    __asm__ volatile("ltr %w0" : : "r"(0x18));
}

void exceptions_init_other(void) { load(gates_other); }

void exception_report(const struct pushed *pushed) {
    panic("exception %lu error=%lx rip=%lx rsp=%lx cr2=%lx cpu=%u", pushed->vector, pushed->error,
          pushed->rip, pushed->rsp, read_cr2(), cpuid(1, 0).b >> 24);
}
