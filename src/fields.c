/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Bits of registers and of buffers. */

#include "machine.h"

/* 0: it does not matter, so bytes. */
static uint32_t width_of(const struct aml_name *field) {
    static const uint8_t widths[] = {8, 8, 16, 32, 64, 8};
    uint32_t access = field->kind == AML_BUFFER_FIELD ? 1 : field->flags & 15u;
    return access < sizeof widths ? widths[access] : 0;
}

static uint64_t ones(uint32_t bits) { return bits >= 64 ? UINT64_MAX : ((uint64_t)1 << bits) - 1; }

/* A constant or what a method returns, below `place`. 0 if there is none. */
static bool number_below(struct run *run, uint32_t place, const char *letters, uint64_t *number) {
    uint32_t name = aml_find_below(run->names, place, letters), count = top(run);
    *number = 0;
    if (name == AML_NONE)
        return true;
    if (!run_push_name(run, name) || !run_to_number(run, count, false))
        return false;
    *number = root(run, count)->number;
    drop_to(run, count);
    return true;
}

/* What a device says about itself now: a constant, or what the method returns. */
bool run_says(struct run *run, uint32_t device, const char *letters, const char *id, bool *yes) {
    uint32_t name = aml_find_below(run->names, device, letters), count = top(run);
    *yes = false;
    if (name == AML_NONE)
        return true;
    if (!run_push_name(run, name))
        return false;
    struct value value = *root(run, count);
    bool list = value.kind == VALUE_PACKAGE;
    for (uint32_t i = 0; !*yes && i < (list ? size_of(run, count) : 1); i++) {
        if (list)
            value = values_element(run->values, root(run, count), i);
        struct aml_constant constant = {.type = AML_NUMBER, .number = value.number};
        if (value.kind == VALUE_STRING) {
            constant.type = AML_STRING;
            constant.bytes = values_bytes(run->values, &value);
            constant.length = values_size(run->values, &value);
        } else if (value.kind != VALUE_NUMBER) {
            continue;
        }
        *yes = names_is_id(&constant, id);
    }
    drop_to(run, count);
    return true;
}

static bool is_root_of_pci(struct run *run, uint32_t device, bool *yes) {
    static const char letters[][5] = {"_HID", "_CID"}, ids[][8] = {"PNP0A03", "PNP0A08"};
    *yes = false;
    for (uint32_t i = 0; i < 4 && !*yes; i++)
        if (!run_says(run, device, letters[i / 2], ids[i % 2], yes))
            return false;
    return true;
}

/* Where the registers of a device begin: its _ADR, and the bus of the root above it. A device behind a bridge
   has its bus in the bridge. */
static bool pci_address(struct run *run, uint32_t place, uint64_t *address) {
    uint32_t way[16], count = 0;
    while (place != AML_NONE && run->names->list[place].kind != AML_DEVICE)
        place = run->names->list[place].parent;
    for (; place != AML_NONE; place = run->names->list[place].parent) {
        bool found;
        if (!is_root_of_pci(run, place, &found))
            return false;
        if (found)
            break;
        if (run->names->list[place].kind != AML_DEVICE || run->names->list[place].parent == 0)
            continue;
        if (count == 16)
            return stop(run, AML_TOO_DEEP);
        way[count++] = place;
    }
    uint64_t segment = 0, bus = 0, function = 0;
    if (place != AML_NONE &&
        (!number_below(run, place, "_SEG", &segment) || !number_below(run, place, "_BBN", &bus)))
        return false;
    while (count--) {
        if (!number_below(run, way[count], "_ADR", &function))
            return false;
        *address = (segment & 0xffff) << 32 | (bus & 0xff) << 20 | (function >> 16 & 31) << 15 |
                   (function & 7) << 12;
        if (count == 0)
            return true;
        const struct aml_registers *registers = &run->machine->registers;
        uint64_t type, below;
        if (!registers->read(registers->context, AML_PCI, *address | 0x0e, 8, &type) ||
            !registers->read(registers->context, AML_PCI, *address | 0x19, 8, &below))
            return stop(run, AML_NO_REGISTER);
        if ((type & 0x7f) == 1 || (type & 0x7f) == 2)
            bus = below;
    }
    *address = (segment & 0xffff) << 32 | (bus & 0xff) << 20;
    return true;
}

/* One access to a region, or to the two registers of an index field. It costs a step: 4 bytes in a table are
   enough for a field of 2^28 bits. */
static bool access(struct run *run, uint32_t name, uint64_t offset, uint32_t width, uint64_t *value,
                   bool write) {
    const struct aml_name *field = &run->names->list[name];
    if (!spend(run))
        return false;
    if (field->kind == AML_INDEX_FIELD) {
        uint32_t count = top(run);
        if (!push_number(run, offset) || !run_write_field(run, field->target, count))
            return false;
        drop_to(run, count);
        if (write) {
            if (!push_number(run, *value) || !run_write_field(run, field->second, count))
                return false;
        } else {
            if (!run_read_field(run, field->second) || !run_to_number(run, count, false))
                return false;
            *value = root(run, count)->number;
        }
        drop_to(run, count);
        return true;
    }
    const struct aml_name *region = &run->names->list[field->target];
    /* These take and give whole buffers, or pins instead of bytes. */
    if (region->kind == AML_REGION && region->flags >= AML_SMBUS && region->flags <= AML_MESSAGES &&
        region->flags != AML_CMOS && region->flags != AML_BAR)
        return stop(run, AML_UNKNOWN);
    if (region->kind != AML_REGION || root(run, field->target)->kind != VALUE_NUMBER)
        return stop(run, AML_NO_VALUE);
    if (offset + width / 8 > region->bits)
        return stop(run, AML_WRONG);
    uint64_t address = root(run, field->target)->number + offset, device = 0;
    uint8_t space = region->flags;
    if (space == AML_PCI && !pci_address(run, region->parent, &device))
        return false;
    const struct aml_registers *registers = &run->machine->registers;
    bool done = write ? registers->write(registers->context, space, device + address, width, *value)
                      : registers->read(registers->context, space, device + address, width, value);
    return done || stop(run, AML_NO_REGISTER);
}

/* The bank register gets its value before the field is used. */
static bool choose_bank(struct run *run, uint32_t name) {
    const struct aml_name *field = &run->names->list[name];
    if (field->kind != AML_BANK_FIELD)
        return true;
    struct aml_code code = {.bytes = run->names->tables[field->table].bytes,
                            .at = field->at,
                            .end = field->end,
                            .table = field->table,
                            .scope = field->parent};
    uint32_t count = top(run);
    if (!run_term(run, &code) || !run_write_field(run, field->second, count))
        return false;
    drop_to(run, count);
    return true;
}

/* False if there are no registers or no buffer behind it. */
static bool has_place(struct run *run, uint32_t name) {
    const struct aml_name *field = &run->names->list[name];
    bool there =
        field->kind == AML_BUFFER_FIELD ? root(run, name)->kind == VALUE_BUFFER : field->target != AML_NONE;
    if ((field->kind == AML_INDEX_FIELD || field->kind == AML_BANK_FIELD) && field->second == AML_NONE)
        there = false;
    return there || stop(run, AML_NO_VALUE);
}

/* Every round of the loops is an access that costs a step, or takes 8 bits of a buffer. */
bool run_read_field(struct run *run, uint32_t name) {
    const struct aml_name *field = &run->names->list[name];
    uint32_t width = width_of(field);
    uint64_t bits = field->bits, first = field->first_bit;
    uint32_t at = top(run), whole = run->mask == UINT64_MAX ? 64 : 32;
    if (!has_place(run, name))
        return false;
    if (width == 0)
        return stop(run, AML_UNKNOWN);
    if (!enter(run) || !choose_bank(run, name) || !push_object(run, VALUE_BUFFER, (bits + 7) / 8))
        return false;
    for (uint64_t bit = first / width * width; bit < first + bits; bit += width) {
        uint64_t value = 0;
        if (field->kind == AML_BUFFER_FIELD)
            value = bytes_of(run, name)[bit / 8];
        else if (!access(run, name, bit / 8, width, &value, false))
            return false;
        for (uint32_t i = 0; i < width; i++)
            if (bit + i >= first && bit + i < first + bits && value >> i & 1)
                bytes_of(run, at)[(bit + i - first) / 8] |= (uint8_t)(1u << (bit + i - first) % 8);
    }
    run->depth--;
    bool buffer = bits > whole || (field->kind == AML_BUFFER_FIELD && field->flags);
    return buffer || run_to_number(run, at, false);
}

bool run_write_field(struct run *run, uint32_t name, uint32_t from) {
    const struct aml_name *field = &run->names->list[name];
    uint32_t width = width_of(field);
    uint64_t bits = field->bits, first = field->first_bit;
    uint32_t rule = field->flags >> 5 & 3, count = top(run);
    if (field->kind < AML_FIELD || field->kind > AML_BUFFER_FIELD)
        return stop(run, AML_WRONG);
    if (!has_place(run, name))
        return false;
    if (width == 0)
        return stop(run, AML_UNKNOWN);
    if (!enter(run) || !choose_bank(run, name) || !push(run, *root(run, from)))
        return false;
    /* A string gives its letters, without the 0 at the end: what is missing is 0 anyway. */
    if (root(run, count)->kind != VALUE_STRING && !run_to_buffer(run, count))
        return false;
    for (uint64_t bit = first / width * width; bit < first + bits; bit += width) {
        uint64_t mask = 0, value = 0;
        for (uint32_t i = 0; i < width; i++) {
            if (bit + i < first || bit + i >= first + bits)
                continue;
            uint64_t k = bit + i - first;
            mask |= (uint64_t)1 << i;
            if (k / 8 < size_of(run, count) && bytes_of(run, count)[k / 8] >> k % 8 & 1)
                value |= (uint64_t)1 << i;
        }
        if (field->kind == AML_BUFFER_FIELD) {
            uint8_t *byte = &bytes_of(run, name)[bit / 8];
            *byte = (uint8_t)((*byte & ~mask) | value);
            continue;
        }
        if (mask != ones(width)) {
            uint64_t old = rule == 1 ? UINT64_MAX : 0;
            if (rule == 0 && !access(run, name, bit / 8, width, &old, false))
                return false;
            value |= old & ones(width) & ~mask;
        }
        if (!access(run, name, bit / 8, width, &value, true))
            return false;
    }
    run->depth--;
    drop_to(run, count);
    return true;
}
