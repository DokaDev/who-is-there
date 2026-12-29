/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "running.h"

#include "clock.h"
#include "cpu.h"
#include "firmware.h"
#include "names.h"
#include "order.h"
#include "pci.h"
#include "physical.h"
#include "print.h"
#include "run.h"

enum {
    MOST_PAGES = 64,
    MOST_ASKED = 64,
    MOST_IDS = 8,
    ROOM = 192 * 1024,
    FEW_VALUES = 80 * 1024,
    PRESENT = 1,
    FUNCTIONING = 8
};

/* What the code asks for, so that one can see what it does to the machine. */
static struct {
    uint64_t address;
    uint32_t bits, reads, writes;
    uint8_t space;
} asked[MOST_ASKED];
static uint32_t asked_count, reads[AML_PCI + 1], writes[AML_PCI + 1];

static void note(uint8_t space, uint64_t address, uint32_t bits, bool write) {
    if (space > AML_PCI)
        return;
    (write ? writes : reads)[space]++;
    uint32_t i = 0;
    while (i < asked_count &&
           (asked[i].space != space || asked[i].address != address || asked[i].bits != bits))
        i++;
    if (i == MOST_ASKED)
        return;
    if (i == asked_count) {
        asked[i].space = space;
        asked[i].address = address;
        asked[i].bits = bits;
        asked_count++;
    }
    (*(write ? &asked[i].writes : &asked[i].reads))++;
}

/* Registers in memory. A page stays mapped, since the same ones are asked for again and again. */
static struct {
    uint64_t address;
    volatile uint8_t *mapped;
} pages[MOST_PAGES];
static uint32_t page_count;

/* Nothing below 1 MiB: the memory map has no kind that says that a device is there. */
static volatile uint8_t *find_memory(uint64_t address, uint32_t bytes) {
    const uint64_t inside = address % 4096, page = address - inside;
    if (address < 0x100000 || inside + bytes > 4096)
        return nullptr;
    for (uint32_t i = 0; i < page_count; i++)
        if (pages[i].address == page)
            return pages[i].mapped + inside;
    if (page_count == MOST_PAGES || !physical_can_be_device(page, 4096))
        return nullptr;
    pages[page_count].address = page;
    pages[page_count].mapped = physical_map_device(page, 4096);
    return pages[page_count++].mapped + inside;
}

static bool read_register(void *, uint8_t space, uint64_t address, uint32_t bits, uint64_t *value) {
    note(space, address, bits, false);
    if (space == AML_PCI)
        return pci_read_register(address, bits, value);
    if (space == AML_PORTS && address <= UINT16_MAX && bits <= 32) {
        const uint16_t port = (uint16_t)address;
        *value = bits == 8 ? in8(port) : bits == 16 ? in16(port) : in32(port);
        return true;
    }
    volatile uint8_t *at = space == AML_MEMORY ? find_memory(address, bits / 8) : nullptr;
    if (!at)
        return false;
    *value = bits == 8    ? *at
             : bits == 16 ? *(volatile uint16_t *)at
             : bits == 32 ? *(volatile uint32_t *)at
                          : *(volatile uint64_t *)at;
    return true;
}

static bool write_register(void *, uint8_t space, uint64_t address, uint32_t bits, uint64_t value) {
    note(space, address, bits, true);
    if (space == AML_PCI)
        return pci_write_register(address, bits, value);
    if (space == AML_PORTS && address <= UINT16_MAX && bits <= 32) {
        const uint16_t port = (uint16_t)address;
        if (bits == 8)
            out8(port, (uint8_t)value);
        else if (bits == 16)
            out16(port, (uint16_t)value);
        else
            out32(port, (uint32_t)value);
        return true;
    }
    volatile uint8_t *at = space == AML_MEMORY ? find_memory(address, bits / 8) : nullptr;
    if (!at)
        return false;
    if (bits == 8)
        *at = (uint8_t)value;
    else if (bits == 16)
        *(volatile uint16_t *)at = (uint16_t)value;
    else if (bits == 32)
        *(volatile uint32_t *)at = (uint32_t)value;
    else
        *(volatile uint64_t *)at = value;
    return true;
}

static uint32_t waits;

static void wait(void *, uint64_t microseconds, bool) {
    waits++;
    clock_wait(microseconds);
}

static uint64_t timer(void *) { return clock_microseconds(read_tsc()) * 10; }

/* How much of the stack and of the room was used: both are painted before, and what has another color
   afterwards was written to. */
enum : uint64_t { PAINT = 0xa5a5a5a5a5a5a5a5 };
extern uint64_t stack_bottom[];
alignas(8) static uint64_t room[ROOM / 8];
static const volatile uint64_t *painted_to;

[[gnu::noinline]] static void paint(void) {
    /* Some bytes below the frame of this function are in use. */
    painted_to = (const uint64_t *)__builtin_frame_address(0) - 32;
    for (volatile uint64_t *at = stack_bottom; at < painted_to; at++)
        *at = PAINT;
    for (uint32_t i = 0; i < ROOM / 8; i++)
        room[i] = PAINT;
}

static uint32_t stack_used(void) {
    const volatile uint64_t *at = stack_bottom;
    while (at < painted_to && *at == PAINT)
        at++;
    return (uint32_t)(painted_to - at) * 8;
}

static uint32_t room_used(void) {
    uint32_t used = 0;
    for (uint32_t i = 0; i < ROOM / 8; i++)
        used += room[i] != PAINT;
    return used * 8;
}

/* The library tells the firmware by _REG that these can be used, and the firmware may go another way
   otherwise. There is no driver for an embedded controller here, so it is not told that there is one. Memory
   and ports are always there and need not be named. */
static const uint8_t spaces[] = {AML_PCI};
static struct aml_machine machine = {.registers = {.read = read_register,
                                                   .write = write_register,
                                                   .wait = wait,
                                                   .timer = timer,
                                                   .spaces = spaces,
                                                   .space_count = sizeof spaces},
                                     .steps = 1000000,
                                     .room = (uint8_t *)room,
                                     .room_size = ROOM};
static bool started, usable;
static uint64_t start_ticks;

/* Only the first time. False if nothing can be run. */
static bool start(void) {
    if (started)
        return usable;
    started = true;
    uint32_t count;
    const struct acpi_table *tables = firmware_aml(&count);
    machine.names = names_for_running();
    if (order_has("few-values"))
        machine.room_size = FEW_VALUES;
    paint();
    const uint64_t begin = read_tsc();
    const enum aml_end end = aml_start(&machine, tables, count);
    start_ticks = read_tsc() - begin;
    usable = end == AML_DONE;
    print("run start names=%u us=%lu\n", machine.names->count, clock_microseconds(start_ticks));
    if (!usable)
        print("run-failed start table=%lx offset=%u: %s\n", machine.end_table, machine.end_offset,
              aml_end_text(end));
    for (uint32_t i = 0; i < AML_ENDS; i++)
        if (machine.ignored[i])
            print("run-failed start times=%u: %s\n", machine.ignored[i], aml_end_text((enum aml_end)i));
    return usable;
}

/* Runs `letters` below a device. False if there is no such name, or if it failed, which is printed. */
static bool run_below(uint32_t device, const char *letters, struct aml_result *result) {
    const uint32_t name = aml_find_below(machine.names, device, letters);
    if (name == AML_NONE)
        return false;
    if (aml_run(&machine, name, nullptr, 0, result))
        return true;
    print("run-failed path=");
    names_print_path(name);
    print(" table=%lx offset=%u: %s\n", machine.end_table, machine.end_offset, aml_end_text(machine.end));
    return false;
}

/* `missing` if there is no such name. */
static uint64_t run_number(uint32_t device, const char *letters, uint64_t missing) {
    struct aml_result result;
    return run_below(device, letters, &result) && result.type == AML_NUMBER ? result.number : missing;
}

/* What a device says it is: _HID, and what it can be used like: _CID, one or a list. */
struct ids {
    uint32_t count, own; /* the first `own` are from _HID: one or none */
    char list[MOST_IDS][16];
};

static void add_id(struct ids *ids, const struct aml_result *value) {
    if (ids->count == MOST_IDS || (value->type != AML_NUMBER && value->type != AML_STRING))
        return;
    char *text = ids->list[ids->count++];
    if (value->type == AML_NUMBER) {
        names_unpack((uint32_t)value->number, text);
        return;
    }
    uint32_t i = 0;
    for (; i < 15 && i < value->length && value->bytes[i]; i++)
        text[i] = (char)value->bytes[i];
    text[i] = 0;
}

static void read_ids(uint32_t device, struct ids *ids) {
    struct aml_result value, element;
    ids->count = 0;
    if (run_below(device, "_HID", &value))
        add_id(ids, &value);
    ids->own = ids->count;
    if (!run_below(device, "_CID", &value))
        return;
    if (value.type != AML_PACKAGE)
        add_id(ids, &value);
    for (uint32_t i = 0; value.type == AML_PACKAGE && i < value.number; i++)
        if (aml_element(&machine, &value, i, &element))
            add_id(ids, &element);
}

static bool has_id(const struct ids *ids, const char *id) {
    for (uint32_t i = 0; i < ids->count; i++) {
        uint32_t at = 0;
        while (id[at] && ids->list[i][at] == id[at])
            at++;
        if (ids->list[i][at] == id[at])
            return true;
    }
    return false;
}

/* _MAT is the entry that the CPU has in the MADT, so it is read as a MADT with this one entry. */
static bool read_entry(const struct aml_result *mat, struct acpi_cpu *cpu) {
    enum { HEAD = 44 };
    uint8_t bytes[HEAD + 16] = {};
    if (mat->type != AML_BUFFER || mat->length > sizeof bytes - HEAD)
        return false;
    for (uint32_t i = 0; i < mat->length; i++)
        bytes[HEAD + i] = mat->bytes[i];
    const struct acpi_table table = {.bytes = bytes, .length = HEAD + mat->length, .signature = "APIC"};
    struct acpi_madt madt = {.cpus = cpu, .cpu_room = 1};
    struct acpi_remarks remarks = {};
    return acpi_read_madt(&table, &madt, &remarks) && madt.cpu_count == 1;
}

static void report_processor(uint32_t device, uint64_t status, bool say) {
    struct aml_result mat;
    struct acpi_cpu cpu;
    const bool known = status & PRESENT && run_below(device, "_MAT", &mat) && read_entry(&mat, &cpu);
    if (!say)
        return;
    print("processor path=");
    names_print_path(device);
    if (known)
        print(" id=%u uid=%u", cpu.apic_id, cpu.uid);
    print(" status=%lu\n", status);
}

/* What is not there is not asked for its resources. Without _STA a device is there and works. Returns whether
   what lies below it can be there: not if it neither is there nor works. Both as ACPICA has it (nsinit.c).
   Without `say` the same is asked and nothing is printed. */
static bool report_device(uint32_t device, bool say) {
    const uint64_t status = run_number(device, "_STA", 15);
    const bool below = status & (PRESENT | FUNCTIONING);
    struct ids ids;
    read_ids(device, &ids);
    if (machine.names->list[device].kind == AML_PROCESSOR || has_id(&ids, "ACPI0007")) {
        report_processor(device, status, say);
        return below;
    }
    const bool root = status & PRESENT && (has_id(&ids, "PNP0A03") || has_id(&ids, "PNP0A08"));
    const uint64_t segment = root ? run_number(device, "_SEG", 0) : 0;
    uint8_t first = root ? (uint8_t)run_number(device, "_BBN", 0) : 0, last = UINT8_MAX;
    struct aml_result resources = {};
    const bool has_resources =
        status & PRESENT && run_below(device, "_CRS", &resources) && resources.type == AML_BUFFER;
    if (root && has_resources)
        aml_find_buses(resources.bytes, resources.length, &first, &last);
    if (!say)
        return below;

    print("device path=");
    names_print_path(device);
    print(" hid=%s", ids.own ? ids.list[0] : "none");
    for (uint32_t i = ids.own; i < ids.count; i++)
        print("%s%s", i == ids.own ? " cid=" : ",", ids.list[i]);
    print(" status=%lu", status);
    /* The length only. What is in them is used, and compared with QEMU, for the buses of a root alone. */
    if (has_resources)
        print(" resources=%u", resources.length);
    print("\n");
    if (root) {
        print("root way=run path=");
        names_print_path(device);
        print(" segment=%lu buses=%u-%u\n", segment, first, last);
    }
    return below;
}

static uint32_t next_name(uint32_t name, bool below) {
    const struct aml_name *list = machine.names->list;
    if (below && list[name].first != AML_NONE)
        return list[name].first;
    while (name != 0 && list[name].next == AML_NONE)
        name = list[name].parent;
    return name == 0 ? AML_NONE : list[name].next;
}

static uint32_t report_devices(bool say) {
    uint32_t devices = 0;
    for (uint32_t i = machine.names->list[0].first; i != AML_NONE;) {
        const uint8_t kind = machine.names->list[i].kind;
        const bool device = kind == AML_DEVICE || kind == AML_PROCESSOR;
        devices += device;
        i = next_name(i, !device || report_device(i, say));
    }
    return devices;
}

uint64_t running_start(void) { return start() ? start_ticks : 0; }

uint32_t running_ask(void) { return start() ? report_devices(false) : 0; }

void running_report(void) {
    if (!start())
        return;
    report_devices(true);
    static const char *const names[] = {"memory", "ports", "pci"};
    for (uint32_t i = 0; i < asked_count; i++)
        print("asked space=%s address=%lx bits=%u reads=%u writes=%u\n", names[asked[i].space],
              asked[i].address, asked[i].bits, asked[i].reads, asked[i].writes);
    print("run asked memory=%u,%u ports=%u,%u pci=%u,%u waits=%u%s\n", reads[AML_MEMORY], writes[AML_MEMORY],
          reads[AML_PORTS], writes[AML_PORTS], reads[AML_PCI], writes[AML_PCI], waits,
          asked_count == MOST_ASKED ? " more than are listed" : "");
    print("run end deepest=%u stack=%u room=%u\n", machine.deepest, stack_used(), room_used());
}

bool running_find_off(struct acpi_off *off) { return start() && acpi_off_by_running(&machine, off); }

const char *running_prepare_off(void) {
    if (!start())
        return "AML cannot be run";
    const uint32_t name = aml_find(machine.names, 0, "\\_PTS");
    print("off prepare=%s\n", name == AML_NONE ? "none" : "_PTS");
    if (name == AML_NONE)
        return nullptr;
    const uint64_t state = 5;
    struct aml_result nothing;
    aml_run(&machine, name, &state, 1, &nothing);
    return machine.end == AML_DONE ? nullptr : aml_end_text(machine.end);
}
