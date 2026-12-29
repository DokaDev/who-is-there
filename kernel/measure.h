/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef KERNEL_MEASURE_H
#define KERNEL_MEASURE_H

#include <stdint.h>

/* How long each way takes, many times over, in nanoseconds. Prints a line for each. */
void measure(uint64_t rsdp);

/* The same for running AML. */
void measure_running(void);

#endif
