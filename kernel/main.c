/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "aml.h"
#include "boot_info.h"
#include "clock.h"
#include "cpu.h"
#include "exceptions.h"
#include "firmware.h"
#include "measure.h"
#include "names.h"
#include "order.h"
#include "physical.h"
#include "power.h"
#include "print.h"
#include "report.h"
#include "running.h"
#include "serial.h"
#include "spoil.h"

[[noreturn]] void kernel_main(const struct boot_info *info);

static void print_vendor(void) {
    struct cpuid leaf = cpuid(0, 0);
    char vendor[12];
    for (int i = 0; i < 4; i++) {
        vendor[i] = (char)(leaf.b >> 8 * i);
        vendor[4 + i] = (char)(leaf.d >> 8 * i);
        vendor[8 + i] = (char)(leaf.c >> 8 * i);
    }
    print("start cpu vendor=%.*s leaves=%x\n", 12, vendor, leaf.a);
}

static void print_rsdp(uint64_t address) {
    uint32_t kind;
    bool known = physical_kind(address, &kind);
    print("start rsdp address=%lx kind=%s\n", address, known ? physical_kind_name(kind) : "none");
}

/* Reads memory of the stack on every level, so that the compiler cannot turn it into a loop. */
[[gnu::noinline]] static unsigned run_over(const volatile bool *stop, unsigned depth) {
    volatile unsigned here[64];
    here[depth % 64] = depth;
    return *stop ? 0 : run_over(stop, depth + 1) + here[depth % 64];
}

/* Writes nothing if the value was not found: 0 is a value like others, and right in some machines. */
[[noreturn]] static void switch_off(void) {
    uint32_t count;
    const struct acpi_table *aml = firmware_aml(&count);
    struct acpi_off off;
    if (!(order_has("letters") ? acpi_off_by_letters(aml, count, &off)
          : order_has("bytes") ? acpi_off_by_bytes(aml, count, &off)
          : order_has("run")   ? running_find_off(&off)
                               : acpi_off_by_names(names_get(), &off)))
        panic("off: the value was not found");
    if (!firmware_fadt())
        panic("off: no FADT");
    if (order_has("wrong"))
        off.pm1a = off.pm1b = 7;
    print("off pm1a=%u pm1b=%u\n", off.pm1a, off.pm1b);
    const char *failed = order_has("run") ? running_prepare_off() : nullptr;
    if (failed)
        print("run-failed _PTS: %s\n", failed);
    panic("off: %s", power_off(firmware_fadt(), off.pm1a, off.pm1b));
}

[[noreturn]] static void reset(void) {
    if (!firmware_fadt())
        panic("reset: no FADT");
    struct acpi_fadt fadt = *firmware_fadt();
    if (order_has("wrong"))
        fadt.reset_value = 0;
    print("reset value=%x\n", fadt.reset_value);
    panic("reset: %s", power_reset(&fadt));
}

void kernel_main(const struct boot_info *info) {
    serial_init();
    exceptions_init();
    print("\nstart kernel\n");
    boot_info_check(info);
    physical_init(info);
    order_read();
    clock_init();
    print("start order=%s ticks_per_ms=%lu\n", order_text(), clock_ticks_per_ms());
    print_rsdp(info->rsdp_addr);
    print_vendor();

    if (order_has("page-fault"))
        *(volatile int *)0xffffc00000000000 = 1;
    if (order_has("triple-fault")) {
        const struct [[gnu::packed]] {
            uint16_t limit;
            uint64_t base;
        } nothing = {};
        print("triple-fault\n");
        __asm__ volatile("lidt %0; int3" : : "m"(nothing));
    }
    if (order_has("run-over")) {
        volatile bool never = false;
        run_over(&never, 0);
    }

    if (order_has("no-madt") || order_has("no-enabled") || order_has("not-listed") ||
        order_has("low-reset") || order_has("no-smi"))
        spoil_tables(info->rsdp_addr);
    /* Before anything is looked for, so that the first time of each way is the first one. */
    if (order_has("measure") && !order_has("run")) {
        measure(info->rsdp_addr);
        leave(true);
    }
    firmware_read(info->rsdp_addr);
    const bool all_names = names_read();
    firmware_print();
    /* Not the end: the CPUs and PCI can be found without them. */
    if (!all_names)
        print("remark AML has more names than the %u that there is room for\n", names_get()->room);
    firmware_map_pci();
    names_add_roots();
    names_print_devices();
    report_off();
    if (order_has("off"))
        switch_off();
    if (order_has("reset"))
        reset();
    if (order_has("measure")) {
        measure_running();
        leave(true);
    }
    const bool cpus = order_has("cpus"), pci = order_has("pci"), run = order_has("run");
    const bool all = !cpus && !pci && !run;
    report_ask();
    if (cpus || all)
        report_cpus();
    if (pci || all)
        report_pci();
    if (run)
        report_run();
    report_ask();

    print("end\n");
    leave(true);
}
