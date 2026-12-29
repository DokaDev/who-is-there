/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Runs the AML of a machine with registers that are played as acpiexec plays them:
     play all MACHINE...       how the start ended; then, after _STA has been called for the devices once
   more, as acpiexec does it, the value of every name, and what a few names say for every device play every
   MACHINE...     the same, with what every method without arguments returns play run MACHINE PATH...  what
   each of the paths gives, after the start play size MACHINE...      how much stack and room `all` needs Each
   MACHINE is its DSDT, then its SSDTs, with commas between the files. */

#define _XOPEN_SOURCE 700
#include "../src/run.h"
#include "fake.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>

#define MOST_TABLES 256
#define MOST_NAMES (1u << 16)
#define ROOM (16u << 20)

struct machine {
    struct acpi_table tables[MOST_TABLES];
    uint32_t count;
    struct aml_names names;
    struct aml_machine run;
};

/* Every space of registers is memory that begins with 0. */
struct cell {
    uint64_t address;
    uint8_t space, byte;
    bool used;
};
static struct cell cells[1u << 16];
static uint32_t cell_count;

static struct cell *cell_at(uint8_t space, uint64_t address) {
    if (space == AML_PCI) /* acpiexec does not tell the devices of PCI apart */
        address &= 0xfff;
    uint32_t i = (uint32_t)((address * 0x9e3779b97f4a7c15u ^ space * 0x517cc1b7u) >> 40) % (1u << 16);
    while (cells[i].used && (cells[i].address != address || cells[i].space != space))
        i = (i + 1) % (1u << 16);
    return &cells[i];
}

/* Those that acpiexec has handlers for, in its order. For PCI it has its own and does not say so to the code.
 */
static const uint8_t spaces[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 0x7f, 0x80, 0xe4};

static bool has_space(uint8_t space) { return space < 3 || memchr(spaces, space, sizeof spaces); }

static bool read_register(void *context, uint8_t space, uint64_t address, uint32_t bits, uint64_t *value) {
    (void)context;
    *value = 0;
    if (!has_space(space))
        return false;
    for (uint32_t i = 0; i < bits / 8; i++)
        *value |= (uint64_t)cell_at(space, address + i)->byte << 8 * i;
    return true;
}

static bool write_register(void *context, uint8_t space, uint64_t address, uint32_t bits, uint64_t value) {
    (void)context;
    if (!has_space(space))
        return false;
    for (uint32_t i = 0; i < bits / 8; i++) {
        struct cell *cell = cell_at(space, address + i);
        if (!cell->used && ++cell_count > sizeof cells / sizeof *cells / 2)
            return false;
        *cell = (struct cell){.address = space == AML_PCI ? (address + i) & 0xfff : address + i,
                              .space = space,
                              .byte = (uint8_t)(value >> 8 * i),
                              .used = true};
    }
    return true;
}

static uint64_t now; /* in units of 100 ns; only waiting and asking let it go on */
static void wait_for(void *context, uint64_t microseconds, bool sleep) {
    (void)context, (void)sleep;
    now += microseconds * 10;
}
static uint64_t timer(void *context) {
    (void)context;
    return now += 10;
}

static bool load(struct machine *machine, const char *text) {
    char *left = strdup(text);
    machine->count = 0;
    for (char *name = strtok(left, ","); name; name = strtok(NULL, ",")) {
        struct file file;
        if (machine->count == MOST_TABLES || !file_read(&file, name) || file.size < 36 ||
            get32_at(file.bytes + 4) > file.size || get32_at(file.bytes + 4) < 36) {
            fprintf(stderr, "play: cannot use %s\n", name);
            return false;
        }
        uint32_t length = get32_at(file.bytes + 4);
        uint8_t *bytes = malloc(length);
        memcpy(bytes, file.bytes, length);
        free(file.bytes);
        struct acpi_table *table = &machine->tables[machine->count];
        *table = (struct acpi_table){.address = machine_address(machine->count),
                                     .bytes = bytes,
                                     .length = length,
                                     .revision = bytes[8]};
        memcpy(table->signature, bytes, 4);
        machine->count++;
    }
    free(left);
    return machine->count > 0;
}

static void drop(struct machine *machine) {
    while (machine->count > 0)
        free((void *)(uintptr_t)machine->tables[--machine->count].bytes);
}

static void show_path(const struct aml_names *names, uint32_t name) {
    if (name == 0) {
        putchar('\\');
        return;
    }
    show_path(names, names->list[name].parent);
    printf(names->list[name].parent ? ".%.4s" : "%.4s", (const char *)names->list[name].letters);
}

static void show(struct machine *machine, const struct aml_result *value, int depth) {
    if (value->name != AML_NONE) {
        show_path(&machine->names, value->name);
    } else if (value->type == AML_NUMBER) {
        printf("%" PRIx64, value->number);
    } else if (value->type == AML_PACKAGE) {
        putchar('[');
        for (uint32_t i = 0; i < value->number && depth < 100; i++) {
            struct aml_result element;
            if (i)
                printf(", ");
            if (aml_element(&machine->run, value, i, &element))
                show(machine, &element, depth + 1);
            else
                putchar('-');
        }
        putchar(']');
    } else {
        static const char special[] = "\a\b\t\n\v\f\r\"'\\", written[] = "abtnvfr\"'\\";
        printf(value->type == AML_STRING ? "\"" : "{");
        for (uint32_t i = 0; i < value->length; i++) {
            uint8_t byte = value->bytes[i];
            if (value->type == AML_BUFFER)
                printf("%02x", byte);
            else if (byte && strchr(special, byte))
                printf("\\%c", written[strchr(special, byte) - special]);
            else
                printf(byte >= ' ' && byte < 127 ? "%c" : "\\x%02X", byte);
        }
        printf(value->type == AML_STRING ? "\"" : "}");
    }
}

static void show_end(const struct machine *machine) {
    const struct aml_machine *run = &machine->run;
    printf("%s", aml_end_text(run->end));
    for (uint32_t i = 0; run->end != AML_DONE && i < machine->count; i++)
        if (machine->tables[i].address == run->end_table)
            printf(" (table %" PRIu32 ", %" PRIu32 ")", i, run->end_offset);
}

/* Every device whose devices above are there. */
static void ask_status(struct machine *machine) {
    const struct aml_names *names = &machine->names;
    for (uint32_t name = names->list[0].first; name != AML_NONE;) {
        uint64_t status = 15;
        struct aml_result value;
        uint32_t method =
            names->list[name].kind == AML_DEVICE ? aml_find_below(names, name, "_STA") : AML_NONE;
        bool failed = method != AML_NONE &&
                      !(aml_run(&machine->run, method, NULL, 0, &value) && value.type == AML_NUMBER);
        if (method != AML_NONE && !failed)
            status = value.number;
        if (!failed && status & 9 && names->list[name].first != AML_NONE) {
            name = names->list[name].first;
            continue;
        }
        while (name != 0 && names->list[name].next == AML_NONE)
            name = names->list[name].parent;
        name = name == 0 ? AML_NONE : names->list[name].next;
    }
}

static bool is_asked(const struct aml_name *name, bool every) {
    static const char wanted[][5] = {"_STA", "_CRS", "_HID", "_CID", "_UID",
                                     "_ADR", "_BBN", "_SEG", "_PRT", "_S5_"};
    bool ask = every && name->kind == AML_METHOD;
    for (size_t i = 0; i < sizeof wanted / sizeof *wanted; i++)
        ask |= memcmp(name->letters, wanted[i], 4) == 0;
    return ask && (name->kind == AML_VALUE || (name->kind == AML_METHOD && name->arguments == 0));
}

static void ask_all(struct machine *machine, bool every) {
    uint32_t count = machine->names.count;
    for (uint32_t name = 0; name < count; name++) {
        const struct aml_name *this = &machine->names.list[name];
        if (!is_asked(this, every))
            continue;
        struct aml_result value;
        printf("call\t");
        show_path(&machine->names, name);
        printf(this->kind == AML_METHOD ? "\tmethod\t" : "\tvalue\t");
        if (aml_run(&machine->run, name, NULL, 0, &value)) {
            show(machine, &value, 0);
        } else {
            putchar('!');
            show_end(machine);
        }
        putchar('\n');
    }
}

/* How much stack and room one machine needs: everything that `all` asks for, without showing it, on a stack
   of its own that is filled with a pattern. */
static struct machine measured;
static ucontext_t outside, inside;
static uint32_t failed_for_room;

static void ask_silently(void) {
    struct machine *machine = &measured;
    failed_for_room = aml_start(&machine->run, machine->tables, machine->count) != AML_DONE;
    ask_status(machine);
    for (uint32_t name = 0; name < machine->names.count; name++) {
        struct aml_result value;
        if (is_asked(&machine->names.list[name], false) && !aml_run(&machine->run, name, NULL, 0, &value))
            failed_for_room += machine->run.end == AML_NO_ROOM;
    }
    swapcontext(&inside, &outside);
}

static uint32_t measure(struct aml_name *list, uint32_t names, uint8_t *room, uint32_t size) {
    enum { STACK = 1 << 20 };
    static uint8_t stack[STACK] __attribute__((aligned(16)));
    memset(stack, 0xa5, STACK);
    memset(cells, 0, sizeof cells);
    cell_count = 0;
    measured.names = (struct aml_names){.list = list, .room = names};
    measured.run = (struct aml_machine){
        .names = &measured.names,
        .registers = {read_register, write_register, wait_for, timer, NULL, spaces, sizeof spaces},
        .steps = 1000000,
        .room = room,
        .room_size = size};
    getcontext(&inside);
    inside.uc_stack.ss_sp = stack;
    inside.uc_stack.ss_size = STACK;
    inside.uc_link = &outside;
    makecontext(&inside, ask_silently, 0);
    swapcontext(&outside, &inside);
    uint32_t untouched = 0;
    while (untouched < STACK && stack[untouched] == 0xa5)
        untouched++;
    return STACK - untouched;
}

int main(int count, char **arguments) {
    static struct aml_name list[MOST_NAMES];
    static uint8_t *room;
    if (count < 3)
        return 2;
    room = malloc(ROOM);
    if (strcmp(arguments[1], "size") == 0) {
        for (int i = 2; i < count; i++) {
            if (!load(&measured, arguments[i]))
                return 2;
            uint32_t stack = measure(list, MOST_NAMES, room, ROOM);
            uint32_t names = measured.names.count, deepest = measured.run.deepest, least = 1;
            /* Names that methods make for a while need some more. */
            for (least = 1; least < 16384; least *= 2) {
                measure(list, names + 256, room, 16 * (names + 256) + least * 1024);
                if (!failed_for_room)
                    break;
            }
            printf("size\t%s\t%" PRIu32 " stack\t%" PRIu32 " deep\t%" PRIu32 " names\t%" PRIu32
                   " KiB besides 16 for each name\n",
                   strrchr(arguments[i], '/') ? strrchr(arguments[i], '/') + 1 : arguments[i], stack, deepest,
                   names, least);
            drop(&measured);
        }
        free(room);
        return 0;
    }
    int last = strcmp(arguments[1], "run") == 0 ? 3 : count;
    for (int i = 2; i < last; i++) {
        static struct machine machine;
        memset(cells, 0, sizeof cells);
        cell_count = 0;
        if (!load(&machine, arguments[i]))
            return 2;
        machine.names = (struct aml_names){.list = list, .room = MOST_NAMES};
        machine.run = (struct aml_machine){
            .names = &machine.names,
            .registers = {read_register, write_register, wait_for, timer, NULL, spaces, sizeof spaces},
            .steps = 1000000,
            .room = room,
            .room_size = ROOM};
        aml_start(&machine.run, machine.tables, machine.count);
        printf("start\t%s\t", arguments[i]);
        show_end(&machine);
        printf("\t%" PRIu32 " names\t%" PRIu32 " deep", machine.names.count, machine.run.deepest);
        for (uint32_t k = 0; k < AML_ENDS; k++)
            if (machine.run.ignored[k])
                printf("\t%" PRIu32 " %s", machine.run.ignored[k], aml_end_text((enum aml_end)k));
        putchar('\n');
        if (last == count)
            ask_status(&machine);
        uint32_t names = last == count ? machine.names.count : 0;
        for (uint32_t name = 0; name < names; name++) {
            struct aml_result value;
            if (machine.names.list[name].kind != AML_VALUE)
                continue;
            printf("name\t");
            show_path(&machine.names, name);
            putchar('\t');
            if (aml_run(&machine.run, name, NULL, 0, &value))
                show(&machine, &value, 0);
            else
                putchar('-');
            putchar('\n');
        }
        if (last == count)
            ask_all(&machine, strcmp(arguments[1], "every") == 0);
        for (int k = last; k < count; k++) {
            struct aml_result value;
            printf(" %s\t", arguments[k]);
            if (aml_run(&machine.run, aml_find(&machine.names, 0, arguments[k]), NULL, 0, &value))
                show(&machine, &value, 0);
            else
                show_end(&machine);
            putchar('\n');
        }
        drop(&machine);
    }
    free(room);
}
