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

enum { MOST_SAMPLES = 1001 };

static uint64_t samples[MOST_SAMPLES];
static struct pci_function functions[1024];

/* Sorts the samples. `found` is what the way has found each time. */
static void print_samples(const char *what, const char *part, uint32_t count, uint32_t found) {
    for (uint32_t i = 1; i < count; i++) {
        const uint64_t sample = samples[i];
        uint32_t at = i;
        for (; at > 0 && samples[at - 1] > sample; at--)
            samples[at] = samples[at - 1];
        samples[at] = sample;
    }
    const uint64_t million = 1000000, per_ms = clock_ticks_per_ms();
    print("measure what=%s%s times=%u found=%u least=%lu median=%lu ninth=%lu\n", what, part, count, found,
          samples[0] * million / per_ms, samples[count / 2] * million / per_ms,
          samples[(uint64_t)count * 9 / 10] * million / per_ms);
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

/* From the first "start" to the last report: the wait after INIT is the same for all and only waiting. */
static void measure_calls(void) {
    const struct acpi_madt *madt = firmware_madt();
    const uint32_t own = apic_id();
    uint32_t others = 0;
    for (uint32_t i = 0; madt && i < madt->cpu_count; i++)
        others += madt->cpus[i].enabled && madt->cpus[i].apic_id != own;
    if (!others || !cpus_prepare())
        return;
    for (uint32_t i = 0; i < 101; i++) {
        const struct cpu_call call = cpus_call_all(others, 1000000);
        check_same("call-all", others, call.reported);
        samples[i] = call.last - call.start;
    }
    print_samples("call", "-all", 101, others);
    for (uint32_t i = 0; i < 101; i++) {
        samples[i] = 0;
        for (uint32_t c = 0; c < madt->cpu_count; c++) {
            if (!madt->cpus[c].enabled || madt->cpus[c].apic_id == own)
                continue;
            const struct cpu_call call = cpus_call_one(madt->cpus[c].apic_id, 1000000);
            check_same("call-each", 1, call.reported);
            samples[i] += call.last - call.start;
        }
    }
    print_samples("call", "-each", 101, others);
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
    for (uint32_t i = 0; i < MOST_SAMPLES; i++) {
        const uint64_t begin = read_tsc();
        (void)cpu_read_numbers();
        samples[i] = read_tsc() - begin;
    }
    print_samples("cpuid", "", MOST_SAMPLES, 1);
    measure_calls();
    measure_pci(&pci_ports);
    if (pci_memory())
        measure_pci(pci_memory());
}
