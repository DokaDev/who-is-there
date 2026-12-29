/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "spoil.h"

#include "acpi.h"
#include "cpu.h"
#include "order.h"
#include "physical.h"
#include "print.h"

enum { SUM = 9, MADT_ENTRIES = 44, MADT_CPU = 0, FADT_RESET_SPACE = 116, NOBODY = 77 };

static void change(const struct acpi_table *table, uint32_t at, uint8_t value) {
    uint8_t *bytes = (uint8_t *)table->bytes;
    bytes[SUM] = (uint8_t)(bytes[SUM] + bytes[at] - value);
    bytes[at] = value;
}

static void spoil_madt(const struct acpi_table *madt) {
    if (order_has("no-madt")) {
        change(madt, 0, 'X');
        return;
    }
    const uint8_t own = (uint8_t)(cpuid(1, 0).b >> 24);
    for (uint32_t at = MADT_ENTRIES; at + 8 <= madt->length && madt->bytes[at + 1];
         at += madt->bytes[at + 1]) {
        if (madt->bytes[at] != MADT_CPU)
            continue;
        if (order_has("no-enabled"))
            change(madt, at + 4, 0);
        if (order_has("not-listed") && madt->bytes[at + 3] == own)
            change(madt, at + 3, NOBODY);
    }
}

void spoil_tables(uint64_t rsdp) {
    struct acpi_table list[64];
    struct acpi_tables tables = {.list = list, .room = sizeof list / sizeof *list};
    struct acpi_remarks remarks = {};
    if (!acpi_find_tables(&physical_memory, rsdp, &tables, &remarks) || tables.count > tables.room)
        panic("no tables to spoil");
    const struct acpi_table *madt = acpi_get_table(&tables, "APIC", &remarks);
    const struct acpi_table *fadt = acpi_get_table(&tables, "FACP", &remarks);
    if (!madt || !fadt)
        panic("no tables to spoil");
    spoil_madt(madt);
    /* Some real machines name the port cf9 like this. */
    if (order_has("low-reset"))
        change(fadt, FADT_RESET_SPACE, ACPI_IN_MEMORY);
}
