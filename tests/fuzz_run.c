/* SPDX-License-Identifier: GPL-2.0-or-later */
/* For the fuzzer that comes with the compiler. The input is AML as in fuzz_aml.c: a byte for the revision, 2
   bytes for the length of the code of the DSDT, that code, and the rest is the code of an SSDT. The start is
   run, then every name is asked for. Registers give what was written last. */

#include "../src/run.h"

#include <stdlib.h>
#include <string.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

enum { NAMES = 512, ROOM = 1 << 16 };

static uint8_t registers[256];

static bool read_one(void *context, uint8_t space, uint64_t address, uint32_t bits, uint64_t *value) {
    (void)context;
    *value = 0;
    if (bits != 8 && bits != 16 && bits != 32 && bits != 64)
        abort();
    if (space == 0xff)
        return false;
    for (uint32_t i = 0; i < bits / 8; i++)
        *value |= (uint64_t)registers[(address + i) % sizeof registers] << 8 * i;
    return true;
}

static bool write_one(void *context, uint8_t space, uint64_t address, uint32_t bits, uint64_t value) {
    (void)context;
    if (bits != 8 && bits != 16 && bits != 32 && bits != 64)
        abort();
    if (space == 0xff)
        return false;
    for (uint32_t i = 0; i < bits / 8; i++)
        registers[(address + i) % sizeof registers] = (uint8_t)(value >> 8 * i);
    return true;
}

static void wait_for(void *context, uint64_t microseconds, bool sleep) {
    (void)context, (void)microseconds, (void)sleep;
}
static uint64_t timer(void *context) {
    (void)context;
    return 1;
}

/* An allocation of exactly the size, so that the sanitizer sees its end. */
static struct acpi_table table(uint64_t address, const uint8_t *code, size_t size, uint8_t revision) {
    uint8_t *bytes = calloc(1, 36 + size);
    if (!bytes)
        abort();
    memcpy(bytes + 36, code, size);
    return (struct acpi_table){
        .address = address, .bytes = bytes, .length = (uint32_t)(36 + size), .revision = revision};
}

/* Reads every byte of a value. */
static void look_at(struct aml_machine *machine, const struct aml_result *value, uint32_t *left) {
    volatile uint8_t last = 0;
    if (value->name != AML_NONE && value->name >= machine->names->count)
        abort();
    if (value->type == AML_STRING || value->type == AML_BUFFER)
        for (uint32_t i = 0; i < value->length; i++)
            last = value->bytes[i];
    (void)last;
    for (uint32_t i = 0; value->type == AML_PACKAGE && value->name == AML_NONE && i < value->number; i++) {
        struct aml_result element;
        if (*left == 0)
            return;
        --*left;
        if (aml_element(machine, value, i, &element))
            look_at(machine, &element, left);
    }
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    static struct aml_name *list;
    if (size < 3)
        return 0;
    size_t first = (size_t)(data[1] | data[2] << 8);
    if (first > size - 3)
        first = size - 3;
    if (!list)
        list = malloc(NAMES * sizeof *list);
    memset(registers, 0, sizeof registers);
    struct acpi_table tables[2] = {table(0x1000, data + 3, first, data[0]),
                                   table(0x100000, data + 3 + first, size - 3 - first, 2)};
    static const uint8_t spaces[] = {AML_PCI, AML_EMBEDDED, AML_SMBUS, AML_CMOS};
    struct aml_names names = {.list = list, .room = NAMES};
    struct aml_machine machine = {
        .names = &names,
        .registers = {read_one, write_one, wait_for, timer, NULL, spaces, sizeof spaces},
        .steps = 2000,
        .room = aligned_alloc(8, ROOM),
        .room_size = ROOM};
    enum aml_end end = aml_start(&machine, tables, 2);
    if (end != AML_DONE && end != AML_NO_ROOM && end != AML_TOO_DEEP && end != AML_TOO_LONG)
        abort();
    uint32_t count = names.count;
    for (uint32_t name = 0; name < count && name < 64; name++) {
        const uint64_t arguments[7] = {0, 1, 2, 3, 4, 5, 6};
        struct aml_result value;
        uint32_t left = 1000;
        if (aml_run(&machine, name, arguments, list[name].kind == AML_METHOD ? list[name].arguments : 0,
                    &value))
            look_at(&machine, &value, &left);
        else if (machine.end >= AML_ENDS)
            abort();
        if (names.count != count || machine.deepest > AML_DEEPEST_RUN)
            abort();
    }
    free(machine.room);
    free((void *)(uintptr_t)tables[0].bytes);
    free((void *)(uintptr_t)tables[1].bytes);
    return 0;
}
