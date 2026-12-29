/* SPDX-License-Identifier: GPL-2.0-or-later */
/* MCFG: where PCI is in memory. The layout is in the PCI Firmware Specification, ACPI 5.2.6 only reserves
   the letters. What is refused and what is only remarked: acpi.h. */

#include "internal.h"

enum {
    MCFG_RESERVED = 36, /* 8 bytes */
    MCFG_RANGES = 44,
    RANGE_LENGTH = 16,
    RANGE_RESERVED = 12,
};

/* 32 devices with 8 functions of 4096 bytes. */
#define BYTES_PER_BUS (1u << 20)

bool acpi_read_mcfg(const struct acpi_table *table, struct acpi_mcfg *mcfg, struct acpi_remarks *remarks) {
    mcfg->count = 0;
    if (table->length < MCFG_RANGES) {
        remark_in(remarks, ACPI_SHORT, table, 4);
        return false;
    }
    if (get64(table->bytes + MCFG_RESERVED) != 0)
        remark_in(remarks, ACPI_RESERVED, table, MCFG_RESERVED);

    /* At most length / 16 rounds, each with one look at the ranges that were kept. */
    uint32_t at = MCFG_RANGES;
    for (; table->length - at >= RANGE_LENGTH; at += RANGE_LENGTH) {
        const uint8_t *bytes = table->bytes + at;
        struct acpi_pci_range range = {.address = get64(bytes),
                                       .segment = get16(bytes + 8),
                                       .first_bus = bytes[10],
                                       .last_bus = bytes[11]};
        if (get32(bytes + RANGE_RESERVED) != 0)
            remark_in(remarks, ACPI_RESERVED, table, at + RANGE_RESERVED);
        if (range.address == 0) {
            remark_in(remarks, ACPI_NO_ADDRESS, table, at);
            continue;
        }
        if (range.first_bus > range.last_bus) {
            remark_in(remarks, ACPI_VALUE, table, at + 10);
            continue;
        }
        if (range.address % BYTES_PER_BUS != 0 ||
            range.address > UINT64_MAX - ((range.last_bus + 1ull) * BYTES_PER_BUS - 1))
            remark_in(remarks, ACPI_BAD_ADDRESS, table, at);
        uint32_t kept = mcfg->count < mcfg->room ? mcfg->count : mcfg->room;
        for (uint32_t i = 0; i < kept; i++) {
            const struct acpi_pci_range *old = &mcfg->ranges[i];
            if (old->segment == range.segment && old->first_bus <= range.last_bus &&
                range.first_bus <= old->last_bus) {
                remark_in(remarks, ACPI_TWICE, table, at);
                break;
            }
        }
        if (mcfg->count < mcfg->room)
            mcfg->ranges[mcfg->count] = range;
        mcfg->count++;
    }
    if (at != table->length)
        remark_in(remarks, ACPI_LEFTOVER, table, at);
    return true;
}
