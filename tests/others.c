/* SPDX-License-Identifier: GPL-2.0-or-later */
/* MCFG, HPET, SRAT. */

#include "check.h"

#include <string.h>

static struct everything all;
static struct fake fake;

static void look(const char *signature, uint8_t version, const uint8_t *body, uint32_t size) {
    uint8_t rsdp[20] = "RSD PTR ", rsdt[4];
    fake_end(&fake);
    fake_start(&fake);
    put32(rsdp + 16, 0x2000);
    set_sum(rsdp, 20, 8);
    fake_add(&fake, 0x1000, rsdp, 20);
    put32(rsdt, 0x3000);
    fake_table(&fake, 0x2000, "RSDT", 1, rsdt, 4);
    fake_table(&fake, 0x3000, signature, version, body, size);
    read_everything(&fake.memory, 0x1000, &all);
}

#define LOOK(signature, version, ...)                                                                        \
    look(signature, version, (const uint8_t[]){__VA_ARGS__}, sizeof((const uint8_t[]){__VA_ARGS__}))
/* clang-format off */
#define NOTHING 0, 0, 0, 0, 0, 0, 0, 0
#define RANGE(low, high, segment, first, last) 0, 0, low, high, 0, 0, 0, 0, segment, 0, first, last, 0, 0, 0, 0
/* clang-format on */

static void mcfg(void) {
    LOOK("MCFG", 1, NOTHING, RANGE(0, 0xe0, 0, 0, 127), RANGE(0, 0xe0, 0, 128, 255),
         RANGE(0, 0xd0, 1, 0, 255));
    CHECK(all.have_mcfg && all.mcfg.count == 3);
    CHECK(all.ranges[1].address == 0xe0000000 && all.ranges[1].first_bus == 128 &&
          all.ranges[1].last_bus == 255);
    CHECK(all.ranges[2].segment == 1);
    NO_REMARKS(&all);
    LOOK("MCFG", 1, NOTHING, 0, 0, 0, 0xe0, 0, 0, 0, 0, 1, 2, 0, 255, 0, 0, 0, 0);
    CHECK(all.mcfg.count == 1 && all.ranges[0].segment == 0x201);
    NO_REMARKS(&all);
    LOOK("MCFG", 1, NOTHING);
    CHECK(all.have_mcfg && all.mcfg.count == 0);
    NO_REMARKS(&all);
    LOOK("MCFG", 1, 0, 0, 0, 0, 0, 0, 0);
    CHECK(!all.have_mcfg);
    REMARKS(&all, ACPI_SHORT);
    /* Address 0, the end before the beginning, a bus twice, not on a megabyte, bytes left over. */
    LOOK("MCFG", 1, NOTHING, RANGE(0, 0, 0, 0, 255), RANGE(0, 0xe0, 0, 1, 0), RANGE(0, 0xe0, 0, 0, 9),
         RANGE(0, 0xd0, 0, 9, 12), RANGE(8, 0xc0, 2, 0, 9), 1, 2, 3);
    CHECK(all.mcfg.count == 3);
    REMARKS(&all, ACPI_NO_ADDRESS, ACPI_VALUE, ACPI_TWICE, ACPI_BAD_ADDRESS, ACPI_LEFTOVER);
    /* The last bus ends where the address space ends, and one bus more. */
    LOOK("MCFG", 1, NOTHING, 0, 0, 0, 0xff, 0xff, 0xff, 0xff, 0xff, 0, 0, 0, 15, 0, 0, 0, 0);
    CHECK(all.mcfg.count == 1);
    NO_REMARKS(&all);
    LOOK("MCFG", 1, NOTHING, 0, 0, 0, 0xff, 0xff, 0xff, 0xff, 0xff, 0, 0, 0, 16, 0, 0, 0, 0);
    REMARKS(&all, ACPI_BAD_ADDRESS);
    LOOK("MCFG", 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xe0, 0, 0, 0, 0, 0, 0, 0, 255, 0, 0, 0, 1);
    CHECK(all.mcfg.count == 1);
    REMARKS(&all, ACPI_RESERVED, ACPI_RESERVED);
}

static void hpet(void) {
    LOOK("HPET", 1, 1, 0xa2, 0x86, 0x80, 0, 64, 0, 0, 0, 0, 0xd0, 0xfe, 0, 0, 0, 0, 2, 0x80, 1, 3);
    CHECK(all.have_hpet && all.hpet.registers.address == 0xfed00000 && all.hpet.registers.width == 64);
    CHECK(all.hpet.block_id == 0x8086a201 && all.hpet.number == 2 && all.hpet.least_ticks == 0x180);
    CHECK(all.hpet.protection == 3);
    NO_REMARKS(&all);
    LOOK("HPET", 1, 1, 0xa2, 0x86, 0x80, 0, 64, 0, 0, 0, 0, 0xd0, 0xfe, 0, 0, 0, 0, 2, 0x80, 1);
    CHECK(!all.have_hpet);
    REMARKS(&all, ACPI_SHORT);
    LOOK("HPET", 1, 1, 0xa2, 0x86, 0x80, 0, 64, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0x80, 1, 0);
    CHECK(!all.have_hpet);
    REMARKS(&all, ACPI_NO_ADDRESS);
    LOOK("HPET", 1, 1, 0xa2, 0x86, 0x80, 2, 64, 0, 0, 1, 0, 0xd0, 0xfe, 0, 0, 0, 0, 2, 0x80, 1, 0, 99);
    CHECK(all.have_hpet);
    REMARKS(&all, ACPI_VALUE, ACPI_BAD_ADDRESS, ACPI_LEFTOVER);
}

/* clang-format off */
#define SRAT_HEAD 1, 0, 0, 0, NOTHING
#define APIC(id, low, high, flags) 0, 16, low, id, flags, 0, 0, 0, 0, high, 0, 0, 0, 0, 0, 0
#define X2APIC(id, domain, flags) 2, 24, 0, 0, domain, 1, 0, 0, id, 1, 0, 0, flags, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
/* clang-format on */

static bool cpu(uint32_t i, uint32_t id, uint32_t domain) {
    const struct acpi_cpu_domain *at = &all.domains[i];
    return i < all.srat.count && at->apic_id == id && at->domain == domain;
}

static void srat(void) {
    LOOK("SRAT", 3, SRAT_HEAD, APIC(1, 2, 3, 1), X2APIC(4, 5, 1), APIC(6, 7, 0, 0));
    CHECK(all.have_srat && all.srat.count == 2); /* the last one is not enabled */
    CHECK(cpu(0, 1, 0x302) && cpu(1, 0x104, 0x105));
    NO_REMARKS(&all);
    /* Version 1 knows only the low byte of the domain. */
    LOOK("SRAT", 1, SRAT_HEAD, APIC(1, 2, 3, 1));
    CHECK(cpu(0, 1, 2));
    LOOK("SRAT", 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    CHECK(!all.have_srat);
    REMARKS(&all, ACPI_SHORT);
    /* A CPU in two entries: the same domain, another one, and one that says nothing. */
    LOOK("SRAT", 3, SRAT_HEAD, APIC(1, 2, 0, 1), APIC(1, 2, 0, 1), APIC(1, 3, 0, 1), APIC(1, 4, 0, 0));
    CHECK(all.srat.count == 1 && cpu(0, 1, 2));
    REMARKS(&all, ACPI_TWICE, ACPI_DIFFERENT);
    LOOK("SRAT", 3, SRAT_HEAD, APIC(1, 4, 0, 0), APIC(1, 2, 0, 1));
    CHECK(all.srat.count == 1 && cpu(0, 1, 2));
    NO_REMARKS(&all);
    /* Too short, unknown, reserved bits, an end that is none. */
    LOOK("SRAT", 3, SRAT_HEAD, 0, 4, 1, 1, 9, 2, APIC(1, 2, 0, 3), 2, 0, APIC(5, 2, 0, 1));
    CHECK(all.srat.count == 1);
    REMARKS(&all, ACPI_ENTRY_LENGTH, ACPI_ENTRY_TYPE, ACPI_RESERVED, ACPI_ENTRY_LENGTH);

    struct acpi_cpu_domain one[2];
    memset(one, 0x55, sizeof one);
    LOOK("SRAT", 3, SRAT_HEAD, APIC(1, 2, 0, 1), APIC(2, 2, 0, 1));
    struct acpi_srat small = {.cpus = one, .room = 1};
    CHECK(acpi_read_srat(&all.table_list[0], &small, &all.remarks));
    CHECK(small.count == 2 && one[0].apic_id == 1 && one[1].apic_id == 0x55555555);
}

void test_others(void) {
    mcfg();
    hpet();
    srat();
    fake_end(&fake);
}
