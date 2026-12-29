/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The value for "off" by looking for its name among the bytes. ACPI 7.4.2: a package, the first element is
   the value for PM1a, the second for PM1b. */

#include "aml.h"
#include "internal.h"

/* ACPI 20.2 */
enum {
    ZERO = 0x00,
    ONE = 0x01,
    NAME = 0x08,
    BYTE = 0x0a,
    WORD = 0x0b,
    DWORD = 0x0c,
    QWORD = 0x0e,
    PACKAGE = 0x12,
    ROOT = 0x5c, /* \ before a name */
};

/* The offset of the next name _S5_ with a package, from `at` on, or the length if there is none. */
static uint32_t find_name(const struct acpi_table *table, uint32_t at) {
    const uint8_t *bytes = table->bytes;
    /* Before the letters there is always the header, after them there has to be at least one byte. */
    for (; at + 5 <= table->length; at++) {
        if (bytes[at] != '_' || bytes[at + 1] != 'S' || bytes[at + 2] != '5' || bytes[at + 3] != '_')
            continue;
        if (bytes[at + 4] != PACKAGE)
            continue;
        if (bytes[at - 1] == NAME || (bytes[at - 1] == ROOT && bytes[at - 2] == NAME))
            return at;
    }
    return table->length;
}

/* From the byte after the one for a package to its first element: the length has 1 to 4 bytes, which the
   first of them says, then the number of elements. */
static uint32_t first_element(const struct acpi_table *table, uint32_t at) {
    return at < table->length ? at + (table->bytes[at] >> 6) + 2u : table->length;
}

bool acpi_off_by_letters(const struct acpi_table *tables, uint32_t count, struct acpi_off *off) {
    if (count == 0)
        return false;
    const struct acpi_table *dsdt = &tables[0];
    uint32_t name = find_name(dsdt, ACPI_HEADER_LENGTH);
    if (name == dsdt->length)
        return false;
    uint32_t at = first_element(dsdt, name + 5);
    uint8_t values[2];
    for (int i = 0; i < 2; i++) {
        if (at < dsdt->length && dsdt->bytes[at] == BYTE)
            at++;
        if (at >= dsdt->length)
            return false;
        values[i] = dsdt->bytes[at++];
    }
    *off = (struct acpi_off){.table = dsdt->address, .offset = name, .pm1a = values[0], .pm1b = values[1]};
    return true;
}

/* A number at *at, and *at after it. False if something else is there. */
static bool read_number(const struct acpi_table *table, uint32_t end, uint32_t *at, uint64_t *value) {
    if (*at >= end)
        return false;
    const uint8_t *bytes = table->bytes + *at;
    uint32_t size;
    switch (bytes[0]) {
    case ZERO:
    case ONE:
        *value = bytes[0];
        *at += 1;
        return true;
    case BYTE:
        size = 1;
        break;
    case WORD:
        size = 2;
        break;
    case DWORD:
        size = 4;
        break;
    case QWORD:
        size = 8;
        break;
    default:
        return false;
    }
    if (end - *at <= size)
        return false;
    *value = 0;
    for (uint32_t i = 0; i < size; i++)
        *value |= (uint64_t)bytes[1 + i] << 8 * i;
    *at += 1 + size;
    return true;
}

bool acpi_off_by_bytes(const struct acpi_table *tables, uint32_t count, struct acpi_off *off) {
    for (uint32_t i = 0; i < count; i++) {
        const struct acpi_table *table = &tables[i];
        /* Goes on by at least one byte each round. */
        for (uint32_t name = find_name(table, ACPI_HEADER_LENGTH); name != table->length;
             name = find_name(table, name + 1)) {
            uint32_t at = first_element(table, name + 5);
            if (at > table->length)
                continue;
            uint32_t elements = table->bytes[at - 1];
            uint64_t values[2];
            if (elements == 0 || !read_number(table, table->length, &at, &values[0]))
                continue;
            if (elements == 1)
                values[1] = values[0] >> 8 & 0xff; /* both in one number, as ACPI 1.0 machines have it */
            else if (!read_number(table, table->length, &at, &values[1]))
                continue;
            *off = (struct acpi_off){.table = table->address,
                                     .offset = name,
                                     .pm1a = (uint8_t)values[0],
                                     .pm1b = (uint8_t)values[1]};
            return true;
        }
    }
    return false;
}
