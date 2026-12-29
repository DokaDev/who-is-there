/* SPDX-License-Identifier: GPL-2.0-or-later */
/* What every way has found, one line for each find, as tools/ reads it. */
#ifndef KERNEL_REPORT_H
#define KERNEL_REPORT_H

/* Lets tools/ ask QEMU now, and waits until it has. */
void report_ask(void);

void report_pci(void);

#endif
