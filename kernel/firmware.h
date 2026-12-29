/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The tables of the firmware, read once by the library and kept here. */
#ifndef KERNEL_FIRMWARE_H
#define KERNEL_FIRMWARE_H

#include <stdbool.h>
#include <stdint.h>

#include "acpi.h"

/* Finds the tables and reads those that the kernel needs. Prints nothing. */
void firmware_read(uint64_t rsdp);
void firmware_print(void);

/* Maps the registers of PCI, if there is a table that says where they are. Once only. */
void firmware_map_pci(void);

/* Prints what the library has remarked since the last time. */
void firmware_print_remarks(void);

/* For whoever goes on reading. */
struct acpi_remarks *firmware_remarks(void);

/* Null if the machine has no table of the kind, or none that can be used. */
const struct acpi_madt *firmware_madt(void);
const struct acpi_fadt *firmware_fadt(void);

/* The tables with AML: the DSDT first, then every SSDT. The count is 0 if there is no DSDT. */
const struct acpi_table *firmware_aml(uint32_t *count);

#endif
