/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The value for "off" by its bytes. */

#include "../src/aml.h"
#include "check.h"

#include <stdlib.h>
#include <string.h>

static struct acpi_table tables[2];
static struct acpi_off off;

/* A table in an allocation of exactly its size. */
static void put(uint32_t i, const uint8_t *body, uint32_t size) {
    uint8_t *bytes = calloc(1, 36 + size);
    if (!bytes)
        abort();
    memcpy(bytes + 36, body, size);
    free((void *)(uintptr_t)tables[i].bytes);
    tables[i] = (struct acpi_table){.address = 0x1000 * (i + 1), .bytes = bytes, .length = 36 + size};
}

#define PUT(i, ...) put(i, (const uint8_t[]){__VA_ARGS__}, sizeof((const uint8_t[]){__VA_ARGS__}))
#define S5 '_', 'S', '5', '_'

static bool is(uint8_t pm1a, uint8_t pm1b, uint32_t table, uint32_t offset) {
    return off.pm1a == pm1a && off.pm1b == pm1b && off.table == 0x1000 * (table + 1) && off.offset == offset;
}

void test_s5(void) {
    /* Both ways agree: numbers of 8 bits, 0 and 1, with and without \ before the name. */
    PUT(0, 0x99, 0x08, S5, 0x12, 6, 4, 0x0a, 5, 0x0a, 7, 0, 0);
    CHECK(acpi_off_by_letters(tables, 1, &off) && is(5, 7, 0, 38));
    CHECK(acpi_off_by_bytes(tables, 1, &off) && is(5, 7, 0, 38));
    PUT(0, 0x08, 0x5c, S5, 0x12, 6, 4, 0, 1, 0, 0);
    CHECK(acpi_off_by_letters(tables, 1, &off) && is(0, 1, 0, 38));
    CHECK(acpi_off_by_bytes(tables, 1, &off) && is(0, 1, 0, 38));
    /* A length of 2 bytes. */
    PUT(0, 0x08, S5, 0x12, 0x46, 0, 4, 0x0a, 5, 0, 0, 0);
    CHECK(acpi_off_by_letters(tables, 1, &off) && is(5, 0, 0, 37));
    CHECK(acpi_off_by_bytes(tables, 1, &off) && is(5, 0, 0, 37));

    /* Numbers of 16, 32 and 64 bits: the way of the letters takes the byte that announces them. */
    PUT(0, 0x08, S5, 0x12, 8, 2, 0x0b, 5, 0, 0x0c, 6, 0, 0, 0);
    CHECK(acpi_off_by_letters(tables, 1, &off) && is(0x0b, 5, 0, 37));
    CHECK(acpi_off_by_bytes(tables, 1, &off) && is(5, 6, 0, 37));
    PUT(0, 0x08, S5, 0x12, 12, 2, 0x0e, 5, 0, 0, 0, 0, 0, 0, 0, 1);
    CHECK(acpi_off_by_bytes(tables, 1, &off) && is(5, 1, 0, 37));
    /* One number for both. */
    PUT(0, 0x08, S5, 0x12, 5, 1, 0x0b, 5, 7);
    CHECK(acpi_off_by_bytes(tables, 1, &off) && is(5, 7, 0, 37));
    /* A name instead of a number: the letters take its first letter, the bytes nothing. */
    PUT(0, 0x08, S5, 0x12, 7, 2, 'V', 'A', 'L', 'A', 0);
    CHECK(acpi_off_by_letters(tables, 1, &off) && is('V', 'A', 0, 37));
    CHECK(!acpi_off_by_bytes(tables, 1, &off));

    /* The first one is no name, the second one is. */
    PUT(0, 0x11, S5, 0x12, 0x08, S5, 0x12, 4, 2, 0x0a, 5, 0);
    CHECK(acpi_off_by_bytes(tables, 1, &off) && is(5, 0, 0, 43));
    PUT(0, 0x11, S5, 0x12, 4, 2, 0x0a, 9, 0, 0x08, S5, 0x12, 4, 2, 0x0a, 5, 0);
    CHECK(acpi_off_by_letters(tables, 1, &off) && is(5, 0, 0, 48));
    CHECK(acpi_off_by_bytes(tables, 1, &off) && is(5, 0, 0, 48));
    /* Both are names, and the first one has no numbers: the letters do not go on to the second one. */
    PUT(0, 0x08, S5, 0x12, 7, 2, 'V', 'A', 'L', 'A', 0, 0x08, S5, 0x12, 4, 2, 0x0a, 5, 0);
    CHECK(acpi_off_by_letters(tables, 1, &off) && is('V', 'A', 0, 37));
    CHECK(acpi_off_by_bytes(tables, 1, &off) && is(5, 0, 0, 50));
    /* Only in the second table. */
    PUT(0, 0x99);
    PUT(1, 0x08, S5, 0x12, 4, 2, 0x0a, 3, 0);
    CHECK(!acpi_off_by_letters(tables, 2, &off));
    CHECK(acpi_off_by_bytes(tables, 2, &off) && is(3, 0, 1, 37));

    /* Cut off at every length: never a value that is not whole, and no byte after the end. */
    static const uint8_t whole[] = {0x08, S5, 0x12, 0x4a, 0, 2, 0x0a, 5, 0x0c, 6, 0, 0, 0};
    for (uint32_t size = 0; size < sizeof whole; size++) {
        put(0, whole, size);
        CHECK(!acpi_off_by_bytes(tables, 1, &off));
        CHECK(acpi_off_by_letters(tables, 1, &off) == (size >= 12));
    }
    /* A length that goes on to the end, and no table at all. */
    PUT(0, 0x08, S5, 0x12, 0xff);
    CHECK(!acpi_off_by_letters(tables, 1, &off) && !acpi_off_by_bytes(tables, 1, &off));
    PUT(0, 0x08, S5, 0x12, 0xc0, 0, 0, 0);
    CHECK(!acpi_off_by_letters(tables, 1, &off) && !acpi_off_by_bytes(tables, 1, &off));
    CHECK(!acpi_off_by_letters(tables, 0, &off) && !acpi_off_by_bytes(tables, 0, &off));
    for (int i = 0; i < 2; i++)
        free((void *)(uintptr_t)tables[i].bytes);
}
