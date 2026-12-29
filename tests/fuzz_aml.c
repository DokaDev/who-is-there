/* SPDX-License-Identifier: GPL-2.0-or-later */
/* For the fuzzer that comes with the compiler. The input is AML: a byte for the revision, 2 bytes for the
   length of the code of the DSDT, that code, and what is left is the code of an SSDT. */

#include "../src/aml.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MUST(condition)                                                                                      \
    do {                                                                                                     \
        if (!(condition)) {                                                                                  \
            fprintf(stderr, "fuzz: not so: %s\n", #condition);                                               \
            abort();                                                                                         \
        }                                                                                                    \
    } while (0)

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

static struct aml_name list[4096];

/* An allocation of exactly the size, so that the sanitizer sees its end. */
static struct acpi_table table(uint64_t address, const uint8_t *code, size_t size, uint8_t revision) {
    uint8_t *bytes = calloc(1, 36 + size);
    if (!bytes)
        abort();
    memcpy(bytes + 36, code, size);
    return (struct acpi_table){
        .address = address, .bytes = bytes, .length = (uint32_t)(36 + size), .revision = revision};
}

static void look_at_name(const struct aml_names *names, uint32_t i) {
    const struct aml_name *name = &names->list[i];
    MUST(i == 0 ? name->parent == AML_NONE : name->parent < i);
    MUST(name->kind < AML_KINDS);
    if (name->table != AML_NONE) {
        uint32_t length = names->tables[name->table].length;
        MUST(name->at <= name->end && name->end <= length && name->letters_at + 4 <= length);
        MUST(!memcmp(name->letters, names->tables[name->table].bytes + name->letters_at, 4));
    }
    if (i > 0) {
        char letters[5] = {0};
        memcpy(letters, name->letters, 4);
        uint32_t found = aml_find_below(names, name->parent, letters);
        MUST(found == (name->kind == AML_ALIAS ? name->target : i));
    }
    struct aml_constant value;
    enum aml_known known = aml_constant(names, i, &value);
    MUST(known != AML_NOT_THERE);
    if (known != AML_HAS_TO_RUN && value.type != AML_NUMBER) {
        volatile uint8_t last = 0;
        for (uint32_t k = 0; k < value.length; k++)
            last = value.bytes[k];
        (void)last;
    }
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (size < 3)
        return 0;
    size_t first = (size_t)(data[1] | data[2] << 8);
    if (first > size - 3)
        first = size - 3;
    struct acpi_table tables[2] = {table(0x1000, data + 3, first, data[0]),
                                   table(0x2000, data + 3 + first, size - 3 - first, 2)};
    struct aml_names names = {.list = list, .room = data[0] & 0x80 ? 40 : 4096};
    struct acpi_remark remark_list[16];
    struct acpi_remarks remarks = {.list = remark_list, .room = 16};
    bool whole = aml_read(tables, 2, &names, &remarks);
    MUST(names.count <= names.room && names.count >= 10);
    MUST(whole || names.count == names.room);
    /* Every name has at least 5 bytes of its own, so there is room for all of a short input. */
    MUST(whole || names.room == 40 || size > 5 * 4000);
    uint32_t children = 0;
    for (uint32_t i = 0; i < names.count; i++) {
        look_at_name(&names, i);
        for (uint32_t child = list[i].first; child != AML_NONE; child = list[child].next) {
            MUST(list[child].parent == i);
            children++;
        }
    }
    MUST(children == names.count - 1);
    struct acpi_root root_list[4];
    struct acpi_roots roots = {.list = root_list, .room = 4};
    aml_read_roots(&names, &roots);
    for (uint32_t i = 0; i < roots.count && i < roots.room; i++)
        MUST(root_list[i].first_bus <= root_list[i].last_bus);
    struct acpi_off off;
    acpi_off_by_letters(tables, 2, &off);
    acpi_off_by_bytes(tables, 2, &off);
    acpi_off_by_names(&names, &off);
    for (int i = 0; i < 2; i++)
        free((void *)(uintptr_t)tables[i].bytes);
    return 0;
}
