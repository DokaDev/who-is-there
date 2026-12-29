/* SPDX-License-Identifier: GPL-2.0-or-later */
/* SRAT: which CPU belongs to which domain. ACPI 5.2.16. What is refused and what is only remarked: acpi.h. */

#include "internal.h"

enum {
    SRAT_ENTRIES = 48,
    CPU_ENABLED = 1,
};

enum entry_type {
    LOCAL_APIC = 0,        /* 5.2.16.1 */
    MEMORY = 1,            /* 5.2.16.2 */
    LOCAL_X2APIC = 2,      /* 5.2.16.3 */
    GENERIC_INITIATOR = 5, /* 5.2.16.6 */
    GENERIC_PORT = 6,      /* 5.2.16.7 */
};

/* 0 for types that are unknown or belong to other kinds of machines. */
static uint8_t length_of(uint8_t type) {
    switch (type) {
    case LOCAL_APIC:
        return 16;
    case MEMORY:
        return 40;
    case LOCAL_X2APIC:
        return 24;
    case GENERIC_INITIATOR:
    case GENERIC_PORT:
        return 32;
    default:
        return 0;
    }
}

static void add_cpu(struct acpi_srat *srat, struct acpi_cpu_domain cpu, const struct acpi_table *table,
                    uint32_t offset, struct acpi_remarks *remarks) {
    uint32_t kept = srat->count < srat->room ? srat->count : srat->room;
    for (uint32_t i = 0; i < kept; i++) {
        struct acpi_cpu_domain *old = &srat->cpus[i];
        if (old->apic_id != cpu.apic_id)
            continue;
        if (old->enabled && cpu.enabled)
            remark_in(remarks, old->domain == cpu.domain ? ACPI_TWICE : ACPI_DIFFERENT, table, offset);
        else if (cpu.enabled)
            *old = cpu;
        return;
    }
    if (srat->count < srat->room)
        srat->cpus[srat->count] = cpu;
    srat->count++;
}

bool acpi_read_srat(const struct acpi_table *table, struct acpi_srat *srat, struct acpi_remarks *remarks) {
    srat->count = 0;
    if (table->length < SRAT_ENTRIES) {
        remark_in(remarks, ACPI_SHORT, table, 4);
        return false;
    }

    /* At most length / 2 rounds. Each looks at no more CPUs than there is room for. */
    struct acpi_entry entry;
    uint32_t at = SRAT_ENTRIES;
    while (acpi_next_entry(table, &at, &entry, remarks)) {
        const uint8_t *bytes = entry.bytes;
        uint8_t expected = length_of(entry.type);
        if (expected == 0) {
            remark_in(remarks, ACPI_ENTRY_TYPE, table, entry.offset);
            continue;
        }
        if (entry.length != expected)
            remark_in(remarks, ACPI_ENTRY_LENGTH, table, entry.offset);
        if (entry.length < expected)
            continue;
        struct acpi_cpu_domain cpu;
        uint32_t flags_at;
        if (entry.type == LOCAL_APIC) {
            flags_at = 4;
            cpu.apic_id = bytes[3];
            cpu.domain = bytes[2];
            /* Version 1 of the table has only the low byte, the others are reserved in it. */
            if (table->revision >= 2)
                cpu.domain |= (uint32_t)bytes[9] << 8 | (uint32_t)bytes[10] << 16 | (uint32_t)bytes[11] << 24;
        } else if (entry.type == LOCAL_X2APIC) {
            flags_at = 12;
            cpu.domain = get32(bytes + 4);
            cpu.apic_id = get32(bytes + 8);
        } else {
            continue;
        }
        uint32_t flags = get32(bytes + flags_at);
        cpu.enabled = flags & CPU_ENABLED;
        if (flags & ~(uint32_t)CPU_ENABLED)
            remark_in(remarks, ACPI_RESERVED, table, entry.offset + flags_at);
        add_cpu(srat, cpu, table, entry.offset, remarks);
    }
    return true;
}
