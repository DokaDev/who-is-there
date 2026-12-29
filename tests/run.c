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
    CHECK(start(512, 1 << 16, both, 2) && gives("\\PCI0.REGS", 0x201) && gives("\\PCI0.EC00.REGS", 0x301));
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
    for (uint32_t room = 0; room < names.count; room++) {
        CHECK(!start(room, 1 << 14, NULL, 0) && machine.end == AML_NO_ROOM);
        CHECK(!call("\\WAIS") || room > 10);
    }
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
    free(machine.room);
    free(file.bytes);
}
