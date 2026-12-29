/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "spoil.h"

#include "acpi.h"
#include "cpu.h"
#include "order.h"
#include "physical.h"
#include "print.h"

enum { SUM = 9, MADT_ENTRIES = 44, MADT_CPU = 0, FADT_SMI_COMMAND = 48, FADT_RESET_SPACE = 116, NOBODY = 77 };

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

/* No port to turn ACPI on. It is turned off through this port before, because the bit that says so is 1 in
   every start otherwise, and nobody would see whether it is asked. */
static void spoil_smi(const struct acpi_table *table, struct acpi_remarks *remarks) {
    struct acpi_fadt fadt;
    if (!acpi_read_fadt(table, &fadt, remarks) || fadt.smi_command == 0 || fadt.smi_command > UINT16_MAX ||
        fadt.pm1a_control.space != ACPI_IN_PORTS)
        panic("no port to turn ACPI off");
    const uint16_t control = (uint16_t)fadt.pm1a_control.address;
    const uint16_t before = in16(control);
    out8((uint16_t)fadt.smi_command, fadt.acpi_disable);
    print("spoil ACPI turned off: pm1a_control before=%x after=%x\n", before, in16(control));
    for (uint32_t i = 0; i < 4; i++)
        change(table, FADT_SMI_COMMAND + i, 0);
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
    if (order_has("no-smi"))
        spoil_smi(fadt, &remarks);
}
