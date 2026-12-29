/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "report.h"

#include "aml.h"
#include "apic.h"
#include "clock.h"
#include "cpu.h"
#include "cpus.h"
#include "firmware.h"
#include "names.h"
#include "order.h"
#include "pci.h"
#include "print.h"
#include "running.h"
#include "serial.h"

void report_ask(void) {
    print("ask\n");
    const uint64_t begin = read_tsc(), limit = clock_ticks(10000000);
    char byte;
    while (!serial_receive(&byte))
        if (read_tsc() - begin > limit) {
            print("ask nobody answered\n");
            return;
        }
}

/* CPUs */

static void print_numbers(const struct cpu_numbers *n) {
    print(" id=%u leaf1=%u", cpu_number(n), n->leaf_1);
    if (n->has_b)
        print(" leafb=%u", n->leaf_b);
    if (n->has_1f)
        print(" leaf1f=%u", n->leaf_1f);
    if (n->has_8000001e)
        print(" leaf8000001e=%u", n->leaf_8000001e);
    print(" register=%u x2=%d\n", n->apic, n->x2);
}

/* How numbers are given out: which bits belong to the thread, the core and so on. */
static void report_topology(void) {
    const uint32_t last = cpuid(0, 0).a, last_extended = cpuid(0x80000000, 0).a;
    const struct cpuid leaf_1 = cpuid(1, 0);
    print("cpuid leaf=1 more=%u count=%u\n", leaf_1.d >> 28 & 1, leaf_1.b >> 16 & 0xff);
    if (last >= 4)
        print("cpuid leaf=4 cores=%u\n", (cpuid(4, 0).a >> 26) + 1);
    static const uint32_t leaves[] = {0x0b, 0x1f};
    for (int i = 0; i < 2; i++)
        for (uint32_t part = 0; leaves[i] <= last && part < 8; part++) {
            const struct cpuid level = cpuid(leaves[i], part);
            if (!(level.c >> 8 & 0xff))
                break;
            print("cpuid leaf=%x part=%u type=%u shift=%u count=%u\n", leaves[i], part, level.c >> 8 & 0xff,
                  level.a & 0x1f, level.b & 0xffff);
        }
    if (last_extended >= 0x80000008) {
        const uint32_t c = cpuid(0x80000008, 0).c;
        print("cpuid leaf=80000008 threads=%u bits=%u\n", (c & 0xff) + 1, c >> 12 & 0xf);
    }
    if (last_extended >= 0x8000001e && cpuid(0x80000001, 0).c & 1 << 22) {
        const struct cpuid leaf = cpuid(0x8000001e, 0);
        print("cpuid leaf=8000001e id=%u core=%u threads=%u node=%u nodes=%u\n", leaf.a, leaf.b & 0xff,
              (leaf.b >> 8 & 0xff) + 1, leaf.c & 0xff, (leaf.c >> 8 & 7) + 1);
    }
}

static bool is_listed(const struct acpi_madt *madt, uint32_t id) {
    for (uint32_t i = 0; madt && i < madt->cpu_count; i++)
        if (madt->cpus[i].apic_id == id)
            return true;
    return false;
}

/* The machine runs, so a table that says one of these is wrong, whatever its checksum is. Returns whether it
   can be believed about who is enabled. */
static bool check_madt(const struct acpi_madt *madt, uint32_t own) {
    if (!madt) {
        print("madt-wrong there is none\n");
        return false;
    }
    bool enabled = false;
    for (uint32_t i = 0; i < madt->cpu_count; i++)
        enabled = enabled || madt->cpus[i].enabled;
    if (!enabled)
        print("madt-wrong no CPU is enabled\n");
    if (!is_listed(madt, own))
        print("madt-wrong the CPU that asks is not in it: id=%u\n", own);
    return enabled;
}

/* Prints who reported in the last call. */
static void report_call(const char *way, const struct acpi_madt *madt, const struct cpu_call *call) {
    const uint32_t count = call->reported < OTHERS_MOST ? call->reported : OTHERS_MOST;
    for (uint32_t i = 0; i < count; i++) {
        const struct cpu_numbers *n = cpus_reported(i);
        print("cpu way=%s", way);
        print_numbers(n);
        if (!is_listed(madt, cpu_number(n)))
            print("cpu-not-listed way=%s id=%u\n", way, cpu_number(n));
        if (!cpus_has_same_state(i))
            print("cpu-other-state way=%s id=%u\n", way, cpu_number(n));
        for (uint32_t j = 0; j < i; j++)
            if (cpu_number(cpus_reported(j)) == cpu_number(n))
                print("cpu-twice way=%s id=%u\n", way, cpu_number(n));
    }
    if (call->arrived != call->reported)
        print("cpu-lost way=%s arrived=%u reported=%u\n", way, call->arrived, call->reported);
}

/* One call right after the other, until one is not answered: what is left of a call must not change the next.
   Many, because it depends on the moment: with TCG a start stayed over once in 3 to 20 calls. */
static void report_again(uint32_t id) {
    const uint32_t times = 100;
    uint32_t came = 0;
    while (came < times && cpus_call_one(id, CPUS_AFTER_INIT, 1000000).reported == 1)
        came++;
    print("cpus way=again called=%u times=%u came=%u\n", id, times, came);
}

void report_cpus(void) {
    const struct acpi_madt *madt = firmware_madt();
    const uint64_t address = apic_init();
    const bool x2_at_start = apic_is_x2();
    /* The firmware does this by itself if there are numbers from 255 on. The others stay as they are. */
    if (order_has("x2") && !apic_use_x2())
        print("apic has no numbers above 254\n");
    if (madt && madt->local_apic != address)
        print("apic address=%lx, but in the table %lx\n", address, madt->local_apic);
    for (uint32_t i = 0; madt && i < madt->cpu_count; i++) {
        const struct acpi_cpu *c = &madt->cpus[i];
        /* Numbers from 255 on do not fit into the old form of a call. */
        if (c->apic_id >= 255 && !apic_is_x2() && !apic_use_x2())
            print("apic has no numbers above 254\n");
        print("cpu way=table id=%u uid=%u state=%s\n", c->apic_id, c->uid,
              c->enabled          ? "enabled"
              : c->online_capable ? "capable"
                                  : "off");
    }
    const struct cpu_numbers self = cpu_read_numbers();
    print("apic address=%lx x2=%d x2_at_start=%d\ncpu way=self", address, apic_is_x2(), x2_at_start);
    print_numbers(&self);
    report_topology();
    const bool believe = check_madt(madt, cpu_number(&self));
    if (!cpus_prepare()) {
        print("cpus no memory below 1 MiB\n");
        return;
    }

    /* Nobody knows how many will come, so the whole time is waited for. */
    const uint64_t limit = 1000000;
    struct cpu_call call = cpus_call_all(UINT32_MAX, CPUS_AFTER_INIT, limit);
    print("cpus way=all sent=%d arrived=%u reported=%u last_us=%lu\n", call.sent, call.arrived, call.reported,
          clock_microseconds(call.last));
    report_call("all", madt, &call);

    bool came = false;
    uint32_t last_came = 0;
    const bool late = order_has("late");
    if (late)
        cpus_set_late(250000);
    for (uint32_t i = 0; madt && i < madt->cpu_count; i++) {
        const uint32_t id = madt->cpus[i].apic_id;
        if (id == cpu_number(&self))
            continue;
        /* There can be hundreds of places that are off, and nobody is expected there. */
        const bool off = believe && !madt->cpus[i].enabled;
        call = cpus_call_one(id, CPUS_AFTER_INIT, late ? 200000 : off ? 30000 : limit);
        print("cpus way=each called=%u sent=%d arrived=%u reported=%u last_us=%lu\n", id, call.sent,
              call.arrived, call.reported, clock_microseconds(call.last));
        report_call("each", madt, &call);
        for (uint32_t j = 0; j < call.reported && j < OTHERS_MOST; j++)
            if (cpu_number(cpus_reported(j)) != id)
                print("cpu-not-called called=%u id=%u\n", id, cpu_number(cpus_reported(j)));
        if (call.reported) {
            came = true;
            last_came = id;
        }
    }
    if (came)
        report_again(last_came);
}

/* PCI */

static struct pci_function functions[1024];

static void print_place(struct pci_place place) {
    print("at=%04x:%02x:%02x.%u", place.segment, place.bus, place.slot, place.function);
}

static void report_search(const struct pci_access *access, enum pci_search search, const char *search_name) {
    struct pci_found found = {.list = functions, .room = sizeof functions / sizeof *functions};
    const uint64_t begin = read_tsc();
    pci_search(access, search, &found);
    const uint64_t end = read_tsc();
    if (found.count > found.room)
        panic("%u functions, room for %u", found.count, found.room);
    print("pci way=%s-%s found=%u asked=%u us=%lu\n", access->name, search_name, found.count, found.asked,
          clock_microseconds(end - begin));
    for (uint32_t i = 0; i < found.count; i++) {
        const struct pci_function *f = &functions[i];
        print("function way=%s-%s ", access->name, search_name);
        print_place(f->place);
        print(" id=%04x:%04x class=%06x header=%u", f->vendor, f->device, f->class_code, f->header);
        if (f->header == 1)
            print(" buses=%u,%u,%u", f->primary, f->secondary, f->subordinate);
        print("\n");
    }
}

/* Of the functions that the last search has found. */
static void report_bases(const struct pci_access *access, uint32_t count) {
    static const char *const kinds[] = {"nothing", "io", "memory32", "memory64", "rom"};
    for (uint32_t i = 0; i < count; i++) {
        const struct pci_function *f = &functions[i];
        struct pci_base bases[PCI_BASES];
        enum pci_sizes sizes = pci_read_bases(access, f, bases);
        if (sizes == PCI_SIZES_NOT_PUT_BACK) {
            print("bases-not-put-back way=%s ", access->name);
            print_place(f->place);
            print("\n");
        }
        for (int number = 0; number < PCI_BASES; number++) {
            const struct pci_base *b = &bases[number];
            if (b->kind == PCI_NOTHING)
                continue;
            print("base way=%s ", access->name);
            print_place(f->place);
            print(" number=%d kind=%s prefetchable=%d address=%lx size=%lx\n", number, kinds[b->kind],
                  b->prefetchable, b->address, b->size);
        }
    }
}

static void report_access(const struct pci_access *access) {
    report_search(access, PCI_EVERY_PLACE, "every");
    report_search(access, PCI_BRIDGES, "bridges");
    report_search(access, PCI_ROOTS, "roots");
    report_search(access, PCI_BY_THE_RULE, "rule");
    /* The devices behind another root are only in the list of a search over all buses. */
    struct pci_found found = {.list = functions, .room = sizeof functions / sizeof *functions};
    pci_search(access, PCI_EVERY_PLACE, &found);
    report_bases(access, found.count);
}

/* The registers as AML asks for them, with 8, 16 and 32 bits, against the accesses of 32 bits that are
   compared with QEMU. Written is only the interrupt line, a byte that the device does not use itself, and it
   is put back. */
static void report_single_registers(void) {
    enum : uint32_t { LINE = 0x3c, CHANGE = 0x5a };
    const struct pci_access *access = pci_memory() ? pci_memory() : &pci_ports;
    struct pci_found found = {.list = functions, .room = sizeof functions / sizeof *functions};
    pci_search(access, PCI_BY_THE_RULE, &found);
    uint32_t wrong = 0;
    for (uint32_t i = 0; i < found.count; i++) {
        const struct pci_place p = functions[i].place;
        const uint64_t address = (uint64_t)p.segment << 32 | (uint32_t)p.bus << 20 | (uint32_t)p.slot << 15 |
                                 (uint32_t)p.function << 12;
        const uint32_t line = access->read(p, LINE);
        for (uint32_t bits = 8; bits <= 32; bits *= 2) {
            for (uint32_t offset = 0; offset < 64; offset += bits / 8) {
                const uint32_t right =
                    access->read(p, offset & ~3u) >> 8 * (offset % 4) & (uint32_t)((1ull << bits) - 1);
                uint64_t value;
                wrong += !pci_read_register(address | offset, bits, &value) || value != right;
            }
            wrong += !pci_write_register(address | LINE, bits, line ^ CHANGE) ||
                     access->read(p, LINE) != (line ^ CHANGE);
            access->write(p, LINE, line);
        }
    }
    print("single-registers functions=%u wrong=%u\n", found.count, wrong);
}

void report_pci(void) {
    report_access(&pci_ports);
    if (pci_memory())
        report_access(pci_memory());
}

/* Off */

static void print_off(const char *way, bool found, const struct acpi_off *off) {
    if (found)
        print("off way=%s table=%lx offset=%u pm1a=%u pm1b=%u\n", way, off->table, off->offset, off->pm1a,
              off->pm1b);
    else
        print("off way=%s not found\n", way);
}

void report_off(void) {
    uint32_t count;
    const struct acpi_table *aml = firmware_aml(&count);
    struct acpi_off off;
    print_off("letters", acpi_off_by_letters(aml, count, &off), &off);
    print_off("bytes", acpi_off_by_bytes(aml, count, &off), &off);
    print_off("names", acpi_off_by_names(names_get(), &off), &off);
}

void report_run(void) {
    report_single_registers();
    running_report();
    struct acpi_off off;
    print_off("run", running_find_off(&off), &off);
}
