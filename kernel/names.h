/* SPDX-License-Identifier: GPL-2.0-or-later */
/* What the kernel takes from the names in AML: the roots of PCI, and the devices that cannot be asked. Read
   only, nothing is run. */
#ifndef KERNEL_NAMES_H
#define KERNEL_NAMES_H

#include "aml.h"

/* Reads all names. Prints nothing. False if there was no room for all: those before that are right. */
bool names_read(void);
const struct aml_names *names_get(void);

/* Calls pci_add_root for each root of PCI whose bus is known without running AML, and prints all of them. */
void names_add_roots(void);

/* One line for each device that says what it is (_HID). */
void names_print_devices(void);

#endif
