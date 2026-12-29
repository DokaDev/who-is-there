/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef KERNEL_SERIAL_H
#define KERNEL_SERIAL_H

#include <stdbool.h>
#include <stdint.h>

void serial_init(void);
void serial_send(char byte);
/* False if nothing has come. */
bool serial_receive(char *byte);

#endif
