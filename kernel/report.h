/* SPDX-License-Identifier: GPL-2.0-or-later */
/* What every way has found, one line for each find, as tools/ reads it. */
#ifndef KERNEL_REPORT_H
#define KERNEL_REPORT_H

/* Lets tools/ ask QEMU now, and waits until it has. */
void report_ask(void);

/* CPUs: what the table says, what CPUID says, who comes. */
void report_cpus(void);

void report_pci(void);

/* The value for switching off, by each way. */
void report_off(void);

/* What is found by running AML, with the value for switching off. The names that were read are gone then. */
void report_run(void);

#endif
