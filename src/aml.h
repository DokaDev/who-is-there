/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef WHO_AML_H
#define WHO_AML_H

/* AML: the programs of the firmware in the DSDT and the SSDTs. */

#include "acpi.h"

/* Every function here gets the DSDT and all SSDTs as one list, the DSDT first. */

/* The value of SLP_TYP for each of the two PM1 control registers that switches the machine off. */
struct acpi_off {
    uint64_t table;  /* the address of the table where it was found */
    uint32_t offset; /* of the letters _S5_ in that table */
    uint8_t pm1a;
    uint8_t pm1b;
};

/* Three ways to find it. Each returns false if it found nothing: 0 is a value like others.

   As many small kernels do it: the first _S5_ in the DSDT, with the byte for a name before it and the one for
   a package after it. What follows the length and the number of elements is taken for the values, whatever it
   is; only the byte that announces a number of 8 bits is stepped over. */
bool acpi_off_by_letters(const struct acpi_table *tables, uint32_t count, struct acpi_off *off);

/* Every _S5_ in all tables, until one has a package whose first elements are numbers. Nothing is guessed, but
   the letters could still be in the middle of something else, or in code that is not run. */
bool acpi_off_by_bytes(const struct acpi_table *tables, uint32_t count, struct acpi_off *off);

#endif
