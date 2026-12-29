/* SPDX-License-Identifier: GPL-2.0-or-later */
/* From the RSDP to the tables. What is refused and what is only remarked: acpi.h. */

#include "internal.h"

#include <stddef.h>

/* ACPI 6.3, 5.2.5.3 */
enum {
    RSDP_REVISION = 15,
    RSDP_RSDT = 16,
    RSDP_OLD_LENGTH = 20, /* all of version 0, and what the first checksum covers */
    RSDP_LENGTH = 20,
    RSDP_XSDT = 24,
    RSDP_RESERVED = 33,
    RSDP_NEW_LENGTH = 36,
};

void acpi_remark(struct acpi_remarks *remarks, enum acpi_problem problem, const char *table, uint64_t address,
                 uint32_t offset) {
    if (remarks->count < remarks->room) {
        struct acpi_remark *remark = &remarks->list[remarks->count];
        remark->problem = problem;
        for (int i = 0; i < 4; i++)
            remark->table[i] = table[i];
        remark->address = address;
        remark->offset = offset;
    }
    if (remarks->count < UINT32_MAX)
        remarks->count++;
}

const uint8_t *acpi_view(const struct memory *memory, uint64_t address, uint64_t size) {
    if (address == 0 || size == 0 || size - 1 > UINT64_MAX - address)
        return NULL;
    return memory->view(memory->context, address, size);
}

static bool adds_up(const uint8_t *bytes, uint32_t length) {
    uint8_t sum = 0;
    for (uint32_t i = 0; i < length; i++)
        sum = (uint8_t)(sum + bytes[i]);
    return sum == 0;
}

bool acpi_load(const struct memory *memory, uint64_t address, const char *expected, struct acpi_table *table,
               struct acpi_remarks *remarks) {
    const char *name = expected ? expected : "????";
    const uint8_t *header = acpi_view(memory, address, ACPI_HEADER_LENGTH);
    if (!header) {
        acpi_remark(remarks, ACPI_UNREADABLE, name, address, 0);
        return false;
    }
    for (int i = 0; i < 4; i++) {
        bool wrong = expected ? header[i] != (uint8_t)expected[i] : header[i] < 0x20 || header[i] > 0x7e;
        if (wrong) {
            acpi_remark(remarks, ACPI_SIGNATURE, name, address, 0);
            return false;
        }
        table->signature[i] = (char)header[i];
    }
    table->address = address;
    table->length = get32(header + 4);
    table->revision = header[8];
    if (table->length < ACPI_HEADER_LENGTH) {
        remark_in(remarks, ACPI_SHORT, table, 4);
        return false;
    }
    table->bytes = acpi_view(memory, address, table->length);
    if (!table->bytes) {
        remark_in(remarks, ACPI_UNREADABLE, table, 4);
        return false;
    }
    table->sum_right = adds_up(table->bytes, table->length);
    if (!table->sum_right)
        remark_in(remarks, ACPI_CHECKSUM, table, 9);
    return true;
}

bool acpi_next_entry(const struct acpi_table *table, uint32_t *at, struct acpi_entry *entry,
                     struct acpi_remarks *remarks) {
    uint32_t left = table->length - *at;
    if (left == 0)
        return false;
    if (left < 2) {
        remark_in(remarks, ACPI_LEFTOVER, table, *at);
        return false;
    }
    entry->offset = *at;
    entry->bytes = table->bytes + *at;
    entry->type = entry->bytes[0];
    entry->length = entry->bytes[1];
    if (entry->length < 2) {
        remark_in(remarks, ACPI_ENTRY_LENGTH, table, *at);
        return false;
    }
    if (entry->length > left) {
        remark_in(remarks, ACPI_ENTRY_OVER, table, *at);
        return false;
    }
    *at += entry->length;
    return true;
}

/* Where the RSDP says that the root tables are, 0 for one that is not there or not to be believed. */
struct roots {
    uint64_t rsdt;
    uint64_t xsdt;
};

static bool read_rsdp(const struct memory *memory, uint64_t address, struct roots *roots,
                      struct acpi_remarks *remarks) {
    static const char letters[8] = {'R', 'S', 'D', ' ', 'P', 'T', 'R', ' '};
    const uint8_t *old = acpi_view(memory, address, RSDP_OLD_LENGTH);
    if (!old) {
        acpi_remark(remarks, ACPI_UNREADABLE, "RSDP", address, 0);
        return false;
    }
    for (int i = 0; i < 8; i++) {
        if (old[i] != (uint8_t)letters[i]) {
            acpi_remark(remarks, ACPI_SIGNATURE, "RSDP", address, 0);
            return false;
        }
    }
    if (!adds_up(old, RSDP_OLD_LENGTH)) {
        acpi_remark(remarks, ACPI_CHECKSUM, "RSDP", address, 8);
        return false;
    }
    roots->rsdt = get32(old + RSDP_RSDT);
    roots->xsdt = 0;
    if (old[RSDP_REVISION] < 2) {
        if (old[RSDP_REVISION] == 1)
            acpi_remark(remarks, ACPI_VALUE, "RSDP", address, RSDP_REVISION);
        return true;
    }

    /* If anything is wrong with the part of version 2, only the part of version 0 is believed. */
    const uint8_t *all = acpi_view(memory, address, RSDP_NEW_LENGTH);
    uint32_t length = all ? get32(all + RSDP_LENGTH) : 0;
    if (all && length < RSDP_NEW_LENGTH) {
        acpi_remark(remarks, ACPI_SHORT, "RSDP", address, RSDP_LENGTH);
        return true;
    }
    if (all)
        all = acpi_view(memory, address, length);
    if (!all) {
        acpi_remark(remarks, ACPI_UNREADABLE, "RSDP", address, RSDP_LENGTH);
        return true;
    }
    if (!adds_up(all, length)) {
        acpi_remark(remarks, ACPI_CHECKSUM, "RSDP", address, 32);
        return true;
    }
    if (all[RSDP_RESERVED] | all[RSDP_RESERVED + 1] | all[RSDP_RESERVED + 2])
        acpi_remark(remarks, ACPI_RESERVED, "RSDP", address, RSDP_RESERVED);
    roots->xsdt = get64(all + RSDP_XSDT);
    if (roots->xsdt == 0)
        acpi_remark(remarks, ACPI_NO_ADDRESS, "RSDP", address, RSDP_XSDT);
    return true;
}

/* ACPI 6.3, 5.2.8: the XSDT counts if there is one. The RSDT is looked at only if something is wrong with
   it. */
static bool load_root(const struct memory *memory, const struct roots *roots, struct acpi_table *root,
                      struct acpi_remarks *remarks) {
    bool have = roots->xsdt != 0 && acpi_load(memory, roots->xsdt, "XSDT", root, remarks);
    if (have && root->sum_right)
        return true;
    struct acpi_table rsdt;
    if (roots->rsdt != 0 && acpi_load(memory, roots->rsdt, "RSDT", &rsdt, remarks) &&
        (!have || rsdt.sum_right)) {
        *root = rsdt;
        return true;
    }
    return have;
}

bool acpi_find_tables(const struct memory *memory, uint64_t rsdp, struct acpi_tables *tables,
                      struct acpi_remarks *remarks) {
    struct roots roots;
    struct acpi_table *root = &tables->root;
    tables->count = 0;
    if (!read_rsdp(memory, rsdp, &roots, remarks))
        return false;
    if (roots.rsdt == 0 && roots.xsdt == 0) {
        acpi_remark(remarks, ACPI_NO_ADDRESS, "RSDP", rsdp, RSDP_RSDT);
        return false;
    }
    if (!load_root(memory, &roots, root, remarks))
        return false;

    /* At most length / 4 rounds, each with one look at the tables that were kept. */
    uint32_t size = root->signature[0] == 'X' ? 8 : 4;
    uint32_t at = ACPI_HEADER_LENGTH;
    for (; root->length - at >= size; at += size) {
        uint64_t address = size == 8 ? get64(root->bytes + at) : get32(root->bytes + at);
        if (address == 0) {
            remark_in(remarks, ACPI_NO_ADDRESS, root, at);
            continue;
        }
        if (address == rsdp || address == roots.rsdt || address == roots.xsdt) {
            remark_in(remarks, ACPI_NAMES_ITSELF, root, at);
            continue;
        }
        uint32_t kept = tables->count < tables->room ? tables->count : tables->room;
        uint32_t same = 0;
        while (same < kept && tables->list[same].address != address)
            same++;
        if (same < kept) {
            remark_in(remarks, ACPI_TWICE, root, at);
            continue;
        }
        struct acpi_table table;
        if (!acpi_load(memory, address, NULL, &table, remarks))
            continue;
        if (tables->count < tables->room)
            tables->list[tables->count] = table;
        tables->count++;
    }
    if (at != root->length)
        remark_in(remarks, ACPI_LEFTOVER, root, at);
    return true;
}

const struct acpi_table *acpi_get_table(const struct acpi_tables *tables, const char *signature,
                                        struct acpi_remarks *remarks) {
    const struct acpi_table *first = NULL;
    uint32_t kept = tables->count < tables->room ? tables->count : tables->room;
    for (uint32_t i = 0; i < kept; i++) {
        const struct acpi_table *table = &tables->list[i];
        if (!same_letters(table->signature, signature))
            continue;
        if (!first)
            first = table;
        else
            remark_in(remarks, ACPI_TWICE, table, 0);
    }
    return first;
}
