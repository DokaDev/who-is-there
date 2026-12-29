/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "names.h"

#include "firmware.h"
#include "order.h"
#include "pci.h"
#include "print.h"

enum { MOST_NAMES = 4096, FEW_NAMES = 100, MOST_ROOTS = 32, DEEPEST = 32 };

static struct aml_name list[MOST_NAMES];
static struct aml_names names = {.list = list, .room = MOST_NAMES};

bool names_read(void) {
    uint32_t count;
    const struct acpi_table *tables = firmware_aml(&count);
    names.room = order_has("few-names") ? FEW_NAMES : MOST_NAMES;
    return aml_read(tables, count, &names, firmware_remarks());
}

const struct aml_names *names_get(void) { return &names; }

static void print_path(uint32_t name) {
    uint32_t way[DEEPEST];
    int depth = 0;
    for (; list[name].parent != AML_NONE && depth < DEEPEST; name = list[name].parent)
        way[depth++] = name;
    print("\\");
    while (depth--)
        print("%.*s%s", 4, (const char *)list[way[depth]].letters, depth ? "." : "");
}

/* A name like PNP0A08 in the 32 bits that AML has for it: three letters of 5 bits and four digits, with the
   bytes the other way round. */
static void unpack(uint32_t number, char text[static 8]) {
    const uint32_t n = __builtin_bswap32(number);
    for (int i = 0; i < 3; i++)
        text[i] = (char)('@' + (n >> (26 - 5 * i) & 0x1f));
    for (int i = 0; i < 4; i++)
        text[3 + i] = "0123456789ABCDEF"[n >> (12 - 4 * i) & 0xf];
    text[7] = 0;
}

/* What a device says it is. False if it says nothing, or only when AML is run. */
static bool read_identity(uint32_t device, const char *letters, char text[static 16]) {
    struct aml_constant value;
    const enum aml_known known = aml_constant(&names, aml_find_below(&names, device, letters), &value);
    if (known != AML_CONSTANT && known != AML_RETURNS)
        return false;
    if (value.type == AML_NUMBER) {
        unpack((uint32_t)value.number, text);
        return true;
    }
    if (value.type != AML_STRING)
        return false;
    uint32_t i = 0;
    for (; i < 15 && i < value.length && value.bytes[i]; i++)
        text[i] = (char)value.bytes[i];
    text[i] = 0;
    return true;
}

void names_add_roots(void) {
    struct acpi_root found[MOST_ROOTS];
    struct acpi_roots roots = {.list = found, .room = MOST_ROOTS};
    aml_read_roots(&names, &roots);
    if (roots.count > roots.room)
        panic("%u roots of PCI, room for %u", roots.count, roots.room);
    for (uint32_t i = 0; i < roots.count; i++) {
        const struct acpi_root *root = &found[i];
        print("root path=");
        print_path(root->name);
        print(" segment=%u buses=%u-%u%s\n", root->segment, root->first_bus, root->last_bus,
              root->from == AML_HAS_TO_RUN ? " has to be run" : "");
        if (root->from != AML_HAS_TO_RUN && root->segment == 0)
            pci_add_root(root->first_bus);
    }
}

void names_print_devices(void) {
    for (uint32_t i = 0; i < names.count; i++) {
        char text[16];
        if (list[i].kind != AML_DEVICE || !read_identity(i, "_HID", text))
            continue;
        print("named path=");
        print_path(i);
        print(" hid=%s%s\n", text, list[i].conditional ? " conditional=1" : "");
    }
}
