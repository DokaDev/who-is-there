/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The local interrupt controller, only as far as it is needed to call other CPUs. */
#ifndef KERNEL_APIC_H
#define KERNEL_APIC_H

#include <stdbool.h>
#include <stdint.h>

enum : uint32_t {
    APIC_INIT = 0x4500,  /* and bit 14, which is "assert" */
    APIC_START = 0x4600, /* plus the number of the page */
};

/* Finds the registers through the CPU itself. Returns their physical address. */
uint64_t apic_init(void);

/* Numbers from 255 on can be called only with this. False if the CPU does not have it. */
bool apic_use_x2(void);
bool apic_is_x2(void);

/* Number of the CPU that asks, from the register. */
uint32_t apic_id(void);

/* False if it was not sent within the limit in time, or if the number needs apic_use_x2. */
bool apic_call(uint32_t id, uint32_t what);
bool apic_call_all_others(uint32_t what);

#endif
