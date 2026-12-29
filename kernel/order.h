/* SPDX-License-Identifier: GPL-2.0-or-later */
/* What this start is to do. QEMU hands it over as a file of its configuration device, so that one kernel does
   for all tries. */
#ifndef KERNEL_ORDER_H
#define KERNEL_ORDER_H

#include <stdbool.h>

void order_read(void);
/* Whether the order, words with commas between them, has this word. */
bool order_has(const char *word);
const char *order_text(void);

#endif
