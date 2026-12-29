/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The tables of the firmware, read once by the library and kept here. */
#ifndef KERNEL_FIRMWARE_H
#define KERNEL_FIRMWARE_H

#include <stdbool.h>
#include <stdint.h>

#include "acpi.h"

/* Finds the tables and prints them, and reads those that the kernel needs. Maps the registers of PCI if there is a
   table for them. */
void firmware_read(uint64_t rsdp);

/* Prints what the library has remarked since the last time. */
void firmware_print_remarks(void);

/* Null if the machine has no table of the kind, or none that can be used. */
const struct acpi_madt *firmware_madt(void);
const struct acpi_fadt *firmware_fadt(void);

#endif
