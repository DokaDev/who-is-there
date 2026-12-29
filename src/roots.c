/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Devices by what they say that they are, and the roots of PCI among them. */

#include "code.h"

/* "PNP0A03" as the number that EisaId() makes of it: three letters of 5 bits and four hexadecimal digits, the
   first byte in the lowest bits. */
static uint32_t eisa_id(const char *id) {
    uint32_t value = 0;
    for (int i = 0; i < 3; i++)
        value = value << 5 | (id[i] & 0x1f);
    for (int i = 3; i < 7; i++)
        value = value << 4 | (uint32_t)(id[i] <= '9' ? id[i] - '0' : id[i] - 'A' + 10);
    return value >> 24 | (value >> 8 & 0xff00) | (value << 8 & 0xff0000) | value << 24;
}

bool names_is_id(const struct aml_constant *value, const char *id) {
    uint32_t length = 0;
    while (id[length])
        length++;
    if (value->type == AML_NUMBER)
        return length == 7 && value->number == eisa_id(id);
    if (value->type != AML_STRING || value->length != length)
        return false;
    for (uint32_t i = 0; i < length; i++)
        if (value->bytes[i] != (uint8_t)id[i])
            return false;
    return true;
}

/* Whether one of the names in a device says so. */
static enum aml_known says(const struct aml_names *names, uint32_t device, const char *letters,
                           const char *id) {
    struct aml_constant value;
    bool counts, found = false;
    uint32_t name = aml_find_below(names, device, letters);
    enum aml_known known = names_constant(names, name, &value, &counts);
    if (known != AML_CONSTANT && known != AML_RETURNS)
        return AML_NOT_THERE;
    if (value.type != AML_PACKAGE) {
        found = names_is_id(&value, id);
    } else {
        /* A list of them. Every round goes on by at least one byte. */
        struct aml_code code = {.bytes = value.bytes, .end = value.length, .scope = names->list[name].parent};
        struct aml_constant element;
        while (!found && code_constant(names, &code, &element))
            found = names_is_id(&element, id);
    }
    return !found ? AML_NOT_THERE : counts ? AML_CONSTANT : AML_HAS_TO_RUN;
}

enum aml_known aml_has_id(const struct aml_names *names, uint32_t device, const char *id) {
    enum aml_known hid = says(names, device, "_HID", id), cid = says(names, device, "_CID", id);
    return hid == AML_CONSTANT || cid == AML_NOT_THERE ? hid : cid;
}

/* Resources: a small one has its length in the lower 3 bits of its first byte, a large one in the next two
   bytes. Every round goes on by at least one byte. */
bool aml_find_buses(const uint8_t *resources, uint32_t length, uint8_t *first, uint8_t *last) {
    enum { WORD = 0x88, DWORD = 0x87, QWORD = 0x8a, BUS = 2 };
    uint32_t at = 0;
    while (at < length) {
        uint8_t tag = resources[at];
        uint32_t head = tag & 0x80 ? 3 : 1;
        if (length - at < head)
            return false;
        uint32_t size = tag & 0x80 ? get16(resources + at + 1) : tag & 7u;
        if (length - at - head < size)
            return false;
        /* The type, two bytes of flags, then granularity, lowest and highest in the width of the tag. */
        const uint8_t *body = resources + at + head;
        uint32_t width = tag == WORD ? 2 : tag == DWORD ? 4 : tag == QWORD ? 8 : 0;
        if (width && size >= 3 + 5 * width && body[0] == BUS) {
            uint32_t low = get16(body + 3 + width), high = get16(body + 3 + 2 * width);
            if (low <= high && high <= UINT8_MAX) {
                *first = (uint8_t)low;
                *last = (uint8_t)high;
                return true;
            }
        }
        at += head + size;
    }
    return false;
}

void aml_read_roots(const struct aml_names *names, struct acpi_roots *roots) {
    for (uint32_t i = 0; i < names->count; i++) {
        if (names->list[i].kind != AML_DEVICE || names->list[i].conditional)
            continue;
        enum aml_known pci = aml_has_id(names, i, "PNP0A03"), express = aml_has_id(names, i, "PNP0A08");
        if (pci == AML_NOT_THERE && express == AML_NOT_THERE)
            continue;
        bool certain = pci == AML_CONSTANT || express == AML_CONSTANT;
        struct acpi_root root = {
            .name = i, .last_bus = UINT8_MAX, .from = certain ? AML_CONSTANT : AML_HAS_TO_RUN};
        struct aml_constant value;
        /* Without _SEG the segment is 0, without _BBN and buses in _CRS the first bus is 0. */
        enum aml_known known = aml_constant(names, aml_find_below(names, i, "_SEG"), &value);
        if (known == AML_HAS_TO_RUN)
            root.from = AML_HAS_TO_RUN;
        else if (known != AML_NOT_THERE && value.type == AML_NUMBER)
            root.segment = (uint16_t)value.number;
        known = aml_constant(names, aml_find_below(names, i, "_BBN"), &value);
        if (known == AML_HAS_TO_RUN)
            root.from = AML_HAS_TO_RUN;
        else if (known != AML_NOT_THERE && value.type == AML_NUMBER)
            root.first_bus = (uint8_t)value.number;
        known = aml_constant(names, aml_find_below(names, i, "_CRS"), &value);
        if (known == AML_HAS_TO_RUN)
            root.from = AML_HAS_TO_RUN;
        else if (known != AML_NOT_THERE && value.type == AML_BUFFER)
            aml_find_buses(value.bytes, value.length, &root.first_bus, &root.last_bus);
        if (roots->count < roots->room)
            roots->list[roots->count] = root;
        roots->count++;
    }
}
