/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Running tests/ends.asl: how calls end, and which registers they use. What right code returns is compared
   with acpiexec, in tests/acpiexec.py. */

#include "../src/run.h"
#include "check.h"

#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

static struct aml_name list[512];
static struct aml_names names;
static struct aml_machine machine;
static struct acpi_table tables[2];
static struct aml_result result;

/* What the code did, one letter for each access: space, address, bits, value. */
static char written[512];
static uint32_t length;
static uint32_t accesses;

static void note(char what, uint8_t space, uint64_t address, uint32_t bits, uint64_t value) {
    accesses++;
    if (address >= 0x100000 && space == AML_MEMORY) /* too many to write them down */
        return;
    int size = snprintf(written + length, sizeof written - length, "%c%u:%" PRIx64 "/%u=%" PRIx64 " ", what,
                        space, address, bits, value);
    length += (uint32_t)size;
    if (length >= sizeof written)
        abort();
}

static bool read_one(void *context, uint8_t space, uint64_t address, uint32_t bits, uint64_t *value) {
    CHECK(context == &machine);
    if (address == 0xbad0)
        return false;
    bool bridge = space == AML_PCI && address >> 12 == (1ull << 32 | 0x20 << 20 | 1 << 15) >> 12;
    *value = bridge && (address & 0xfff) == 0x0e   ? 0x81
             : bridge && (address & 0xfff) == 0x19 ? 0x21
                                                   : 0xa5a5a5a5;
    if (bits < 64)
        *value &= ((uint64_t)1 << bits) - 1;
    note('r', space, address, bits, *value);
    return true;
}

static bool write_one(void *context, uint8_t space, uint64_t address, uint32_t bits, uint64_t value) {
    CHECK(context == &machine);
    note('w', space, address, bits, value);
    return address != 0xbad0;
}

static void wait_for(void *context, uint64_t microseconds, bool sleep) {
    CHECK(context == &machine);
    note(sleep ? 's' : 'b', 0, 0, 0, microseconds);
}

static uint64_t timer(void *context) {
    CHECK(context == &machine);
    return 77;
}

static bool start(uint32_t names_room, uint32_t room, const uint8_t *spaces, uint32_t count) {
    free(machine.room);
    names = (struct aml_names){.list = list, .room = names_room};
    machine =
        (struct aml_machine){.names = &names,
                             .registers = {read_one, write_one, wait_for, timer, &machine, spaces, count},
                             .steps = 100000,
                             .room = aligned_alloc(8, room),
                             .room_size = room};
    return aml_start(&machine, tables, 1) == AML_DONE;
}

static bool call(const char *path) {
    written[length = 0] = 0;
    return aml_run(&machine, aml_find(&names, 0, path), NULL, 0, &result);
}

static bool gives(const char *path, uint64_t number) {
    return call(path) && machine.end == AML_DONE && result.type == AML_NUMBER && result.name == AML_NONE &&
           result.number == number;
}

/* The call ends for this reason, at a place in the table, and the next one is not disturbed by it. */
static bool ends(const char *path, enum aml_end end) {
    uint32_t count = names.count;
    bool right = !call(path) && machine.end == end && machine.end_table == tables[0].address &&
                 machine.end_offset >= 36 && machine.end_offset < tables[0].length;
    return right && names.count == count && call("\\FINE");
}

static void test_ends(void) {
    CHECK(start(512, 1 << 18, NULL, 0) && machine.end == AML_DONE);
    for (uint32_t i = 0; i < AML_ENDS; i++)
        CHECK(machine.ignored[i] == 0);
    CHECK(gives("\\FINE", 1));
    CHECK(ends("\\DEEP", AML_TOO_DEEP) && machine.deepest == AML_DEEPEST_RUN);
    CHECK(ends("\\LOOP", AML_TOO_LONG) && gives("\\KEPT", 2)); /* what was stored stays */
    CHECK(ends("\\GONE", AML_NO_NAME));
    CHECK(ends("\\NONE", AML_NO_VALUE));
    CHECK(ends("\\DIVI", AML_WRONG));
    CHECK(ends("\\REVI", AML_UNKNOWN));
    CHECK(ends("\\FILL", AML_NO_ROOM) && ends("\\HUGE", AML_NO_ROOM));
    CHECK(ends("\\EVER", AML_TOO_LONG));
    CHECK(ends("\\SEL2", AML_TOO_LONG));
    CHECK(ends("\\GON1", AML_GONE) && ends("\\GON2", AML_GONE) && ends("\\GON3", AML_GONE) &&
          ends("\\GON4", AML_GONE) && ends("\\GON5", AML_GONE) && ends("\\GON6", AML_GONE) &&
          ends("\\GON7", AML_GONE) && ends("\\GON8", AML_GONE) && ends("\\GON9", AML_GONE));
    CHECK(gives("\\KEE1", 5) && ends("\\KEE2", AML_GONE) && ends("\\KEE3", AML_GONE));
    CHECK(!call("\\KEEP") && machine.end == AML_GONE && !call("\\GNAM") && machine.end == AML_GONE &&
          !call("\\GRE0") && machine.end == AML_GONE);
    CHECK(gives("\\RNGS", 2) && gives("\\MOVE", 1));
    accesses = 0;
    CHECK(ends("\\WLON", AML_TOO_LONG) && accesses > 90000 && accesses <= 100000);
    CHECK(!call("\\NOTH") && machine.end == AML_DONE && gives("\\KEPT", 3));
    CHECK(!call("\\NOT_") && machine.end == AML_NO_NAME);
    CHECK(!aml_run(&machine, names.count, NULL, 0, &result) && machine.end == AML_NO_NAME);
    CHECK(!call("\\BADF") && machine.end == AML_NO_REGISTER);
    CHECK(!call("\\SMBF") && machine.end == AML_UNKNOWN && length == 0);
    CHECK(!strcmp(aml_end_text(AML_TOO_DEEP), "nested too deep") &&
          !strcmp(aml_end_text(AML_ENDS), "unknown"));
}

static void test_arguments(void) {
    const uint64_t two[] = {40, 2};
    uint32_t name = aml_find(&names, 0, "\\ADDS");
    CHECK(aml_run(&machine, name, two, 2, &result) && result.number == 42);
    CHECK(!aml_run(&machine, name, two, 1, &result) && machine.end == AML_WRONG);
    CHECK(!aml_run(&machine, aml_find(&names, 0, "\\KEPT"), two, 1, &result) && machine.end == AML_WRONG);
}

static void test_elements(void) {
    struct aml_result element, inner;
    CHECK(call("\\PACK") && result.type == AML_PACKAGE && result.number == 5);
    CHECK(aml_element(&machine, &result, 0, &element) && element.type == AML_NUMBER && element.number == 7);
    CHECK(!aml_element(&machine, &element, 0, &inner)); /* not a package */
    CHECK(aml_element(&machine, &result, 1, &element) && element.type == AML_STRING && element.length == 4 &&
          !memcmp(element.bytes, "text", 4));
    CHECK(aml_element(&machine, &result, 2, &element) && element.type == AML_BUFFER && element.length == 2 &&
          element.bytes[1] == 2);
    CHECK(aml_element(&machine, &result, 3, &element) && element.type == AML_PACKAGE &&
          aml_element(&machine, &element, 0, &inner) && inner.number == 8);
    CHECK(aml_element(&machine, &result, 4, &element) && element.name == aml_find(&names, 0, "\\PCI0"));
    CHECK(!aml_element(&machine, &result, 5, &element) &&
          !aml_element(&machine, &result, UINT32_MAX, &element));
}

static bool did(const char *right) {
    if (strcmp(written, right) != 0)
        printf("    did: %s\n", written);
    return strcmp(written, right) == 0;
}

static void test_registers(void) {
    CHECK(gives("\\LOWR", 5) && did("r0:1000/32=a5a5a5a5 "));
    CHECK(gives("\\UPPR", 0xa5a5a5a) && gives("\\WHOL", 0xa5a5a5a5) && did("r0:1004/32=a5a5a5a5 "));
    CHECK(!call("\\WLOW") && did("r0:1000/32=a5a5a5a5 w0:1000/32=a5a5a5a5 "));
    CHECK(!call("\\WONE") && did("w0:1008/16=fff5 "));
    CHECK(gives("\\BYTF", 0xa5) && did("r0:100c/8=a5 "));
    CHECK(gives("\\WRDF", 0xa5) && did("r0:100e/16=a5a5 "));
    CHECK(gives("\\IDXF", 0xa5a5) && did("w1:70/8=5 r1:71/8=a5 w1:70/8=6 r1:71/8=a5 "));
    CHECK(!call("\\WIDX") && did("w1:70/8=5 w1:71/8=34 w1:70/8=6 w1:71/8=12 "));
    /* Segment 1, the bus of the root from its method, the bus behind the bridge from the bridge. */
    CHECK(gives("\\PCI0.ROOF", 0xa5) && did("r2:102000040/8=a5 "));
    CHECK(gives("\\PCI0.BRID.DEV0.CONB", 0xa5) &&
          did("r2:10200800e/8=81 r2:102008019/8=21 r2:102113044/8=a5 "));
    CHECK(gives("\\WAIS", 77) && did("b0:0/0=32 s0:0/0=bb8 "));
    CHECK(gives("\\LATE", UINT64_MAX) && did("s0:0/0=4e20 "));
}

/* The two numbers for "off" as a method returns them, which reads one of them out of a register. */
static void test_off(void) {
    struct acpi_off off = {0};
    CHECK(acpi_off_by_running(&machine, &off) && off.pm1a == 0xa5 && off.pm1b == 6 && off.table == 0x1000);
    CHECK(!memcmp(tables[0].bytes + off.offset, "_S5_", 4));
}

/* The code hears of the spaces that the caller has, and of no others. */
static void test_spaces(void) {
    static const uint8_t pci[] = {AML_PCI}, both[] = {AML_PCI, AML_EMBEDDED};
    CHECK(gives("\\PCI0.REGS", 0) && gives("\\PCI0.EC00.REGS", 0));
    CHECK(start(512, 1 << 16, pci, 1) && gives("\\PCI0.REGS", 0x201) && gives("\\PCI0.EC00.REGS", 0));
    CHECK(gives("\\PCI0.BRID.DEV0.REGS", 0x201));
    CHECK(start(512, 1 << 16, both, 2) && gives("\\PCI0.REGS", 0x201) && gives("\\PCI0.EC00.REGS", 0x301) &&
          gives("\\PCI0.EC01.REGS", 0x301));
}

/* With every size of the room up to one that is enough the start says so, and nothing is written behind it.
 */
static void test_room(void) {
    uint32_t enough = 0;
    for (uint32_t room = 0; room < 1 << 15 && !enough; room += 8) {
        if (start(128, room, NULL, 0) && gives("\\FINE", 1))
            enough = room;
        else
            CHECK(machine.end == AML_NO_ROOM || machine.end == AML_NO_NAME || machine.ignored[AML_NO_ROOM]);
    }
    CHECK(enough > 128 * 16 && enough < 128 * 16 + 4096);
    /* In a small room the values are moved often, each time at another place in the code. */
    for (uint32_t room = enough + 2048; room < enough + 4096; room += 64)
        CHECK(start(128, room, NULL, 0) && gives("\\MOVE", 1));
    for (uint32_t room = 0; room < names.count; room++) {
        CHECK(!start(room, 1 << 14, NULL, 0) && machine.end == AML_NO_ROOM);
        CHECK(!call("\\WAIS") || room > 10);
    }
}

static uint8_t *by_hand;

/* Starts a table with this code, which lies in an allocation of exactly its size. */
static bool start_code(const uint8_t *code, uint32_t size) {
    free(by_hand);
    by_hand = calloc(1, 36 + size);
    if (!by_hand)
        abort();
    memcpy(by_hand + 36, code, size);
    tables[0].bytes = by_hand;
    tables[0].length = 36 + size;
    return start(64, 1 << 16, NULL, 0);
}

#define START(...) start_code((const uint8_t[]){__VA_ARGS__}, sizeof((const uint8_t[]){__VA_ARGS__}))
#define N(a, b, c, d) a, b, c, d

/* Code that iasl does not write. */
static void test_code(void) {
    /* One number that has both values for "off". */
    struct acpi_off off;
    CHECK(START(0x08, N('_', 'S', '5', '_'), 0x12, 5, 1, 0x0b, 5, 7));
    CHECK(acpi_off_by_running(&machine, &off) && off.pm1a == 5 && off.pm1b == 7 && off.offset == 37);

    /* Fields of a region that is not there: the names are there, so none further up is taken for them, and
       what comes after them in the table is done. */
    CHECK(START(0x08, N('F', 'L', 'D', '0'), 1, 0x5b, 0x82, 30, N('D', 'E', 'V', '0'), /* to 49 */
                0x5b, 0x81, 11, N('G', 'O', 'N', 'E'), 1, N('F', 'L', 'D', '0'), 8,    /* to 62 */
                0x14, 11, N('M', 'E', 'T', 'H'), 0, 0xa4, N('F', 'L', 'D', '0'), 0x08, N('A', 'A', 'A', 'A'),
                1));
    CHECK(machine.ignored[AML_NO_NAME] == 1 && gives("\\AAAA", 1) && gives("\\FLD0", 1));
    CHECK(!call("\\DEV0.METH") && machine.end == AML_NO_VALUE);

    /* A table calls a method that makes names and then fails: they go. What the table makes after that stays,
       and so does a reference to it. */
    CHECK(START(0x14, 24, N('M', 'E', 'T', 'H'), 0, 0x08, N('T', 'E', 'M', 'P'), 1, 0x08, 0x5c,
                N('O', 'U', 'T', 'S'), 0x0a, 2, 0x85, 1, 0, 0, /* to 61 */
                N('M', 'E', 'T', 'H'), 0x08, N('N', 'U', 'M', 'B'), 0x0a, 5, 0x08, N('K', 'E', 'E', 'P'), 1,
                0x9d, 0x71, N('N', 'U', 'M', 'B'), N('K', 'E', 'E', 'P')));
    CHECK(machine.ignored[AML_WRONG] == 1 && aml_find(&names, 0, "\\OUTS") == AML_NONE &&
          aml_find(&names, 0, "\\METH.TEMP") == AML_NONE);
    CHECK(gives("\\NUMB", 5) && call("\\KEEP") && result.name == aml_find(&names, 0, "\\NUMB"));

    /* Name (COPY, BUFF) makes another buffer: a store in it does not change the first one. */
    CHECK(START(0x08, N('B', 'U', 'F', 'F'), 0x11, 5, 0x0a, 2, 1, 2, 0x08, N('C', 'O', 'P', 'Y'),
                N('B', 'U', 'F', 'F'), 0x14, 25, N('M', 'E', 'T', 'H'), 0, /* Store (9, COPY [0]) */
                0x70, 0x0a, 9, 0x88, N('C', 'O', 'P', 'Y'), 0, 0, 0xa4, 0x83, 0x88, N('B', 'U', 'F', 'F'), 0,
                0));
    CHECK(gives("\\METH", 1) && call("\\COPY") && result.length == 2 && result.bytes[0] == 9);

    /* The number of a bank is a local. If the field is asked for from outside, there is none. */
    CHECK(START(0x5b, 0x80, N('R', 'E', 'G', '0'), 0, 0x0a, 16, 0x0a, 8,            /* to 47 */
                0x5b, 0x81, 11, N('R', 'E', 'G', '0'), 1, N('B', 'A', 'N', 'K'), 8, /* to 60 */
                0x5b, 0x87, 16, N('R', 'E', 'G', '0'), N('B', 'A', 'N', 'K'), 0x60, 1, N('F', 'L', 'D', '0'),
                8));
    CHECK(!call("\\FLD0") && machine.end == AML_WRONG && gives("\\BANK", 0xa5));

    /* A package that is said to be two bytes longer than it is: the name behind it is there. */
    CHECK(START(0x08, N('P', 'A', 'C', 'K'), 0x12, 6, 1, 0x0a, 5, 0x08, N('A', 'A', 'A', 'A'), 0x0a, 7));
    struct aml_result element;
    CHECK(call("\\PACK") && result.number == 1 && aml_element(&machine, &result, 0, &element) &&
          element.number == 5 && gives("\\AAAA", 7));
    for (uint32_t i = 0; i < AML_ENDS; i++)
        CHECK(machine.ignored[i] == 0);
}

void test_run(const char *path) {
    struct file file;
    bool there = file_read(&file, path) && file.size >= 36;
    CHECK(there);
    if (!there)
        return;
    tables[0] = (struct acpi_table){.address = 0x1000,
                                    .bytes = file.bytes,
                                    .length = (uint32_t)file.size,
                                    .signature = "DSDT",
                                    .revision = 2};
    test_ends();
    test_arguments();
    test_elements();
    test_registers();
    test_off();
    test_spaces();
    test_room();
    test_code();
    free(machine.room);
    free(by_hand);
    free(file.bytes);
}
