/* SPDX-License-Identifier: GPL-2.0-or-later */
/* What the library says about the AML of a machine, for the scripts that compare it with acpiexec:
     aml off MACHINE...    the value for switching off, each way to find it
     aml names MACHINE...  every name that the tables declare
     aml devices MACHINE...  for the devices, what of it can be read, and the roots of PCI
   Each MACHINE is its DSDT, then its SSDTs, with commas between the files. */

#define _POSIX_C_SOURCE 200809L
#include "../src/aml.h"
#include "fake.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MOST_TABLES 256
#define MOST_NAMES (1u << 18)
#define MOST_REMARKS 4096

struct machine {
    const char *text; /* the argument */
    char *files[MOST_TABLES];
    struct acpi_table tables[MOST_TABLES];
    uint32_t count;
    struct aml_names names;
    struct acpi_remarks remarks;
};

static bool load(struct machine *machine) {
    char *left = strdup(machine->text);
    machine->count = 0;
    for (char *name = strtok(left, ","); name; name = strtok(NULL, ",")) {
        struct file file;
        if (machine->count == MOST_TABLES || !file_read(&file, name) || file.size < 36 ||
            get32_at(file.bytes + 4) > file.size || get32_at(file.bytes + 4) < 36) {
            fprintf(stderr, "aml: cannot use %s\n", name);
            return false;
        }
        /* Only as many bytes as the table has, so that the sanitizer sees its end. */
        uint32_t length = get32_at(file.bytes + 4);
        uint8_t *bytes = malloc(length);
        if (!bytes)
            abort();
        memcpy(bytes, file.bytes, length);
        free(file.bytes);
        machine->files[machine->count] = strdup(name);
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
    while (machine->count > 0) {
        free((void *)(uintptr_t)machine->tables[--machine->count].bytes);
        free(machine->files[machine->count]);
    }
}

static const char *file_at(const struct machine *machine, uint64_t address) {
    for (uint32_t i = 0; i < machine->count; i++)
        if (machine->tables[i].address == address)
            return machine->files[i];
    return "no file";
}

static void show_off(struct machine *machine) {
    static const char *const ways[] = {"letters", "bytes", "names"};
    bool room = aml_read(machine->tables, machine->count, &machine->names, &machine->remarks);
    for (int way = 0; way < 3; way++) {
        struct acpi_off off;
        bool found = way == 0   ? acpi_off_by_letters(machine->tables, machine->count, &off)
                     : way == 1 ? acpi_off_by_bytes(machine->tables, machine->count, &off)
                                : room && acpi_off_by_names(&machine->names, &off);
        printf("%s\t%s\t", machine->text, ways[way]);
        if (found)
            printf("%u %u\t%s\t%" PRIu32 "\n", off.pm1a, off.pm1b, file_at(machine, off.table), off.offset);
        else
            puts("nothing");
    }
}

static void show_path(const struct aml_names *names, uint32_t name) {
    if (name == 0) {
        putchar('\\');
        return;
    }
    const struct aml_name *this = &names->list[name];
    show_path(names, this->parent);
    printf(this->parent ? ".%.4s" : "%.4s", (const char *)this->letters);
}

static void show_bytes(const uint8_t *bytes, uint64_t length) {
    for (uint64_t i = 0; i < length; i++)
        printf("%02x", bytes[i]);
}

static void show_name(const struct machine *machine, uint32_t name) {
    static const char *const kinds[AML_KINDS] = {
        [AML_SCOPE] = "Scope",          [AML_DEVICE] = "Device",
        [AML_PROCESSOR] = "Processor",  [AML_POWER] = "Power",
        [AML_THERMAL] = "Thermal",      [AML_METHOD] = "Method",
        [AML_VALUE] = "Value",          [AML_REGION] = "Region",
        [AML_FIELD] = "RegionField",    [AML_INDEX_FIELD] = "IndexField",
        [AML_BANK_FIELD] = "BankField", [AML_BUFFER_FIELD] = "BufferField",
        [AML_MUTEX] = "Mutex",          [AML_EVENT] = "Event",
        [AML_ALIAS] = "Alias"};
    const struct aml_names *names = &machine->names;
    const struct aml_name *this = &names->list[name];
    show_path(names, name);
    printf("\t%s\t%s\t", this->conditional ? "if" : "-", kinds[this->kind]);
    struct aml_constant value;
    switch (this->kind) {
    case AML_METHOD:
        printf("%u %" PRIu32, this->arguments, this->end - this->at);
        break;
    case AML_FIELD:
    case AML_BANK_FIELD:
        printf("%.4s ", (const char *)names->list[this->target].letters);
        if (this->kind == AML_BANK_FIELD)
            printf("%.4s ", (const char *)names->list[this->second].letters);
        printf("%" PRIu32 " %" PRIu32, this->first_bit, this->bits);
        break;
    case AML_INDEX_FIELD:
        printf("%.4s %.4s %" PRIu32 " %" PRIu32, (const char *)names->list[this->target].letters,
               (const char *)names->list[this->second].letters, this->first_bit, this->bits);
        break;
    case AML_BUFFER_FIELD:
        if (this->bits)
            printf("%" PRIu32, this->bits);
        else
            printf("?");
        break;
    case AML_ALIAS:
        printf("%.4s", (const char *)names->list[this->target].letters);
        break;
    case AML_VALUE:
        if (aml_constant(names, name, &value) != AML_CONSTANT) {
            printf("?");
            break;
        }
        switch (value.type) {
        case AML_NUMBER:
            printf("Integer %016" PRIx64, value.number);
            break;
        case AML_STRING:
            printf("String ");
            show_bytes(value.bytes, value.length);
            break;
        case AML_BUFFER:
            printf("Buffer %" PRIu64, value.number > value.length ? value.number : value.length);
            break;
        case AML_PACKAGE:
            printf("Package %" PRIu64, value.number);
        }
        break;
    default:
        break;
    }
    putchar('\n');
}

static void show_names(struct machine *machine) {
    bool room = aml_read(machine->tables, machine->count, &machine->names, &machine->remarks);
    printf("machine\t%s\t%s\t%" PRIu32 "\n", machine->text, room ? "whole" : "no room", machine->names.count);
    for (uint32_t i = 0; i < machine->remarks.count && i < machine->remarks.room; i++) {
        const struct acpi_remark *remark = &machine->remarks.list[i];
        printf("remark\t%s\t%s\t%" PRIu32 "\n", acpi_problem_text(remark->problem),
               file_at(machine, remark->address), remark->offset);
    }
    for (uint32_t name = 1; name < machine->names.count; name++)
        show_name(machine, name);
}

static void show_devices(struct machine *machine) {
    static const char *const known[] = {"none", "constant", "returns", "run"};
    static const char *const letters[] = {"_HID", "_CID", "_UID", "_ADR", "_CRS", "_STA", "_PRT", "_INI"};
    const struct aml_names *names = &machine->names;
    bool room = aml_read(machine->tables, machine->count, &machine->names, &machine->remarks);
    printf("machine\t%s\t%s\n", machine->text, room ? "whole" : "no room");
    for (uint32_t name = 1; name < names->count; name++) {
        if (names->list[name].kind != AML_DEVICE)
            continue;
        printf("device\t");
        show_path(names, name);
        printf("\t%s", names->list[name].conditional ? "if" : "-");
        for (size_t i = 0; i < sizeof letters / sizeof *letters; i++) {
            struct aml_constant value;
            uint32_t below = aml_find_below(names, name, letters[i]);
            /* What is below an If in a device that is always there: whether it counts has to be run. */
            bool maybe =
                below != AML_NONE && names->list[below].conditional && !names->list[name].conditional;
            printf("\t%s", known[maybe ? AML_HAS_TO_RUN : aml_constant(names, below, &value)]);
        }
        putchar('\n');
    }
    struct acpi_root list[256];
    struct acpi_roots roots = {.list = list, .room = 256};
    aml_read_roots(names, &roots);
    for (uint32_t i = 0; i < roots.count && i < roots.room; i++) {
        printf("root\t");
        show_path(names, list[i].name);
        printf("\t%s\t%u\t%u\t%u\n", known[list[i].from], list[i].segment, list[i].first_bus,
               list[i].last_bus);
    }
}

int main(int count, char **words) {
    static struct machine machine;
    machine.names.list = malloc(MOST_NAMES * sizeof *machine.names.list);
    machine.names.room = MOST_NAMES;
    machine.remarks.list = malloc(MOST_REMARKS * sizeof *machine.remarks.list);
    machine.remarks.room = MOST_REMARKS;
    void (*show)(struct machine *) = count > 1 && !strcmp(words[1], "off")       ? show_off
                                     : count > 1 && !strcmp(words[1], "names")   ? show_names
                                     : count > 1 && !strcmp(words[1], "devices") ? show_devices
                                                                                 : NULL;
    if (!show || !machine.names.list || !machine.remarks.list) {
        fprintf(stderr, "usage: aml off|names|devices MACHINE...\n");
        return 1;
    }
    for (int i = 2; i < count; i++) {
        machine.text = words[i];
        machine.remarks.count = 0;
        if (!load(&machine))
            return 1;
        show(&machine);
        drop(&machine);
    }
    free(machine.names.list);
    free(machine.remarks.list);
    return 0;
}
