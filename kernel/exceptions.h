/* SPDX-License-Identifier: GPL-2.0-or-later */
/* An exception prints a report and ends the machine. Without handlers it would start again without a word. */
#ifndef KERNEL_EXCEPTIONS_H
#define KERNEL_EXCEPTIONS_H

/* For the CPU that starts the kernel. */
void exceptions_init(void);

/* For every other CPU, on that CPU. */
void exceptions_init_other(void);

#endif
