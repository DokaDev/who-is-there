/* SPDX-License-Identifier: GPL-2.0-or-later */
/* MADT: CPUs and interrupt controllers. ACPI 5.2.12. What is refused and what is only remarked: acpi.h. */

#include "internal.h"

enum {
    MADT_LOCAL_APIC = 36,
    MADT_FLAGS = 40,
    MADT_ENTRIES = 44,

    HAS_8259 = 1, /* PCAT_COMPAT */

    CPU_ENABLED = 1,
    CPU_ONLINE_CAPABLE = 2,

    OVERRIDE_FLAGS = 0xf,
};

enum entry_type {
    LOCAL_APIC = 0,           /* 5.2.12.2 */
    IO_APIC = 1,              /* 5.2.12.3 */
    SOURCE_OVERRIDE = 2,      /* 5.2.12.5 */
    NMI_SOURCE = 3,           /* 5.2.12.6 */
    LOCAL_APIC_NMI = 4,       /* 5.2.12.7 */
    LOCAL_APIC_OVERRIDE = 5,  /* 5.2.12.8 */
    PLATFORM_INTERRUPT = 8,   /* 5.2.12.11 */
    LOCAL_X2APIC = 9,         /* 5.2.12.12 */
    LOCAL_X2APIC_NMI = 10,    /* 5.2.12.13 */
    MULTIPROCESSOR_WAKE = 16, /* 5.2.12.19 */
};

/* 0 for types that are unknown or belong to other kinds of machines. */
static uint8_t length_of(uint8_t type) {
    switch (type) {
    case LOCAL_APIC:
    case NMI_SOURCE:
        return 8;
    case IO_APIC:
    case LOCAL_APIC_OVERRIDE:
    case LOCAL_X2APIC_NMI:
        return 12;
    case SOURCE_OVERRIDE:
        return 10;
    case LOCAL_APIC_NMI:
        return 6;
    case PLATFORM_INTERRUPT:
    case LOCAL_X2APIC:
    case MULTIPROCESSOR_WAKE:
        return 16;
    default:
        return 0;
    }
}

static uint32_t kept(uint32_t count, uint32_t room) { return count < room ? count : room; }

static void add_cpu(struct acpi_madt *madt, struct acpi_cpu cpu, const struct acpi_table *table,
                    uint32_t offset, struct acpi_remarks *remarks) {
    bool usable = cpu.enabled || cpu.online_capable;
    bool same_uid = false;
    uint32_t count = kept(madt->cpu_count, madt->cpu_room);
    for (uint32_t i = 0; i < count; i++) {
        struct acpi_cpu *old = &madt->cpus[i];
        bool old_usable = old->enabled || old->online_capable;
        if (old->apic_id != cpu.apic_id) {
            same_uid |= usable && old_usable && old->uid == cpu.uid;
            continue;
        }
        if (usable && old_usable) {
            if ((old->in_apic && cpu.in_apic) || (old->in_x2apic && cpu.in_x2apic))
                remark_in(remarks, ACPI_TWICE, table, offset);
            if (old->uid != cpu.uid || old->enabled != cpu.enabled)
                remark_in(remarks, ACPI_DIFFERENT, table, offset);
        } else if (usable) {
            old->uid = cpu.uid;
            old->enabled = cpu.enabled;
            old->online_capable = cpu.online_capable;
        }
        old->in_apic |= cpu.in_apic;
        old->in_x2apic |= cpu.in_x2apic;
        return;
    }
    if (same_uid)
        remark_in(remarks, ACPI_TWICE, table, offset);
    if (madt->cpu_count < madt->cpu_room)
        madt->cpus[madt->cpu_count] = cpu;
    madt->cpu_count++;
}

static void read_cpu(struct acpi_madt *madt, const struct acpi_entry *entry, const struct acpi_table *table,
                     struct acpi_remarks *remarks) {
    const uint8_t *bytes = entry->bytes;
    struct acpi_cpu cpu = {0};
    uint32_t flags;
    bool everyone;
    if (entry->type == LOCAL_APIC) {
        cpu.in_apic = true;
        cpu.uid = bytes[2];
        cpu.apic_id = bytes[3];
        everyone = cpu.apic_id == 0xff;
        flags = get32(bytes + 4);
    } else {
        cpu.in_x2apic = true;
        cpu.apic_id = get32(bytes + 4);
        everyone = cpu.apic_id == UINT32_MAX;
        flags = get32(bytes + 8);
        cpu.uid = get32(bytes + 12);
        if (get16(bytes + 2) != 0)
            remark_in(remarks, ACPI_RESERVED, table, entry->offset + 2);
    }
    cpu.enabled = flags & CPU_ENABLED;
    cpu.online_capable = flags & CPU_ONLINE_CAPABLE;
    /* Online capable is reserved in an entry that is enabled. */
    if (flags & ~(uint32_t)(CPU_ENABLED | CPU_ONLINE_CAPABLE) || (cpu.enabled && cpu.online_capable))
        remark_in(remarks, ACPI_RESERVED, table, entry->offset + (cpu.in_apic ? 4 : 8));
    if (everyone) {
        /* The number for all CPUs at once cannot be the number of one. */
        if (cpu.enabled || cpu.online_capable)
            remark_in(remarks, ACPI_VALUE, table, entry->offset);
        return;
    }
    add_cpu(madt, cpu, table, entry->offset, remarks);
}

static void read_ioapic(struct acpi_madt *madt, const struct acpi_entry *entry,
                        const struct acpi_table *table, struct acpi_remarks *remarks) {
    struct acpi_ioapic ioapic = {
        .id = entry->bytes[2], .address = get32(entry->bytes + 4), .gsi_base = get32(entry->bytes + 8)};
    if (entry->bytes[3] != 0)
        remark_in(remarks, ACPI_RESERVED, table, entry->offset + 3);
    if (ioapic.address == 0) {
        remark_in(remarks, ACPI_NO_ADDRESS, table, entry->offset + 4);
        return;
    }
    uint32_t count = kept(madt->ioapic_count, madt->ioapic_room);
    for (uint32_t i = 0; i < count; i++) {
        const struct acpi_ioapic *old = &madt->ioapics[i];
        if (old->id == ioapic.id || old->address == ioapic.address || old->gsi_base == ioapic.gsi_base) {
            remark_in(remarks, ACPI_TWICE, table, entry->offset);
            break;
        }
    }
    if (madt->ioapic_count < madt->ioapic_room)
        madt->ioapics[madt->ioapic_count] = ioapic;
    madt->ioapic_count++;
}

static void read_override(struct acpi_madt *madt, const struct acpi_entry *entry,
                          const struct acpi_table *table, struct acpi_remarks *remarks) {
    struct acpi_override override = {
        .source = entry->bytes[3], .gsi = get32(entry->bytes + 4), .flags = get16(entry->bytes + 8)};
    /* The bus is always 0, ISA, which has 16 interrupts. */
    if (entry->bytes[2] != 0 || override.source > 15)
        remark_in(remarks, ACPI_VALUE, table, entry->offset + 2);
    if ((override.flags & ~OVERRIDE_FLAGS) != 0 || (override.flags & 3) == 2 ||
        (override.flags >> 2 & 3) == 2)
        remark_in(remarks, ACPI_RESERVED, table, entry->offset + 8);
    uint32_t count = kept(madt->override_count, madt->override_room);
    for (uint32_t i = 0; i < count; i++) {
        if (madt->overrides[i].source == override.source || madt->overrides[i].gsi == override.gsi) {
            remark_in(remarks, ACPI_TWICE, table, entry->offset);
            break;
        }
    }
    if (madt->override_count < madt->override_room)
        madt->overrides[madt->override_count] = override;
    madt->override_count++;
}

bool acpi_read_madt(const struct acpi_table *table, struct acpi_madt *madt, struct acpi_remarks *remarks) {
    madt->cpu_count = 0;
    madt->ioapic_count = 0;
    madt->override_count = 0;
    if (table->length < MADT_ENTRIES) {
        remark_in(remarks, ACPI_SHORT, table, 4);
        return false;
    }
    uint32_t flags = get32(table->bytes + MADT_FLAGS);
    madt->has_8259 = flags & HAS_8259;
    if (flags & ~(uint32_t)HAS_8259)
        remark_in(remarks, ACPI_RESERVED, table, MADT_FLAGS);
    madt->local_apic = get32(table->bytes + MADT_LOCAL_APIC);
    uint32_t local_apic_from = MADT_LOCAL_APIC;

    /* At most length / 2 rounds. Each looks at no more CPUs, controllers or overrides than there is room for.
     */
    struct acpi_entry entry;
    uint32_t at = MADT_ENTRIES;
    while (acpi_next_entry(table, &at, &entry, remarks)) {
        uint8_t expected = length_of(entry.type);
        if (expected == 0) {
            remark_in(remarks, ACPI_ENTRY_TYPE, table, entry.offset);
            continue;
        }
        if (entry.length != expected)
            remark_in(remarks, ACPI_ENTRY_LENGTH, table, entry.offset);
        if (entry.length < expected)
            continue;
        switch (entry.type) {
        case LOCAL_APIC:
        case LOCAL_X2APIC:
            read_cpu(madt, &entry, table, remarks);
            break;
        case IO_APIC:
            read_ioapic(madt, &entry, table, remarks);
            break;
        case SOURCE_OVERRIDE:
            read_override(madt, &entry, table, remarks);
            break;
        case LOCAL_APIC_OVERRIDE:
            if (local_apic_from != MADT_LOCAL_APIC) {
                remark_in(remarks, ACPI_TWICE, table, entry.offset);
                break;
            }
            madt->local_apic = get64(entry.bytes + 4);
            local_apic_from = entry.offset + 4;
            break;
        default:
            break;
        }
    }
    /* The registers fill one page, and the address is moved in steps of a page. */
    if (madt->local_apic == 0 || madt->local_apic % 4096 != 0)
        remark_in(remarks, ACPI_BAD_ADDRESS, table, local_apic_from);
    return true;
}
