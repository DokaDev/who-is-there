/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Reading names from code that is wrong. What right code gives is compared with acpiexec, in
 * tests/acpiexec.py. */

#include "../src/aml.h"
#include "check.h"

#include <stdlib.h>
#include <string.h>

static struct acpi_table tables[2];
static struct aml_name list[512];
static struct aml_names names;
static struct acpi_remark remark_list[8];
static struct acpi_remarks remarks;

/* Reads one table with this code, which lies in an allocation of exactly its size. */
static bool read_code(const uint8_t *code, uint32_t size) {
    uint8_t *bytes = calloc(1, 36 + size);
    if (!bytes)
        abort();
    memcpy(bytes + 36, code, size);
    free((void *)(uintptr_t)tables[0].bytes);
    tables[0] = (struct acpi_table){
        .address = 0x1000, .bytes = bytes, .length = 36 + size, .signature = "DSDT", .revision = 2};
    if (names.room == 0)
        names = (struct aml_names){.list = list, .room = sizeof list / sizeof *list};
    remarks = (struct acpi_remarks){.list = remark_list, .room = 8};
    return aml_read(tables, 1, &names, &remarks);
}

#define READ(...) read_code((const uint8_t[]){__VA_ARGS__}, sizeof((const uint8_t[]){__VA_ARGS__}))
#define N(a, b, c, d) a, b, c, d

static bool there(const char *path) { return aml_find(&names, 0, path) != AML_NONE; }

static bool only_remark(enum acpi_problem problem, uint32_t offset) {
    return remarks.count == 1 && remark_list[0].problem == problem && remark_list[0].offset == offset &&
           remark_list[0].address == 0x1000 && !memcmp(remark_list[0].table, "DSDT", 4);
}

static bool is_number(const char *path, uint64_t number) {
    struct aml_constant value;
    return aml_constant(&names, aml_find(&names, 0, path), &value) == AML_CONSTANT &&
           value.type == AML_NUMBER && value.number == number;
}

static void test_wrong_code(void) {
    /* Nothing at all, and only the names that are always there. */
    CHECK(read_code((const uint8_t *)"", 0) && remarks.count == 0 && names.count == 10);
    CHECK(there("\\") && there("\\_SB") && there("_SB_") && there("\\_OSI") && !there("\\_SB_._HID"));

    /* A byte that is no code: the rest of its block is left out, not the block after it. */
    CHECK(READ(0x5b, 0x82, 13, N('D', 'E', 'V', '0'), 0x02, 0x08, N('L', 'O', 'S', 'T'), 1, 0, /* to 51 */
               0x08, N('N', 'E', 'X', 'T'), 0x0a, 7));
    CHECK(there("\\DEV0") && !there("\\DEV0.LOST") && is_number("\\NEXT", 7) && only_remark(ACPI_OPCODE, 43));
    CHECK(READ(0x5b, 0xf0, 0x08, N('L', 'O', 'S', 'T'), 1) && !there("LOST") && only_remark(ACPI_OPCODE, 36));

    /* A block that is longer than what is around it, one that is shorter than its own length, no block. */
    CHECK(READ(0x5b, 0x82, 6, N('D', 'E', 'V', '0')) && !there("DEV0") && only_remark(ACPI_ENTRY_OVER, 36));
    CHECK(READ(0x5b, 0x82, 0, N('D', 'E', 'V', '0')) && !there("DEV0") && only_remark(ACPI_ENTRY_OVER, 36));
    CHECK(READ(0x5b, 0x82, 0xc0, 0) && only_remark(ACPI_ENTRY_OVER, 36));
    CHECK(READ(0x5b, 0x82) && only_remark(ACPI_ENTRY_OVER, 36));
    CHECK(READ(0x5b) && only_remark(ACPI_OPCODE, 36));

    /* A name twice: the first one stays. In code that may not be run it is no fault. */
    CHECK(READ(0x08, N('A', 'A', 'A', 'A'), 1, 0x08, N('A', 'A', 'A', 'A'), 0) && is_number("AAAA", 1) &&
          only_remark(ACPI_TWICE, 42));
    CHECK(READ(0x08, N('A', 'A', 'A', 'A'), 1, 0xa0, 8, 1, 0x08, N('A', 'A', 'A', 'A'), 0) &&
          is_number("AAAA", 1) && remarks.count == 0);
    /* What may be there does not stand in the way of what is there for certain, with everything in it. */
    CHECK(READ(0xa0, 8, 0, 0x08, N('A', 'A', 'A', 'A'), 0, 0x08, N('A', 'A', 'A', 'A'), 1) &&
          !list[aml_find(&names, 0, "AAAA")].conditional && remarks.count == 0);
    CHECK(READ(0xa0, 15, 0, 0x5b, 0x82, 11, N('D', 'E', 'V', '0'), 0x08, N('A', 'A', 'A', 'A'), 0, /* to 52 */
               0x5b, 0x82, 11, N('D', 'E', 'V', '0'), 0x08, N('A', 'A', 'A', 'A'), 1));
    CHECK(!list[aml_find(&names, 0, "DEV0.AAAA")].conditional &&
          !list[aml_find(&names, 0, "DEV0")].conditional && remarks.count == 0);
    /* But which of the two values counts is not known, and neither is what was stored in. */
    CHECK(!is_number("DEV0.AAAA", 1) && list[aml_find(&names, 0, "DEV0.AAAA")].uncertain);
    CHECK(READ(0x08, N('A', 'A', 'A', 'A'), 1, 0x70, 0, N('A', 'A', 'A', 'A')) && !is_number("AAAA", 1));
    CHECK(READ(0x08, N('A', 'A', 'A', 'A'), 1, 0x9d, 0, N('A', 'A', 'A', 'A')) && !is_number("AAAA", 1));
    CHECK(READ(0x08, N('A', 'A', 'A', 'A'), 1, 0x75, N('A', 'A', 'A', 'A')) && !is_number("AAAA", 1));
    CHECK(READ(0x08, N('A', 'A', 'A', 'A'), 1, 0x70, N('A', 'A', 'A', 'A'), 0x60) && is_number("AAAA", 1));
    CHECK(READ(0x08, N('A', 'A', 'A', 'A'), 1, 0x70, 0x87, N('A', 'A', 'A', 'A'), 0x60) &&
          is_number("AAAA", 1));
    /* The root is no name to declare. */
    CHECK(READ(0x08, 0x5c, 0, 1) && only_remark(ACPI_TWICE, 36));
    /* Above the root is nothing. */
    CHECK(READ(0x08, 0x5e, N('A', 'A', 'A', 'A'), 1) && only_remark(ACPI_NO_NAME, 36));

    /* A place that is not there, and one that cannot have names in it. */
    CHECK(READ(0x10, 11, N('G', 'O', 'N', 'E'), 0x08, N('A', 'A', 'A', 'A'), 1, 0x08, N('B', 'B', 'B', 'B'),
               1) &&
          !there("AAAA") && there("BBBB") && only_remark(ACPI_NO_NAME, 37));
    CHECK(READ(0x08, N('A', 'A', 'A', 'A'), 1, 0x10, 11, N('A', 'A', 'A', 'A'), 0x08, N('B', 'B', 'B', 'B'),
               1) &&
          !there("AAAA.BBBB") && !there("BBBB") && only_remark(ACPI_NO_NAME, 43));

    /* A region whose address is a name that is not there, then a field of it, then what comes after. */
    CHECK(READ(0x5b, 0x80, N('R', 'E', 'G', '0'), 1, N('G', 'O', 'N', 'E'), 0x0a, 8, /* to 49 */
               0x5b, 0x81, 11, N('R', 'E', 'G', '0'), 1, N('F', 'L', 'D', '0'), 8, 0x08,
               N('B', 'B', 'B', 'B'), 1));
    CHECK(!there("REG0") && there("FLD0") && there("BBBB") && remarks.count == 2);
    CHECK(names.list[aml_find(&names, 0, "FLD0")].target == AML_NONE);

    /* The same name further up is not the one that is meant. */
    CHECK(READ(0x08, N('F', 'L', 'D', '0'), 1, 0x5b, 0x82, 18, N('D', 'E', 'V', '0'), /* to 49 */
               0x5b, 0x81, 11, N('G', 'O', 'N', 'E'), 1, N('F', 'L', 'D', '0'), 8) &&
          only_remark(ACPI_NO_NAME, 51));
    CHECK(aml_find(&names, aml_find(&names, 0, "DEV0"), "FLD0") == aml_find(&names, 0, "DEV0.FLD0"));

    /* ^ is the place above and no place further up. */
    CHECK(READ(0x08, N('A', 'A', 'A', 'A'), 1, 0x5b, 0x82, 12, N('D', 'E', 'V', '0'), /* to 49 */
               0x5b, 0x82, 5, N('D', 'E', 'V', '1')) &&
          remarks.count == 0);
    uint32_t inner = aml_find(&names, 0, "DEV0.DEV1");
    CHECK(aml_find(&names, inner, "^AAAA") == AML_NONE && aml_find(&names, inner, "^^AAAA") != AML_NONE &&
          aml_find(&names, inner, "AAAA") != AML_NONE);

    /* What is put into a place that may not be there may not be there either. */
    CHECK(READ(0xa0, 9, 1, 0x5b, 0x82, 5, N('D', 'E', 'V', '0'), /* to 46 */
               0x10, 11, N('D', 'E', 'V', '0'), 0x08, N('A', 'A', 'A', 'A'), 1));
    CHECK(list[aml_find(&names, 0, "DEV0")].conditional &&
          list[aml_find(&names, 0, "DEV0.AAAA")].conditional);

    /* The last argument of a call is not the place where its result goes. */
    CHECK(READ(0x08, N('A', 'A', 'A', 'A'), 1, 0x14, 6, N('M', 'E', 'T', 'H'), 1, /* to 49 */
               0x70, N('M', 'E', 'T', 'H'), 1, N('A', 'A', 'A', 'A')) &&
          remarks.count == 0 && !is_number("AAAA", 1));

    /* A method is only known without running it if its first term is a Return. */
    struct aml_constant value;
    CHECK(READ(0x14, 9, N('M', 'E', 'T', 'H'), 0, 0xa4, 0x0a, 5, 0x14, 9, N('M', 'E', 'T', '2'), 0, 0xa3,
               0x0a, 5));
    CHECK(aml_constant(&names, aml_find(&names, 0, "METH"), &value) == AML_RETURNS && value.number == 5 &&
          aml_constant(&names, aml_find(&names, 0, "MET2"), &value) == AML_HAS_TO_RUN);

    /* Numbers have 64 bits, but 32 if the DSDT is of version 1. */
    CHECK(READ(0x08, N('A', 'A', 'A', 'A'), 0x0e, 1, 2, 3, 4, 5, 6, 7, 8) &&
          is_number("AAAA", 0x0807060504030201));
    tables[0].revision = 1;
    CHECK(aml_read(tables, 1, &names, &remarks) && is_number("AAAA", 0x04030201));

    /* In a length of several bytes, bits 4 and 5 of the first one do not count. */
    CHECK(READ(0x5b, 0x82, 0x7c, 0, N('D', 'E', 'V', '0'), 0x08, N('A', 'A', 'A', 'A'), 1) &&
          remarks.count == 0 && is_number("DEV0.AAAA", 1));

    /* An If that is shorter than its own length: it ends what is around it. */
    CHECK(READ(0xa0, 0, 0x08, N('A', 'A', 'A', 'A'), 1) && !there("AAAA") &&
          only_remark(ACPI_ENTRY_OVER, 36));
    CHECK(READ(0xa0, 0x41, 0, 1, 0x08, N('A', 'A', 'A', 'A'), 1) && !there("AAAA") &&
          only_remark(ACPI_ENTRY_OVER, 36));

    /* Letters that no name has, a name that is cut off, a string without an end. */
    CHECK(READ(0x08, N('a', 'A', 'A', 'A'), 1) && only_remark(ACPI_OPCODE, 36));
    CHECK(READ(0x08, N('A', 'A', 0, 'A'), 1) && only_remark(ACPI_OPCODE, 36));
    CHECK(READ(0x08, N('0', 'A', 'A', 'A'), 1) && only_remark(ACPI_OPCODE, 36));
    CHECK(READ(0x08, 'A', 'A', 'A') && only_remark(ACPI_OPCODE, 36));
    CHECK(READ(0x08, 0x2f, 200, N('A', 'A', 'A', 'A'), 1) && only_remark(ACPI_OPCODE, 36));
    CHECK(READ(0x08, N('A', 'A', 'A', 'A'), 0x0d, 'x', 'y') && !there("AAAA") && remarks.count == 1);

    /* More bits in fields than a number of 32 bits can count. */
    CHECK(READ(0x5b, 0x80, N('R', 'E', 'G', '0'), 1, 1, 1, /* to 45 */
               0x5b, 0x81, 26, N('R', 'E', 'G', '0'), 1, N('F', 'L', 'D', '0'), 8, 0, 0xcf, 0xff, 0xff, 0xff,
               N('F', 'L', 'D', '1'), 8, 0, 0xcf, 0xff, 0xff, 0xff));
    CHECK(there("FLD0") && there("FLD1") && remarks.count == 0);
}

/* Blocks in each other, more than there is room for: no more stack is used. */
static void test_deep(void) {
    enum { LEVELS = 300 };
    uint8_t code[6 * LEVELS];
    for (uint32_t i = 0; i < LEVELS; i++) {
        uint32_t length = sizeof code - 6 * i - 1;
        code[6 * i] = 0xa0; /* If (1) */
        code[6 * i + 1] = (uint8_t)(0x80 | (length & 15));
        code[6 * i + 2] = (uint8_t)(length >> 4);
        code[6 * i + 3] = (uint8_t)(length >> 12);
        code[6 * i + 4] = 1;
        code[6 * i + 5] = 0xa3;
    }
    CHECK(read_code(code, sizeof code) && only_remark(ACPI_TOO_DEEP, 36 + 6 * 63 + 5));
    memset(code, 0x92, sizeof code); /* LNot (LNot (... */
    CHECK(read_code(code, sizeof code) && only_remark(ACPI_TOO_DEEP, 36 + 64));
}

/* Too little room: what is there is right, and the caller hears of it. */
static void test_room(void) {
    static const uint8_t code[] = {0x08, 'A', 'A', 'A', 'A', 1, 0x08, 'B', 'B', 'B', 'B', 1};
    for (uint32_t room = 0; room < 13; room++) {
        names = (struct aml_names){.list = list, .room = room};
        if (room == 0)
            names.list = NULL;
        struct aml_names before = names;
        tables[0].revision = 2;
        bool whole = aml_read(tables, 0, &names, &remarks);
        CHECK(whole == (room >= 10));
        names = before;
        if (room > 0)
            CHECK(read_code(code, sizeof code) == (room >= 12) && names.count == (room > 12 ? 12 : room));
    }
    CHECK(there("AAAA") && there("BBBB"));
    names.room = 0;
}

/* Cut off after every byte: no byte after the end, and never a name with a wrong value. */
static void test_cut(void) {
    static const uint8_t code[] = {
        0x10, 0x4e, 5,    0x5c, '_', 'S',  'B',  '_',  0x5b, 0x82, 0x45, 5,   'D',  'E',  'V',  '0',  /* 16 */
        0x08, '_',  'H',  'I',  'D', 0x0c, 0x41, 0xd0, 0x0a, 0x03, 0x08, '_', 'S',  'T',  'A',  0x0a, /* 32 */
        15,   0x08, '_',  'C',  'R', 'S',  0x11, 6,    0x0a, 3,    1,    2,   3,    0x14, 7,    'M',  /* 48 */
        'E',  'T',  '0',  2,    'a', 0x5b, 0x80, 'R',  'E',  'G',  '0',  1,   0x0b, 1,    2,    0x0a, /* 64 */
        8,    0x5b, 0x81, 11,   'R', 'E',  'G',  '0',  1,    'F',  'L',  'D', '0',  8,    0x5b, 0x01, /* 80 */
        'M',  'U',  'T',  '0',  0,   0x8a, '_',  'C',  'R',  'S',  0,    'D', 'W',  'D',  '0'};
    for (uint32_t size = 0; size <= sizeof code; size++) {
        uint8_t copy[sizeof code];
        memcpy(copy, code, sizeof code);
        /* With the lengths as they are, and with lengths that fit. */
        for (int fits = 0; fits < 2; fits++) {
            if (fits && size > 12) {
                copy[1] = (uint8_t)(0x40 | ((size - 1) & 15));
                copy[2] = (uint8_t)((size - 1) >> 4);
                copy[10] = (uint8_t)(0x40 | ((size - 10) & 15));
                copy[11] = (uint8_t)((size - 10) >> 4);
            }
            CHECK(read_code(copy, size));
            CHECK(!there("\\_SB_.DEV0._HID") || is_number("\\_SB_.DEV0._HID", 0x030ad041));
            CHECK(!there("\\_SB_.DEV0._STA") || is_number("\\_SB_.DEV0._STA", 15));
            CHECK((fits ? size >= 33 : size == sizeof code) == there("\\_SB_.DEV0._STA"));
        }
    }
}

static void test_ids(void) {
    /* EisaId("PNP0A03") as _CID, "PNP0A08" as a string, a list with both. */
    CHECK(READ(0x5b, 0x82, 15, N('D', 'E', 'V', '0'), 0x08, N('_', 'C', 'I', 'D'), 0x0c, 0x41, 0xd0, 0x0a,
               0x03));
    uint32_t device = aml_find(&names, 0, "DEV0");
    CHECK(aml_has_id(&names, device, "PNP0A03") == AML_CONSTANT &&
          aml_has_id(&names, device, "PNP0A08") == AML_NOT_THERE);
    CHECK(READ(0x5b, 0x82, 19, N('D', 'E', 'V', '0'), 0x08, N('_', 'H', 'I', 'D'), 0x0d, 'P', 'N', 'P', '0',
               'A', '0', '8', 0));
    CHECK(aml_has_id(&names, device, "PNP0A03") == AML_NOT_THERE &&
          aml_has_id(&names, device, "PNP0A08") == AML_CONSTANT);
    CHECK(READ(0x5b, 0x82, 28, N('D', 'E', 'V', '0'), 0x08, N('_', 'C', 'I', 'D'), 0x12, 17, 2, 0x0c, 0x41,
               0xd0, 0x0a, 0x03, 0x0d, 'A', 'C', 'P', 'I', '0', '0', '1', '6', 0));
    CHECK(aml_has_id(&names, device, "PNP0A03") == AML_CONSTANT &&
          aml_has_id(&names, device, "PNP0A08") == AML_NOT_THERE);
    CHECK(aml_has_id(&names, device, "ACPI0016") == AML_CONSTANT &&
          aml_has_id(&names, device, "ACPI0017") == AML_NOT_THERE &&
          aml_has_id(&names, device, "ACPI001") == AML_NOT_THERE);

    /* Buses 16 to 31 after a descriptor for ports, then cut off at every byte. */
    static const uint8_t resources[] = {0x47, 1, 0xf8, 0x0c, 0xf8, 0x0c, 1, 8, 0x88, 13, 0, 2,    0xc,
                                        0,    0, 0,    16,   0,    31,   0, 0, 0,    16, 0, 0x79, 0};
    uint8_t first, last;
    for (uint32_t size = 0; size <= sizeof resources; size++) {
        uint8_t *copy = malloc(size ? size : 1);
        if (!copy)
            abort();
        memcpy(copy, resources, size);
        bool found = aml_find_buses(copy, size, &first, &last);
        CHECK(found == (size >= 24) && (!found || (first == 16 && last == 31)));
        free(copy);
    }
    /* Not buses but ports, and buses in a descriptor that is too short for them. */
    static const uint8_t ports[] = {0x88, 13, 0, 1, 0xc, 0, 0, 0, 16, 0, 31, 0, 0, 0, 16, 0};
    CHECK(!aml_find_buses(ports, sizeof ports, &first, &last));
    static const uint8_t cut[] = {2, 0xc, 0, 0, 0, 16, 0};
    uint8_t *copy = malloc(3 + sizeof cut);
    if (!copy)
        abort();
    memcpy(copy, (const uint8_t[]){0x88, sizeof cut, 0}, 3);
    memcpy(copy + 3, cut, sizeof cut);
    CHECK(!aml_find_buses(copy, 3 + sizeof cut, &first, &last));
    free(copy);
}

/* One number that has both values, as names. */
static void test_off_by_names(void) {
    struct acpi_off off;
    CHECK(READ(0x08, N('_', 'S', '5', '_'), 0x12, 5, 1, 0x0b, 5, 7));
    CHECK(acpi_off_by_names(&names, &off) && off.pm1a == 5 && off.pm1b == 7 && off.offset == 37);
}

void test_read(void) {
    test_wrong_code();
    test_deep();
    test_room();
    test_cut();
    test_ids();
    test_off_by_names();
    free((void *)(uintptr_t)tables[0].bytes);
}
