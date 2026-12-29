/* SPDX-License-Identifier: GPL-2.0-or-later */
/* CPUs and interrupt controllers. */

#include "check.h"

#include <string.h>

static struct everything all;
static struct fake fake;

/* A MADT with these entries, read by the library. */
static void madt(const uint8_t *entries, uint32_t size) {
    uint8_t body[4096] = {0, 0, 0xe0, 0xfe, 1, 0, 0, 0};
    uint8_t rsdp[20] = "RSD PTR ", rsdt[4];
    memcpy(body + 8, entries, size);
    fake_end(&fake);
    fake_start(&fake);
    put32(rsdp + 16, 0x2000);
    set_sum(rsdp, 20, 8);
    fake_add(&fake, 0x1000, rsdp, 20);
    put32(rsdt, 0x3000);
    fake_table(&fake, 0x2000, "RSDT", 1, rsdt, 4);
    fake_table(&fake, 0x3000, "APIC", 5, body, 8 + size);
    read_everything(&fake.memory, 0x1000, &all);
}

#define MADT(...) madt((const uint8_t[]){__VA_ARGS__}, sizeof((const uint8_t[]){__VA_ARGS__}))
/* clang-format off */
#define APIC(uid, id, flags) 0, 8, uid, id, flags, 0, 0, 0
#define X2APIC(uid, id, flags) 9, 16, 0, 0, id, 0, 0, 0, flags, 0, 0, 0, uid, 0, 0, 0
#define IOAPIC(id, page, base) 1, 12, id, 0, 0, page, 0xc0, 0xfe, base, 0, 0, 0
#define OVERRIDE(source, gsi, flags) 2, 10, 0, source, gsi, 0, 0, 0, flags, 0
/* clang-format on */

static bool cpu(uint32_t i, uint32_t id, uint32_t uid, bool enabled, bool capable) {
    const struct acpi_cpu *at = &all.cpus[i];
    return i < all.madt.cpu_count && at->apic_id == id && at->uid == uid && at->enabled == enabled &&
           at->online_capable == capable;
}

static void plain(void) {
    MADT(APIC(1, 0, 1), APIC(2, 2, 0), X2APIC(3, 4, 2), IOAPIC(1, 0, 0), IOAPIC(2, 16, 24), OVERRIDE(0, 2, 0),
         OVERRIDE(9, 9, 13), 4, 6, 255, 0, 0, 1);
    CHECK(all.have_madt && all.madt.local_apic == 0xfee00000 && all.madt.has_8259);
    CHECK(all.madt.cpu_count == 3 && cpu(0, 0, 1, true, false) && cpu(1, 2, 2, false, false));
    CHECK(cpu(2, 4, 3, false, true));
    CHECK(all.cpus[0].in_apic && !all.cpus[0].in_x2apic && !all.cpus[2].in_apic && all.cpus[2].in_x2apic);
    CHECK(all.madt.ioapic_count == 2 && all.ioapics[1].address == 0xfec01000);
    CHECK(all.ioapics[1].id == 2 && all.ioapics[1].gsi_base == 24);
    CHECK(all.madt.override_count == 2 && all.overrides[1].source == 9 && all.overrides[1].flags == 13);
    CHECK(all.overrides[0].source == 0 && all.overrides[0].gsi == 2);
    NO_REMARKS(&all);

    /* No entries at all, and a table that ends before the entries could begin. */
    madt((const uint8_t *)"", 0);
    CHECK(all.have_madt && all.madt.cpu_count == 0);
    NO_REMARKS(&all);
    uint8_t *table = fake_piece(&fake, 0x3000)->bytes;
    put32(table + 4, 43);
    set_sum(table, 43, 9);
    read_everything(&fake.memory, 0x1000, &all);
    CHECK(!all.have_madt);
    REMARKS(&all, ACPI_SHORT);
}

static void same_cpu(void) {
    /* In both kinds of entries and they agree: one CPU, nothing to say. */
    MADT(APIC(1, 0, 1), APIC(2, 1, 1), X2APIC(1, 0, 1), X2APIC(2, 1, 1));
    CHECK(all.madt.cpu_count == 2 && cpu(0, 0, 1, true, false) && cpu(1, 1, 2, true, false));
    CHECK(all.cpus[0].in_apic && all.cpus[0].in_x2apic);
    NO_REMARKS(&all);

    /* One of them has no flag and says nothing, in either order. */
    MADT(APIC(1, 0, 1), X2APIC(77, 0, 0));
    CHECK(all.madt.cpu_count == 1 && cpu(0, 0, 1, true, false));
    NO_REMARKS(&all);
    MADT(APIC(77, 0, 0), X2APIC(1, 0, 1));
    CHECK(all.madt.cpu_count == 1 && cpu(0, 0, 1, true, false));
    NO_REMARKS(&all);

    /* They say different things: the first one counts. */
    MADT(APIC(1, 0, 1), X2APIC(2, 0, 1));
    CHECK(all.madt.cpu_count == 1 && cpu(0, 0, 1, true, false));
    REMARKS(&all, ACPI_DIFFERENT);
    MADT(APIC(1, 0, 1), X2APIC(1, 0, 2));
    CHECK(all.madt.cpu_count == 1 && cpu(0, 0, 1, true, false));
    REMARKS(&all, ACPI_DIFFERENT);

    /* Twice in entries of one kind. Two CPUs with one name for AML. */
    MADT(APIC(1, 0, 1), APIC(1, 0, 1));
    CHECK(all.madt.cpu_count == 1);
    REMARKS(&all, ACPI_TWICE);
    MADT(APIC(1, 0, 1), APIC(1, 1, 1));
    CHECK(all.madt.cpu_count == 2);
    REMARKS(&all, ACPI_TWICE);
    MADT(APIC(1, 0, 1), APIC(1, 1, 0));
    CHECK(all.madt.cpu_count == 2);
    NO_REMARKS(&all);

    /* The number for all CPUs: an empty place, or wrong. 255 is a CPU like others in an entry of type 9. */
    MADT(APIC(1, 0, 1), APIC(2, 255, 0), X2APIC(3, 255, 1));
    CHECK(all.madt.cpu_count == 2 && cpu(1, 255, 3, true, false));
    NO_REMARKS(&all);
    MADT(APIC(2, 255, 1), 9, 16, 0, 0, 255, 255, 255, 255, 1, 0, 0, 0, 3, 0, 0, 0);
    CHECK(all.madt.cpu_count == 0);
    REMARKS(&all, ACPI_VALUE, ACPI_VALUE);
}

static void bad_entries(void) {
    /* A length of 0 or 1 ends it, what came before stays. */
    MADT(APIC(1, 0, 1), 0, 0, 2, 1, 1, 0, 0, 0, APIC(3, 2, 1));
    CHECK(all.have_madt && all.madt.cpu_count == 1);
    REMARKS(&all, ACPI_ENTRY_LENGTH);
    CHECK(all.remark_list[0].offset == 44 + 8);
    MADT(APIC(1, 0, 1), 0, 1, APIC(3, 2, 1));
    CHECK(all.madt.cpu_count == 1);
    REMARKS(&all, ACPI_ENTRY_LENGTH);
    /* Over the end, and one byte that is no entry. */
    MADT(APIC(1, 0, 1), 0, 8, 2, 1, 1, 0, 0);
    CHECK(all.madt.cpu_count == 1);
    REMARKS(&all, ACPI_ENTRY_OVER);
    MADT(APIC(1, 0, 1), 0);
    CHECK(all.madt.cpu_count == 1);
    REMARKS(&all, ACPI_LEFTOVER);
    /* Too short or too long for its type, and types that are not known: the next entry is read. */
    MADT(0, 4, 1, 0, 0, 10, 1, 0, 1, 0, 0, 0, 9, 9, 200, 3, 0, 127, 2, 128, 2, APIC(3, 2, 1));
    CHECK(all.madt.cpu_count == 2 && cpu(0, 0, 1, true, false) && cpu(1, 2, 3, true, false));
    REMARKS(&all, ACPI_ENTRY_LENGTH, ACPI_ENTRY_LENGTH, ACPI_ENTRY_TYPE, ACPI_ENTRY_TYPE, ACPI_ENTRY_TYPE);
}

static void bad_values(void) {
    MADT(APIC(1, 0, 3), APIC(2, 1, 5), 9, 16, 1, 0, 5, 0, 0, 0, 1, 0, 0, 0, 3, 0, 0, 0);
    CHECK(all.madt.cpu_count == 3 && cpu(0, 0, 1, true, true));
    REMARKS(&all, ACPI_RESERVED, ACPI_RESERVED, ACPI_RESERVED);
    MADT(IOAPIC(1, 0, 0), IOAPIC(1, 16, 24), IOAPIC(2, 0, 48), IOAPIC(3, 32, 0), 1, 12, 4, 1, 0, 0, 0, 0, 99,
         0, 0, 0);
    CHECK(all.madt.ioapic_count == 4); /* the last one has no address */
    REMARKS(&all, ACPI_TWICE, ACPI_TWICE, ACPI_TWICE, ACPI_RESERVED, ACPI_NO_ADDRESS);
    MADT(OVERRIDE(0, 2, 0), OVERRIDE(0, 3, 0), OVERRIDE(1, 2, 0), OVERRIDE(16, 16, 0), OVERRIDE(4, 4, 2),
         OVERRIDE(5, 5, 8), OVERRIDE(6, 6, 16), 2, 10, 1, 7, 7, 0, 0, 0, 0, 0);
    CHECK(all.madt.override_count == 8);
    REMARKS(&all, ACPI_TWICE, ACPI_TWICE, ACPI_VALUE, ACPI_RESERVED, ACPI_RESERVED, ACPI_RESERVED,
            ACPI_VALUE);

    /* The flags have 16 bits. */
    MADT(2, 10, 0, 7, 7, 0, 0, 0, 0, 1);
    CHECK(all.madt.override_count == 1 && all.madt.overrides[0].flags == 0x100);
    REMARKS(&all, ACPI_RESERVED);

    /* The address of the local controller: 64 bits in an entry of their own, once. */
    MADT(5, 12, 0, 0, 0, 0x10, 0, 0, 1, 0, 0, 0);
    CHECK(all.madt.local_apic == 0x100001000);
    NO_REMARKS(&all);
    MADT(5, 12, 0, 0, 1, 0x10, 0, 0, 1, 0, 0, 0, 5, 12, 0, 0, 0, 0x20, 0, 0, 0, 0, 0, 0);
    CHECK(all.madt.local_apic == 0x100001001);
    REMARKS(&all, ACPI_TWICE, ACPI_BAD_ADDRESS);
    CHECK(all.remark_list[1].offset == 48);
}

static void little_room(void) {
    MADT(APIC(1, 0, 1), APIC(2, 1, 1), APIC(3, 2, 1), IOAPIC(1, 0, 0), IOAPIC(2, 16, 24), OVERRIDE(0, 2, 0),
         OVERRIDE(9, 9, 13));
    struct acpi_cpu cpus[3];
    struct acpi_ioapic ioapics[2];
    struct acpi_override overrides[2];
    memset(cpus, 0x55, sizeof cpus);
    memset(ioapics, 0x55, sizeof ioapics);
    memset(overrides, 0x55, sizeof overrides);
    struct acpi_madt small = {.cpus = cpus,
                              .cpu_room = 2,
                              .ioapics = ioapics,
                              .ioapic_room = 1,
                              .overrides = overrides,
                              .override_room = 1};
    struct acpi_remarks remarks = {0};
    CHECK(acpi_read_madt(&all.table_list[0], &small, &remarks));
    CHECK(small.cpu_count == 3 && small.ioapic_count == 2 && small.override_count == 2);
    CHECK(cpus[1].apic_id == 1 && cpus[2].apic_id == 0x55555555);
    CHECK(ioapics[1].address == 0x55555555 && overrides[1].gsi == 0x55555555 && remarks.count == 0);
}

void test_madt(void) {
    plain();
    same_cpu();
    bad_entries();
    bad_values();
    little_room();
    fake_end(&fake);
}
