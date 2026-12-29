/* SPDX-License-Identifier: GPL-2.0-or-later */
/* HPET: a timer in memory. The layout is in the IA-PC HPET Specification 1.0a, 3.2.4. What is refused and
   what is only remarked: acpi.h. */

#include "internal.h"

enum {
    HPET_BLOCK_ID = 36,
    HPET_REGISTERS = 40,
    HPET_NUMBER = 52,
    HPET_LEAST_TICKS = 53,
    HPET_PROTECTION = 55,
    HPET_LENGTH = 56,
};

bool acpi_read_hpet(const struct acpi_table *table, struct acpi_hpet *hpet, struct acpi_remarks *remarks) {
    if (table->length < HPET_LENGTH) {
        remark_in(remarks, ACPI_SHORT, table, 4);
        return false;
    }
    hpet->block_id = get32(table->bytes + HPET_BLOCK_ID);
    hpet->registers = get_register(table->bytes + HPET_REGISTERS);
    hpet->number = table->bytes[HPET_NUMBER];
    hpet->least_ticks = get16(table->bytes + HPET_LEAST_TICKS);
    hpet->protection = table->bytes[HPET_PROTECTION];
    if (hpet->registers.address == 0) {
        remark_in(remarks, ACPI_NO_ADDRESS, table, HPET_REGISTERS + 4);
        return false;
    }
    if (hpet->registers.space > ACPI_IN_PORTS)
        remark_in(remarks, ACPI_VALUE, table, HPET_REGISTERS);
    /* The registers fill 1024 bytes. */
    if (hpet->registers.address % 1024 != 0)
        remark_in(remarks, ACPI_BAD_ADDRESS, table, HPET_REGISTERS + 4);
    if (table->length != HPET_LENGTH)
        remark_in(remarks, ACPI_LEFTOVER, table, HPET_LENGTH);
    return true;
}
