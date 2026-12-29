/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Runs the AML of this machine, with its own registers. Only one CPU may do this. */
#ifndef KERNEL_RUNNING_H
#define KERNEL_RUNNING_H

#include <stdbool.h>

#include "aml.h"

/* One line for each device, CPU and root of PCI with what its methods return, then which registers were asked
   for and how much stack and room it took. */
void running_report(void);

/* For the times: how many ticks aml_start took, which is called once only, and the number of devices, each
   asked for the same as in running_report, but nothing is printed. 0 if nothing can be run. */
uint64_t running_start(void);
uint32_t running_ask(void);

/* The value for "off" from \_S5_. */
bool running_find_off(struct acpi_off *off);

/* Runs \_PTS, with which the firmware prepares for "off". Null if it was run or if there is none, otherwise
   the reason. */
const char *running_prepare_off(void);

#endif
