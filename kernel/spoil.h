/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Tables that cannot be right, made from those of this machine in memory before anybody reads them. */
#ifndef KERNEL_SPOIL_H
#define KERNEL_SPOIL_H

#include <stdint.h>

/* Changes what the order says, see tools/boot.sh. The checksums stay right: it is what the tables say that is
   wrong. */
void spoil_tables(uint64_t rsdp);

#endif
