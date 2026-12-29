/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Limits in time, and times: the time stamp counter, compared once with the old timer of a PC. */
#ifndef KERNEL_CLOCK_H
#define KERNEL_CLOCK_H

#include <stdint.h>

void clock_init(void);
uint64_t clock_ticks_per_ms(void);
uint64_t clock_microseconds(uint64_t ticks);
uint64_t clock_ticks(uint64_t microseconds);
void clock_wait(uint64_t microseconds);

#endif
