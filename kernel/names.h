/* SPDX-License-Identifier: GPL-2.0-or-later */
/* What the kernel takes from the names in AML: the roots of PCI, and the devices that cannot be asked. Read
   only, nothing is run: for that see running.h. */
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

/* For running.c, which fills the same list anew: what was read is gone then. */
struct aml_names *names_for_running(void);
void names_print_path(uint32_t name);
/* A name like PNP0A08 in the 32 bits that AML has for it: three letters of 5 bits and four digits, with the
   bytes the other way round. */
void names_unpack(uint32_t number, char text[static 8]);

#endif
