/* SPDX-License-Identifier: GPL-2.0-or-later */
/* From the RSDP to the tables. */

#include "check.h"

#include <string.h>

static struct everything all;

/* An RSDP of version 2 at 0x1000. An address of 0 leaves the root table out. */
static uint8_t *add_rsdp(struct fake *fake, uint32_t rsdt, uint64_t xsdt) {
    uint8_t bytes[36] = "RSD PTR ";
    bytes[15] = 2;
    put32(bytes + 16, rsdt);
    put32(bytes + 20, 36);
    put64(bytes + 24, xsdt);
    set_sum(bytes, 20, 8);
    set_sum(bytes, 36, 32);
    return fake_add(fake, 0x1000, bytes, 36);
}

/* The RSDP, an RSDT at 0x2000 that names "AAAA" and an XSDT at 0x3000 that names "BBBB". */
static void start(struct fake *fake) {
    uint8_t rsdt[4], xsdt[8];
    fake_start(fake);
    add_rsdp(fake, 0x2000, 0x3000);
    put32(rsdt, 0x10000);
    put64(xsdt, 0x20000);
    fake_table(fake, 0x2000, "RSDT", 1, rsdt, 4);
    fake_table(fake, 0x3000, "XSDT", 1, xsdt, 8);
    fake_table(fake, 0x10000, "AAAA", 1, NULL, 0);
    fake_table(fake, 0x20000, "BBBB", 1, "body", 4);
}

static bool found(const char *letters) {
    return all.have_tables && all.tables.count == 1 && memcmp(all.table_list[0].signature, letters, 4) == 0;
}

static void which_root(void) {
    struct fake fake;
    start(&fake);
    read_everything(&fake.memory, 0x1000, &all);
    CHECK(found("BBBB"));
    CHECK(all.table_list[0].address == 0x20000 && all.table_list[0].length == 40);
    CHECK(all.table_list[0].sum_right && memcmp(all.table_list[0].bytes + 36, "body", 4) == 0);
    CHECK(acpi_get_table(&all.tables, "BBBB", &all.remarks) == &all.table_list[0]);
    CHECK(acpi_get_table(&all.tables, "AAAA", &all.remarks) == NULL);
    NO_REMARKS(&all);

    /* Version 0: the bytes after the first 20 do not belong to it, here they cannot even be read. */
    struct piece *rsdp = fake_piece(&fake, 0x1000);
    uint8_t *xsdt = fake_piece(&fake, 0x3000)->bytes;
    rsdp->bytes[15] = 0;
    rsdp->size = 20;
    set_sum(rsdp->bytes, 20, 8);
    read_everything(&fake.memory, 0x1000, &all);
    CHECK(found("AAAA"));
    NO_REMARKS(&all);
    rsdp->bytes[15] = 2;
    set_sum(rsdp->bytes, 20, 8);
    read_everything(&fake.memory, 0x1000, &all);
    CHECK(found("AAAA"));
    REMARKS(&all, ACPI_UNREADABLE);
    rsdp->size = 36;

    /* Revision 1 does not exist. All 36 bytes are there and right, but only the first 20 are believed. */
    rsdp->bytes[15] = 1;
    set_sum(rsdp->bytes, 20, 8);
    set_sum(rsdp->bytes, 36, 32);
    read_everything(&fake.memory, 0x1000, &all);
    CHECK(found("AAAA"));
    REMARKS(&all, ACPI_VALUE);
    rsdp->bytes[15] = 2;
    set_sum(rsdp->bytes, 20, 8);

    /* An XSDT above 4 GiB. */
    uint8_t high[8];
    put64(high, 0x20000);
    fake_table(&fake, 0x700003000, "XSDT", 1, high, 8);
    put64(rsdp->bytes + 24, 0x700003000);
    set_sum(rsdp->bytes, 36, 32);
    read_everything(&fake.memory, 0x1000, &all);
    CHECK(found("BBBB") && all.tables.root.address == 0x700003000);
    NO_REMARKS(&all);
    put64(rsdp->bytes + 24, 0x3000);
    set_sum(rsdp->bytes, 36, 32);

    /* An XSDT with a wrong checksum: the RSDT is used, but only if that one is right. */
    xsdt[10] ^= 1;
    read_everything(&fake.memory, 0x1000, &all);
    CHECK(found("AAAA"));
    REMARKS(&all, ACPI_CHECKSUM);
    fake_piece(&fake, 0x2000)->bytes[10] ^= 1;
    read_everything(&fake.memory, 0x1000, &all);
    CHECK(found("BBBB"));
    CHECK(!all.tables.root.sum_right);
    REMARKS(&all, ACPI_CHECKSUM, ACPI_CHECKSUM);

    /* No XSDT where the RSDP says, then no RSDT either. */
    xsdt[0] = 'Y';
    read_everything(&fake.memory, 0x1000, &all);
    CHECK(found("AAAA"));
    REMARKS(&all, ACPI_SIGNATURE, ACPI_CHECKSUM);
    fake_piece(&fake, 0x2000)->bytes[0] = 'S';
    read_everything(&fake.memory, 0x1000, &all);
    CHECK(!all.have_tables);
    REMARKS(&all, ACPI_SIGNATURE, ACPI_SIGNATURE);
    fake_end(&fake);
}

static void bad_rsdp(void) {
    struct fake fake;
    start(&fake);
    uint8_t *rsdp = fake_piece(&fake, 0x1000)->bytes;

    read_everything(&fake.memory, 0, &all);
    CHECK(!all.have_tables);
    REMARKS(&all, ACPI_UNREADABLE);
    read_everything(&fake.memory, 0x5000, &all);
    CHECK(!all.have_tables);
    REMARKS(&all, ACPI_UNREADABLE);
    read_everything(&fake.memory, UINT64_MAX - 5, &all);
    CHECK(!all.have_tables);
    REMARKS(&all, ACPI_UNREADABLE);

    rsdp[7] = '_';
    read_everything(&fake.memory, 0x1000, &all);
    CHECK(!all.have_tables);
    REMARKS(&all, ACPI_SIGNATURE);
    rsdp[7] = ' ';
    rsdp[9] ^= 4;
    read_everything(&fake.memory, 0x1000, &all);
    CHECK(!all.have_tables);
    REMARKS(&all, ACPI_CHECKSUM);
    rsdp[9] ^= 4;

    /* Something wrong with the part of version 2 only: the RSDT is used. */
    rsdp[25] ^= 1;
    read_everything(&fake.memory, 0x1000, &all);
    CHECK(found("AAAA"));
    REMARKS(&all, ACPI_CHECKSUM);
    rsdp[25] ^= 1;
    put32(rsdp + 20, 35);
    read_everything(&fake.memory, 0x1000, &all);
    CHECK(found("AAAA"));
    REMARKS(&all, ACPI_SHORT);
    put32(rsdp + 20, UINT32_MAX);
    read_everything(&fake.memory, 0x1000, &all);
    CHECK(found("AAAA"));
    REMARKS(&all, ACPI_UNREADABLE);
    put32(rsdp + 20, 36);
    rsdp[35] = 1;
    set_sum(rsdp, 36, 32);
    read_everything(&fake.memory, 0x1000, &all);
    CHECK(found("BBBB"));
    REMARKS(&all, ACPI_RESERVED);
    rsdp[35] = 0;

    /* Only one of the two addresses, then none. */
    put64(rsdp + 24, 0);
    set_sum(rsdp, 36, 32);
    read_everything(&fake.memory, 0x1000, &all);
    CHECK(found("AAAA"));
    REMARKS(&all, ACPI_NO_ADDRESS);
    put32(rsdp + 16, 0);
    set_sum(rsdp, 20, 8);
    set_sum(rsdp, 36, 32);
    read_everything(&fake.memory, 0x1000, &all);
    CHECK(!all.have_tables);
    REMARKS(&all, ACPI_NO_ADDRESS, ACPI_NO_ADDRESS);
    put64(rsdp + 24, 0x3000);
    set_sum(rsdp, 36, 32);
    read_everything(&fake.memory, 0x1000, &all);
    CHECK(found("BBBB"));
    NO_REMARKS(&all);
    fake_end(&fake);
}

static void bad_names(void) {
    struct fake fake;
    uint8_t names[83] = {0};
    fake_start(&fake);
    add_rsdp(&fake, 0x2000, 0x3000);
    fake_table(&fake, 0x2000, "RSDT", 1, NULL, 0);
    put64(names, 0x10000);
    put64(names + 8, 0);                /* no address */
    put64(names + 16, 0x3000);          /* the XSDT itself */
    put64(names + 24, 0x2000);          /* the RSDT */
    put64(names + 32, 0x1000);          /* the RSDP */
    put64(names + 40, 0x10000);         /* the first one again */
    put64(names + 48, 0x7777);          /* nothing there */
    put64(names + 56, UINT64_MAX - 35); /* the header would end at the last byte */
    put64(names + 64, UINT64_MAX - 34); /* and here it goes over the end */
    put64(names + 72, 0x20000);
    fake_table(&fake, 0x3000, "XSDT", 1, names, sizeof names); /* and 3 bytes left over */
    fake_table(&fake, 0x10000, "AAAA", 1, NULL, 0);
    fake_table(&fake, 0x20000, "AAAA", 1, NULL, 0);
    read_everything(&fake.memory, 0x1000, &all);
    CHECK(all.have_tables && all.tables.count == 2);
    CHECK(all.table_list[0].address == 0x10000 && all.table_list[1].address == 0x20000);
    REMARKS(&all, ACPI_NO_ADDRESS, ACPI_NAMES_ITSELF, ACPI_NAMES_ITSELF, ACPI_NAMES_ITSELF, ACPI_TWICE,
            ACPI_UNREADABLE, ACPI_UNREADABLE, ACPI_UNREADABLE, ACPI_LEFTOVER);
    CHECK(all.remark_list[4].offset == 36 + 40 && all.remark_list[8].offset == 36 + 80);

    /* Two of a kind: the first one, and a remark. */
    all.remarks.count = 0;
    CHECK(acpi_get_table(&all.tables, "AAAA", &all.remarks) == &all.table_list[0]);
    REMARKS(&all, ACPI_TWICE);

    /* Room for fewer tables and remarks than there are: the counts say so, nothing else is written. */
    struct acpi_table one[2];
    struct acpi_remark few[2];
    memset(one, 0x55, sizeof one);
    memset(few, 0x55, sizeof few);
    struct acpi_tables tables = {.list = one, .room = 1};
    struct acpi_remarks remarks = {.list = few, .room = 1};
    CHECK(acpi_find_tables(&fake.memory, 0x1000, &tables, &remarks));
    CHECK(tables.count == 2 && one[0].address == 0x10000 && one[1].address == 0x5555555555555555);
    CHECK(remarks.count == 9 && few[0].problem == ACPI_NO_ADDRESS && few[1].address == 0x5555555555555555);
    CHECK(acpi_get_table(&tables, "AAAA", &remarks) == &one[0]);
    tables = (struct acpi_tables){0};
    remarks = (struct acpi_remarks){0};
    CHECK(acpi_find_tables(&fake.memory, 0x1000, &tables, &remarks));
    CHECK(tables.count == 3 && remarks.count == 8); /* what is twice is not seen without room */
    CHECK(acpi_get_table(&tables, "AAAA", &remarks) == NULL);
    fake_end(&fake);
}

static void bad_header(void) {
    struct fake fake;
    start(&fake);
    uint8_t *table = fake_piece(&fake, 0x20000)->bytes;
    static const uint32_t too_short[] = {0, 1, 8, 35};
    for (size_t i = 0; i < sizeof too_short / sizeof *too_short; i++) {
        put32(table + 4, too_short[i]);
        read_everything(&fake.memory, 0x1000, &all);
        CHECK(all.have_tables && all.tables.count == 0);
        REMARKS(&all, ACPI_SHORT);
    }
    static const uint32_t too_long[] = {41, 0x10000, 0x7fffffff, 0x80000000, UINT32_MAX};
    for (size_t i = 0; i < sizeof too_long / sizeof *too_long; i++) {
        put32(table + 4, too_long[i]);
        read_everything(&fake.memory, 0x1000, &all);
        CHECK(all.have_tables && all.tables.count == 0);
        REMARKS(&all, ACPI_UNREADABLE);
    }
    /* Shorter, but still a table: only the checksum tells. */
    put32(table + 4, 38);
    read_everything(&fake.memory, 0x1000, &all);
    CHECK(found("BBBB") && !all.table_list[0].sum_right && all.table_list[0].length == 38);
    REMARKS(&all, ACPI_CHECKSUM);
    CHECK(memcmp(all.remark_list[0].table, "BBBB", 4) == 0 && all.remark_list[0].address == 0x20000);
    put32(table + 4, 40);
    table[2] = 0;
    read_everything(&fake.memory, 0x1000, &all);
    CHECK(all.have_tables && all.tables.count == 0);
    REMARKS(&all, ACPI_SIGNATURE);
    fake_end(&fake);
}

void test_tables(void) {
    which_root();
    bad_rsdp();
    bad_names();
    bad_header();
    for (int problem = 0; problem < ACPI_PROBLEMS; problem++)
        CHECK(acpi_problem_text((enum acpi_problem)problem) != NULL);
}
