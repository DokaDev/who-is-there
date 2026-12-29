/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Wakes the other CPUs. Each one says who it is, then halts with interrupts off, until it is called again. */
#ifndef KERNEL_CPUS_H
#define KERNEL_CPUS_H

/* Room for so many in one call. Each has a stack of 4096 bytes. */
#define OTHERS_MOST 256

#include <stdbool.h>
#include <stdint.h>

/* The number of a CPU, as each place that knows it says. */
struct cpu_numbers {
    uint32_t leaf_1; /* 8 bits */
    uint32_t leaf_b, leaf_1f, leaf_8000001e;
    uint32_t apic; /* the register of its interrupt controller, 8 bits if not `x2` */
    bool has_b, has_1f, has_8000001e;
    bool x2;
};

struct cpu_numbers cpu_read_numbers(void);

/* Registers that have to be the same on every CPU, since all use the same page tables and memory. */
struct cpu_state {
    uint64_t cr0, cr3, cr4, efer, pat;
};
/* The widest of them that is there. */
uint32_t cpu_number(const struct cpu_numbers *numbers);

struct cpu_call {
    uint32_t arrived;  /* began at the page below 1 MiB */
    uint32_t reported; /* reached C, and are in the list if there is room */
    bool sent;
    uint64_t start; /* from INIT to the first "start", in ticks */
    uint64_t last;  /* from INIT to the last report, in ticks */
};

/* Takes memory below 1 MiB and keeps it. False if there is none. */
bool cpus_prepare(void);

enum { CPUS_AFTER_INIT = 10000 }; /* us, as Intel's manual has it */

/* INIT, `wait_us`, start, 200 us, start. Then waits until `expected` CPUs have reported or the limit is over.
   Whoever has not reported by then is stopped, so that it cannot come during the next call. */
struct cpu_call cpus_call_all(uint32_t expected, uint64_t wait_us, uint64_t limit_us);
struct cpu_call cpus_call_one(uint32_t id, uint64_t wait_us, uint64_t limit_us);

/* From now on every CPU that is called takes so much longer until it reports. */
void cpus_set_late(uint64_t us);

/* Who reported in the last call. */
const struct cpu_numbers *cpus_reported(uint32_t i);
/* Whether it had the same state as the CPU that asks. */
bool cpus_has_same_state(uint32_t i);

#endif
