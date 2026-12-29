/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "pci.h"

#include "cpu.h"
#include "physical.h"

enum : uint32_t {
    ID = 0x00,
    COMMAND = 0x04,
    CLASS = 0x08,
    HEADER = 0x0c,
    BASE_0 = 0x10,
    BUSES = 0x18, /* of a bridge */
    ROM = 0x30,
    ROM_OF_BRIDGE = 0x38,

    COMMAND_IO = 1 << 0,
    COMMAND_MEMORY = 1 << 1,

    CLASS_HOST_BRIDGE = 0x0600,
};

/* Ports */

static void select(struct pci_place place, uint32_t offset) {
    out32(0xcf8, 1u << 31 | (uint32_t)place.bus << 16 | (uint32_t)place.slot << 11 |
                     (uint32_t)place.function << 8 | (offset & 0xfc));
}

static uint32_t read_port(struct pci_place place, uint32_t offset) {
    select(place, offset);
    return in32(0xcfc);
}

static void write_port(struct pci_place place, uint32_t offset, uint32_t value) {
    select(place, offset);
    out32(0xcfc, value);
}

const struct pci_access pci_ports = {"ports", read_port, write_port};

/* Memory */

struct range {
    uint16_t segment;
    uint8_t first, last;
    volatile uint32_t *registers; /* of bus `first` */
};

static struct range ranges[8];
static unsigned range_count;

static volatile uint32_t *find_register(struct pci_place place, uint32_t offset) {
    for (unsigned i = 0; i < range_count; i++) {
        const struct range *r = &ranges[i];
        if (r->segment == place.segment && place.bus >= r->first && place.bus <= r->last)
            return r->registers + ((uint32_t)(place.bus - r->first) << 20 | (uint32_t)place.slot << 15 |
                                   (uint32_t)place.function << 12 | offset) /
                                      4;
    }
    return nullptr;
}

/* The access has to be one instruction of 32 bits, with EAX on older AMD CPUs. */
static uint32_t read_memory(struct pci_place place, uint32_t offset) {
    const volatile uint32_t *at = find_register(place, offset);
    if (!at)
        return 0xffffffff;
    uint32_t value;
    __asm__ volatile("movl %1, %0" : "=a"(value) : "m"(*at));
    return value;
}

static void write_memory(struct pci_place place, uint32_t offset, uint32_t value) {
    volatile uint32_t *at = find_register(place, offset);
    if (at)
        __asm__ volatile("movl %1, %0" : "=m"(*at) : "a"(value));
}

static const struct pci_access memory_access = {"memory", read_memory, write_memory};

const struct pci_access *pci_memory(void) { return range_count ? &memory_access : nullptr; }

bool pci_map_memory(uint16_t segment, uint64_t address, uint8_t first, uint8_t last) {
    if (range_count == sizeof ranges / sizeof *ranges || last < first)
        return false;
    uint64_t start = address + ((uint64_t)first << 20);
    uint64_t size = (uint64_t)(last - first + 1) << 20;
    if (start % (1 << 20) != 0 || !physical_can_be_device(start, size))
        return false;
    ranges[range_count++] = (struct range){segment, first, last, physical_map_device(start, size)};
    return true;
}

/* Single registers. Exactly the width that was asked for: the bytes beside it may change by being written. */

static bool find_single(uint64_t address, uint32_t bits, volatile uint8_t **memory, uint16_t *port) {
    const struct pci_place place = {.segment = (uint16_t)(address >> 32),
                                    .bus = (uint8_t)(address >> 20),
                                    .slot = address >> 15 & 31,
                                    .function = address >> 12 & 7};
    const uint32_t offset = address & 0xfff;
    if (address >> 48 || bits > 32 || offset % (bits / 8) != 0)
        return false;
    volatile uint32_t *found = find_register(place, offset & ~3u);
    *memory = found ? (volatile uint8_t *)found + offset % 4 : nullptr;
    if (found)
        return true;
    if (place.segment != 0 || offset >= 256)
        return false;
    select(place, offset);
    *port = (uint16_t)(0xcfc + offset % 4);
    return true;
}

bool pci_read_register(uint64_t address, uint32_t bits, uint64_t *value) {
    volatile uint8_t *memory;
    uint16_t port;
    if (!find_single(address, bits, &memory, &port))
        return false;
    uint32_t result = 0;
    if (!memory)
        result = bits == 8 ? in8(port) : bits == 16 ? in16(port) : in32(port);
    else if (bits == 8)
        __asm__ volatile("movb %1, %%al" : "+a"(result) : "m"(*memory));
    else if (bits == 16)
        __asm__ volatile("movw %1, %%ax" : "+a"(result) : "m"(*(volatile uint16_t *)memory));
    else
        __asm__ volatile("movl %1, %%eax" : "=a"(result) : "m"(*(volatile uint32_t *)memory));
    *value = result;
    return true;
}

bool pci_write_register(uint64_t address, uint32_t bits, uint64_t value) {
    volatile uint8_t *memory;
    uint16_t port;
    if (!find_single(address, bits, &memory, &port))
        return false;
    const uint32_t number = (uint32_t)value;
    if (!memory && bits == 8)
        out8(port, (uint8_t)number);
    else if (!memory && bits == 16)
        out16(port, (uint16_t)number);
    else if (!memory)
        out32(port, number);
    else if (bits == 8)
        __asm__ volatile("movb %%al, %0" : "=m"(*memory) : "a"(number));
    else if (bits == 16)
        __asm__ volatile("movw %%ax, %0" : "=m"(*(volatile uint16_t *)memory) : "a"(number));
    else
        __asm__ volatile("movl %%eax, %0" : "=m"(*(volatile uint32_t *)memory) : "a"(number));
    return true;
}

/* Searching */

static bool ask(const struct pci_access *access, struct pci_place place, struct pci_function *function,
                struct pci_found *found) {
    found->asked++;
    uint32_t id = access->read(place, ID);
    if ((id & 0xffff) == 0xffff)
        return false;
    *function = (struct pci_function){.place = place, .vendor = (uint16_t)id, .device = (uint16_t)(id >> 16)};
    function->class_code = access->read(place, CLASS) >> 8;
    uint32_t header = access->read(place, HEADER) >> 16;
    function->header = header & 0x7f;
    function->more_functions = header & 0x80;
    if (function->header == 1) {
        uint32_t buses = access->read(place, BUSES);
        function->primary = (uint8_t)buses;
        function->secondary = (uint8_t)(buses >> 8);
        function->subordinate = (uint8_t)(buses >> 16);
    }
    if (found->count < found->room)
        found->list[found->count] = *function;
    found->count++;
    return true;
}

static void search_bus(const struct pci_access *access, enum pci_search search, uint8_t bus,
                       struct pci_found *found, bool wanted[static 256]) {
    for (uint8_t slot = 0; slot < 32; slot++)
        for (uint8_t number = 0; number < 8; number++) {
            struct pci_place place = {0, bus, slot, number};
            struct pci_function function;
            bool there = ask(access, place, &function, found);
            if (there && function.header == 1)
                wanted[function.secondary] = true;
            if (search != PCI_EVERY_PLACE && number == 0 && !(there && function.more_functions))
                break;
        }
}

static bool roots[256];

void pci_add_root(uint8_t bus) { roots[bus] = true; }

void pci_search(const struct pci_access *access, enum pci_search search, struct pci_found *found) {
    found->count = found->asked = 0;
    bool done[256] = {}, wanted[256] = {};
    wanted[0] = search != PCI_ROOTS;
    for (unsigned bus = 0; search == PCI_ROOTS && bus < 256; bus++)
        wanted[bus] = roots[bus];
    const bool along_bridges = search == PCI_BRIDGES || search == PCI_ROOTS;
    /* A bus is looked at once, however many bridges say that it is behind them, so there is an end. */
    for (bool again = true; again;) {
        again = false;
        for (unsigned bus = 0; bus < 256; bus++) {
            if (done[bus] || (along_bridges && !wanted[bus]))
                continue;
            done[bus] = again = true;
            search_bus(access, search, (uint8_t)bus, found, wanted);
        }
    }
}

/* Base addresses */

/* The bits that stayed 0 are below the size, which is a power of two. */
static uint32_t size_from(uint32_t answer) { return ~answer + 1; }

enum pci_sizes pci_read_bases(const struct pci_access *access, const struct pci_function *function,
                              struct pci_base bases[static PCI_BASES]) {
    for (int i = 0; i < PCI_BASES; i++)
        bases[i] = (struct pci_base){};
    if (function->header > 1)
        return PCI_SIZES_LEFT_ALONE;
    struct pci_place place = function->place;
    const unsigned count = function->header == 0 ? 6 : 2;
    const uint32_t rom_offset = function->header == 0 ? ROM : ROM_OF_BRIDGE;
    const bool leave_alone = function->class_code >> 8 == CLASS_HOST_BRIDGE;

    /* The upper half is the status, where writing 0 changes nothing. */
    const uint32_t command = access->read(place, COMMAND) & 0xffff;
    if (!leave_alone)
        access->write(place, COMMAND, command & ~(COMMAND_IO | COMMAND_MEMORY));

    uint32_t old[6] = {};
    for (unsigned i = 0; i < count; i++)
        old[i] = access->read(place, BASE_0 + 4 * i);
    const uint32_t old_rom = access->read(place, rom_offset);

    /* Both halves of an address with 64 bits have to be written before one is read, so all are written. Bit 0
       of the ROM would switch it on. */
    uint32_t answer[6] = {}, answer_rom = 0;
    if (!leave_alone) {
        for (unsigned i = 0; i < count; i++)
            access->write(place, BASE_0 + 4 * i, 0xffffffff);
        access->write(place, rom_offset, 0xfffff800);
        for (unsigned i = 0; i < count; i++)
            answer[i] = access->read(place, BASE_0 + 4 * i);
        answer_rom = access->read(place, rom_offset);
        for (unsigned i = 0; i < count; i++)
            access->write(place, BASE_0 + 4 * i, old[i]);
        access->write(place, rom_offset, old_rom);
    }

    for (unsigned i = 0; i < count; i++) {
        struct pci_base *base = &bases[i];
        if (answer[i] == 0 && old[i] == 0)
            continue;
        if (old[i] & 1) {
            base->kind = PCI_IO;
            base->address = old[i] & 0xfffffffc;
            /* A device may leave the upper half at 0: there are only 65536 ports. */
            base->size = answer[i] ? size_from(answer[i] & 0xfffffffc) & 0xffff : 0;
            continue;
        }
        base->prefetchable = old[i] & 8;
        base->address = old[i] & 0xfffffff0;
        if ((old[i] & 6) != 4 || i + 1 == count) {
            base->kind = PCI_MEMORY_32;
            base->size = size_from(answer[i] & 0xfffffff0);
            continue;
        }
        const uint64_t both = (uint64_t)answer[i + 1] << 32 | (answer[i] & 0xfffffff0);
        i++;
        base->kind = PCI_MEMORY_64;
        base->address |= (uint64_t)old[i] << 32;
        base->size = both ? ~both + 1 : 0;
    }
    if (answer_rom & 0xfffff800)
        bases[6] =
            (struct pci_base){PCI_ROM, false, old_rom & 0xfffff800, size_from(answer_rom & 0xfffff800)};

    if (leave_alone)
        return PCI_SIZES_LEFT_ALONE;
    access->write(place, COMMAND, command);
    bool put_back =
        (access->read(place, COMMAND) & 0xffff) == command && access->read(place, rom_offset) == old_rom;
    for (unsigned i = 0; i < count; i++)
        put_back = put_back && access->read(place, BASE_0 + 4 * i) == old[i];
    return put_back ? PCI_SIZES_READ : PCI_SIZES_NOT_PUT_BACK;
}
