/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "firmware.h"

#include "physical.h"
#include "print.h"

enum { MOST_TABLES = 64, MOST_REMARKS = 64, MOST_CPUS = 512, MOST_IOAPICS = 16, MOST_OVERRIDES = 32 };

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

/* What is missing in a list would look like a CPU or a device that is not there. */
static void check_room(const char *what, uint32_t count, uint32_t room) {
    if (count > room)
        panic("%u %s, room for %u", count, what, room);
}

void firmware_read(uint64_t rsdp) {
    if (!acpi_find_tables(&physical_memory, rsdp, &tables, &remarks)) {
        firmware_print_remarks();
        print("table none\n");
        return;
    }
    check_room("tables", tables.count, tables.room);
    print_table(&tables.root);
    for (uint32_t i = 0; i < tables.count; i++)
        print_table(&table_list[i]);

    const struct acpi_table *table = acpi_get_table(&tables, "APIC", &remarks);
    has_madt = table && acpi_read_madt(table, &madt, &remarks);
    if (has_madt) {
        check_room("CPUs", madt.cpu_count, madt.cpu_room);
        print("madt local_apic=%lx cpus=%u ioapics=%u\n", madt.local_apic, madt.cpu_count, madt.ioapic_count);
    }
    firmware_print_remarks();
}

const struct acpi_madt *firmware_madt(void) { return has_madt ? &madt : nullptr; }
