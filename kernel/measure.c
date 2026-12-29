/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "measure.h"

#include "apic.h"
#include "clock.h"
#include "cpu.h"
#include "cpus.h"
#include "firmware.h"
#include "names.h"
#include "pci.h"
#include "print.h"
#include "running.h"

enum { MOST_SAMPLES = 1001 };

static uint64_t samples[MOST_SAMPLES];
static struct pci_function functions[1024];

/* Sorts the samples. `found` is what the way has found each time. */
static void print_samples(const char *what, const char *part, uint32_t count, uint32_t found) {
    const uint64_t first = samples[0];
    for (uint32_t i = 1; i < count; i++) {
        const uint64_t sample = samples[i];
        uint32_t at = i;
        for (; at > 0 && samples[at - 1] > sample; at--)
            samples[at] = samples[at - 1];
        samples[at] = sample;
    }
    const uint64_t million = 1000000, per_ms = clock_ticks_per_ms();
    print("measure what=%s%s times=%u found=%u first=%lu least=%lu median=%lu ninth=%lu most=%lu\n", what,
          part, count, found, first * million / per_ms, samples[0] * million / per_ms,
          samples[count / 2] * million / per_ms, samples[(uint64_t)count * 9 / 10] * million / per_ms,
          samples[count - 1] * million / per_ms);
}

/* A count that changes from one time to the next would make the times mean different things. */
static void check_same(const char *what, uint32_t before, uint32_t now) {
    if (before != now)
        panic("%s: found %u, then %u", what, before, now);
}

static void measure_search(const struct pci_access *access, enum pci_search search, const char *name,
                           uint32_t times) {
    struct pci_found found = {.list = functions, .room = sizeof functions / sizeof *functions};
    uint32_t count = 0;
    for (uint32_t i = 0; i < times; i++) {
        const uint64_t begin = read_tsc();
        pci_search(access, search, &found);
        samples[i] = read_tsc() - begin;
        check_same(name, i ? count : found.count, found.count);
        count = found.count;
    }
    print_samples(access->name, name, times, count);
}

static void measure_pci(const struct pci_access *access) {
    measure_search(access, PCI_BRIDGES, "-bridges", 201);
    measure_search(access, PCI_ROOTS, "-roots", 201);
    measure_search(access, PCI_BY_THE_RULE, "-rule", 21);
    measure_search(access, PCI_EVERY_PLACE, "-every", 5);

    struct pci_found found = {.list = functions, .room = sizeof functions / sizeof *functions};
    pci_search(access, PCI_EVERY_PLACE, &found);
    for (uint32_t i = 0; i < 101; i++) {
        const uint64_t begin = read_tsc();
        for (uint32_t f = 0; f < found.count; f++) {
            struct pci_base bases[PCI_BASES];
            if (pci_read_bases(access, &functions[f], bases) == PCI_SIZES_NOT_PUT_BACK)
                panic("a base address was not put back");
        }
        samples[i] = read_tsc() - begin;
    }
    print_samples(access->name, "-bases", 101, found.count);
}

static void measure_one(uint32_t id, uint64_t wait_us, const char *part) {
    for (uint32_t i = 0; i < 101; i++) {
        const struct cpu_call call = cpus_call_one(id, wait_us, 1000000);
        if (call.reported != 1)
            panic("call-one%s: number %u of these: sent %d, %u began, %u reported", part, i, call.sent,
                  call.arrived, call.reported);
        samples[i] = call.last;
    }
    print_samples("call-one", part, 101, 1);
}

/* All and each: from the first "start" to the last report, since the wait after INIT is the same for all and
   only waiting. One: from INIT to its report, with that wait and without it. */
static void measure_calls(void) {
    const struct acpi_madt *madt = firmware_madt();
    const uint32_t own = apic_id();
    uint32_t others = 0, one = 0;
    for (uint32_t i = 0; madt && i < madt->cpu_count; i++)
        if (madt->cpus[i].enabled && madt->cpus[i].apic_id != own) {
            others++;
            one = madt->cpus[i].apic_id;
        }
    if (!others || !cpus_prepare())
        return;
    measure_one(one, CPUS_AFTER_INIT, "-10ms");
    measure_one(one, 0, "-0ms");
    for (uint32_t i = 0; i < 101; i++) {
        const struct cpu_call call = cpus_call_all(others, CPUS_AFTER_INIT, 1000000);
        check_same("call-all", others, call.reported);
        samples[i] = call.last - call.start;
    }
    print_samples("call", "-all", 101, others);
    for (uint32_t i = 0; i < 101; i++) {
        samples[i] = 0;
        for (uint32_t c = 0; c < madt->cpu_count; c++) {
            if (!madt->cpus[c].enabled || madt->cpus[c].apic_id == own)
                continue;
            const struct cpu_call call = cpus_call_one(madt->cpus[c].apic_id, CPUS_AFTER_INIT, 1000000);
            check_same("call-each", 1, call.reported);
            samples[i] += call.last - call.start;
        }
    }
    print_samples("call", "-each", 101, others);
}

static bool off_by_letters(struct acpi_off *off) {
    uint32_t count;
    const struct acpi_table *aml = firmware_aml(&count);
    return acpi_off_by_letters(aml, count, off);
}

static bool off_by_bytes(struct acpi_off *off) {
    uint32_t count;
    const struct acpi_table *aml = firmware_aml(&count);
    return acpi_off_by_bytes(aml, count, off);
}

static bool off_by_names(struct acpi_off *off) { return acpi_off_by_names(names_get(), off); }

static void measure_off(const char *way, bool (*find)(struct acpi_off *off)) {
    for (uint32_t i = 0; i < MOST_SAMPLES; i++) {
        struct acpi_off off;
        const uint64_t begin = read_tsc();
        const bool found = find(&off);
        samples[i] = read_tsc() - begin;
        if (!found)
            panic("off%s: the value was not found", way);
    }
    print_samples("off", way, MOST_SAMPLES, 1);
}

void measure_running(void) {
    enum { TIMES = 201 };
    samples[0] = running_start();
    if (!samples[0])
        panic("AML cannot be run");
    print_samples("run", "-start", 1, names_get()->count);
    uint32_t devices = 0;
    for (uint32_t i = 0; i < TIMES; i++) {
        const uint64_t begin = read_tsc();
        const uint32_t now = running_ask();
        samples[i] = read_tsc() - begin;
        check_same("run-ask", i ? devices : now, now);
        devices = now;
    }
    print_samples("run", "-ask", TIMES, devices);
    measure_off("-run", running_find_off);
}

void measure(uint64_t rsdp) {
    apic_init();
    for (uint32_t i = 0; i < MOST_SAMPLES; i++) {
        const uint64_t begin = read_tsc();
        firmware_read(rsdp);
        samples[i] = read_tsc() - begin;
    }
    print_samples("tables", "", MOST_SAMPLES, firmware_madt() ? firmware_madt()->cpu_count : 0);
    for (uint32_t i = 0; i < MOST_SAMPLES; i++) {
        const uint64_t begin = read_tsc();
        names_read();
        samples[i] = read_tsc() - begin;
    }
    print_samples("names", "", MOST_SAMPLES, names_get()->count);
    measure_off("-letters", off_by_letters);
    measure_off("-bytes", off_by_bytes);
    measure_off("-names", off_by_names);
    for (uint32_t i = 0; i < MOST_SAMPLES; i++) {
        const uint64_t begin = read_tsc();
        (void)cpu_read_numbers();
        samples[i] = read_tsc() - begin;
    }
    print_samples("cpuid", "", MOST_SAMPLES, 1);
    firmware_map_pci();
    names_add_roots();
    measure_calls();
    measure_pci(&pci_ports);
    if (pci_memory())
        measure_pci(pci_memory());
}
