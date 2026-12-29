/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "report.h"

#include "clock.h"
#include "cpu.h"
#include "pci.h"
#include "print.h"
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
    report_search(access, PCI_BY_THE_RULE, "rule");
    /* The devices behind another root are only in the list of a search over all buses. */
    struct pci_found found = {.list = functions, .room = sizeof functions / sizeof *functions};
    pci_search(access, PCI_EVERY_PLACE, &found);
    report_bases(access, found.count);
}

void report_pci(void) {
    report_access(&pci_ports);
    if (pci_memory())
        report_access(pci_memory());
}
