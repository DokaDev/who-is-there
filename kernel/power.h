/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Switching off and starting again, through the registers that the FADT names. */
#ifndef KERNEL_POWER_H
#define KERNEL_POWER_H

#include <stdint.h>

#include "acpi.h"

/* Both return only if the machine is still on one second later, with the reason if one is known. `type_a` and
   `type_b` are the values for the two control registers, from \_S5 in AML. */
const char *power_off(const struct acpi_fadt *fadt, uint8_t type_a, uint8_t type_b);
const char *power_reset(const struct acpi_fadt *fadt);

#endif
