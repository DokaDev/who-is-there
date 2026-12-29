/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "firmware.h"

#include "pci.h"
#include "physical.h"
#include "print.h"

enum {
    MOST_TABLES = 64,
    MOST_REMARKS = 64,
    MOST_CPUS = 512,
    MOST_IOAPICS = 16,
    MOST_OVERRIDES = 32,
    MOST_RANGES = 8
};

static struct acpi_table table_list[MOST_TABLES];
static struct acpi_tables tables = {.list = table_list, .room = MOST_TABLES};
static struct acpi_remark remark_list[MOST_REMARKS];
static struct acpi_remarks remarks = {.list = remark_list, .room = MOST_REMARKS};
static uint32_t remarks_printed;

static struct acpi_cpu cpus[MOST_CPUS];
static struct acpi_ioapic ioapics[MOST_IOAPICS];
static struct acpi_override overrides[MOST_OVERRIDES];
static struct acpi_madt madt = {.cpus = cpus,
                                .cpu_room = MOST_CPUS,
                                .ioapics = ioapics,
                                .ioapic_room = MOST_IOAPICS,
                                .overrides = overrides,
                                .override_room = MOST_OVERRIDES};
static bool has_madt;
static struct acpi_fadt fadt;
static bool has_fadt;
static struct acpi_pci_range ranges[MOST_RANGES];
static struct acpi_mcfg mcfg = {.ranges = ranges, .room = MOST_RANGES};
static bool has_mcfg;
static bool has_tables;
static struct acpi_table aml[MOST_TABLES];
static uint32_t aml_count;

static void print_table(const struct acpi_table *table) {
    print("table %.*s address=%lx length=%u revision=%u sum=%s\n", 4, table->signature, table->address,
          table->length, table->revision, table->sum_right ? "right" : "wrong");
}

void firmware_print_remarks(void) {
    for (; remarks_printed < remarks.count && remarks_printed < remarks.room; remarks_printed++) {
        const struct acpi_remark *r = &remark_list[remarks_printed];
        print("remark table=%.*s address=%lx offset=%u: %s\n", 4, r->table, r->address, r->offset,
              acpi_problem_text(r->problem));
    }
    if (remarks.count > remarks.room)
        print("remark %u more, no room\n", remarks.count - remarks.room);
}

struct acpi_remarks *firmware_remarks(void) { return &remarks; }

/* What is missing in a list would look like a CPU or a device that is not there. */
static void check_room(const char *what, uint32_t count, uint32_t room) {
    if (count > room)
        panic("%u %s, room for %u", count, what, room);
}

static bool is_ssdt(const struct acpi_table *table) {
    const char *s = table->signature;
    return s[0] == 'S' && s[1] == 'S' && s[2] == 'D' && s[3] == 'T';
}

static void print_register(const char *name, const struct acpi_register *r) {
    if (r->address)
        print(" %s=%u:%lx", name, r->space, r->address);
}

void firmware_read(uint64_t rsdp) {
    remarks.count = remarks_printed = 0;
    has_madt = has_fadt = has_mcfg = false;
    aml_count = 0;
    has_tables = acpi_find_tables(&physical_memory, rsdp, &tables, &remarks);
    if (!has_tables)
        return;
    check_room("tables", tables.count, tables.room);
    const struct acpi_table *table = acpi_get_table(&tables, "APIC", &remarks);
    has_madt = table && acpi_read_madt(table, &madt, &remarks);
    check_room("CPUs", madt.cpu_count, madt.cpu_room);
    table = acpi_get_table(&tables, "FACP", &remarks);
    has_fadt = table && acpi_read_fadt(table, &fadt, &remarks);
    if (has_fadt && acpi_find_dsdt(&physical_memory, &fadt, &aml[0], &remarks)) {
        aml_count = 1;
        for (uint32_t i = 0; i < tables.count && aml_count < MOST_TABLES; i++)
            if (is_ssdt(&table_list[i]))
                aml[aml_count++] = table_list[i];
    }
    table = acpi_get_table(&tables, "MCFG", &remarks);
    has_mcfg = table && acpi_read_mcfg(table, &mcfg, &remarks);
    check_room("ranges for PCI", mcfg.count, mcfg.room);
}

void firmware_print(void) {
    if (has_tables) {
        print_table(&tables.root);
        for (uint32_t i = 0; i < tables.count; i++)
            print_table(&table_list[i]);
    } else {
        print("table none\n");
    }
    if (aml_count)
        print_table(&aml[0]);
    if (has_madt)
        print("madt local_apic=%lx cpus=%u ioapics=%u\n", madt.local_apic, madt.cpu_count, madt.ioapic_count);
    if (has_fadt) {
        print("fadt");
        print_register("pm1a_event", &fadt.pm1a_event);
        print_register("pm1b_event", &fadt.pm1b_event);
        print_register("pm1a_control", &fadt.pm1a_control);
        print_register("pm1b_control", &fadt.pm1b_control);
        print_register("reset", &fadt.reset);
        print(" reset_value=%x can_reset=%d\n", fadt.reset_value, fadt.can_reset);
    }
    firmware_print_remarks();
}

void firmware_map_pci(void) {
    for (uint32_t i = 0; has_mcfg && i < mcfg.count; i++) {
        const struct acpi_pci_range *r = &ranges[i];
        const bool mapped = pci_map_memory(r->segment, r->address, r->first_bus, r->last_bus);
        print("mcfg address=%lx segment=%u buses=%u-%u%s\n", r->address, r->segment, r->first_bus,
              r->last_bus, mapped ? "" : " cannot be used");
    }
}

const struct acpi_madt *firmware_madt(void) { return has_madt ? &madt : nullptr; }

const struct acpi_fadt *firmware_fadt(void) { return has_fadt ? &fadt : nullptr; }

const struct acpi_table *firmware_aml(uint32_t *count) {
    *count = aml_count;
    return aml;
}
