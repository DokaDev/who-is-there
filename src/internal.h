/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef WHO_INTERNAL_H
#define WHO_INTERNAL_H

/* Shared by the files of the library, not for its users. */

#include "acpi.h"

/* Every table begins with this many bytes of the same layout. ACPI 6.3, 5.2.6. */
#define ACPI_HEADER_LENGTH 36u

/* Byte by byte: tables are not aligned. */
static inline uint16_t get16(const uint8_t *at) { return (uint16_t)(at[0] | at[1] << 8); }

static inline uint32_t get32(const uint8_t *at) { return get16(at) | (uint32_t)get16(at + 2) << 16; }

static inline uint64_t get64(const uint8_t *at) { return get32(at) | (uint64_t)get32(at + 4) << 32; }

static inline bool same_letters(const char *a, const char *b) {
    return a[0] == b[0] && a[1] == b[1] && a[2] == b[2] && a[3] == b[3];
}

void acpi_remark(struct acpi_remarks *remarks, enum acpi_problem problem, const char *table, uint64_t address,
                 uint32_t offset);

static inline void remark_in(struct acpi_remarks *remarks, enum acpi_problem problem,
                             const struct acpi_table *table, uint32_t offset) {
    acpi_remark(remarks, problem, table->signature, table->address, offset);
}

/* All views go through here, so that `view` never gets address 0 or a range that wraps around. */
const uint8_t *acpi_view(const struct memory *memory, uint64_t address, uint64_t size);

/* The table at `address`, with its header looked at. `expected` are its letters, or NULL if any will do. */
bool acpi_load(const struct memory *memory, uint64_t address, const char *expected, struct acpi_table *table,
               struct acpi_remarks *remarks);

/* A Generic Address Structure, 12 bytes. ACPI 6.3, 5.2.3.2. */
static inline struct acpi_register get_register(const uint8_t *at) {
    return (struct acpi_register){
        .space = at[0], .width = at[1], .offset = at[2], .access = at[3], .address = get64(at + 4)};
}

/* An entry of the MADT or the SRAT: a type, a length that covers both, the rest. */
struct acpi_entry {
    const uint8_t *bytes;
    uint32_t offset; /* in the table */
    uint8_t type;
    uint8_t length;
};

/* The entry at *at, and *at set to the next one. False at the end, or where the next one is not known. Each
   entry has at least 2 bytes, so a loop over it ends after length / 2 rounds at most. */
bool acpi_next_entry(const struct acpi_table *table, uint32_t *at, struct acpi_entry *entry,
                     struct acpi_remarks *remarks);

#endif
