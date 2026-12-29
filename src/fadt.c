/* SPDX-License-Identifier: GPL-2.0-or-later */
/* FADT, ACPI 6.3, 5.2.9, and what it names: DSDT, and FACS, 5.2.10. What is refused and what is only
   remarked: acpi.h. */

#include "internal.h"

#include <stddef.h>

enum {
    FACS_ADDRESS = 36,
    DSDT_ADDRESS = 40,
    SCI = 46,
    SMI_COMMAND = 48,
    ACPI_ENABLE = 52,
    ACPI_DISABLE = 53,
    PM1A_EVENT = 56,
    PM1B_EVENT = 60,
    PM1A_CONTROL = 64,
    PM1B_CONTROL = 68,
    PM_TIMER = 76,
    PM1_EVENT_LENGTH = 88,
    PM1_CONTROL_LENGTH = 89,
    PM_TIMER_LENGTH = 91,
    BOOT_ARCHITECTURE = 109,
    FLAGS = 112,
    LENGTH_1 = 116, /* version 1 ends here */
    RESET = 116,
    RESET_VALUE = 128,
    X_FACS_ADDRESS = 132,
    X_DSDT_ADDRESS = 140,
    X_PM1A_EVENT = 148,
    X_PM1B_EVENT = 160,
    X_PM1A_CONTROL = 172,
    X_PM1B_CONTROL = 184,
    X_PM_TIMER = 208,
    LENGTH_3 = 244, /* versions 3 and 4 */
    SLEEP_CONTROL = 244,
    SLEEP_STATUS = 256,
    LENGTH_5 = 268,
    LENGTH_6 = 276,

    RESET_SUPPORTED = 1 << 10,
    HARDWARE_REDUCED = 1 << 20,
    FLAGS_KNOWN = (1 << 24) - 1,

    REGISTER_LENGTH = 12,

    FACS_LENGTH = 64,
};

struct reader {
    const struct acpi_table *table;
    struct acpi_remarks *remarks;
};

static bool has(const struct reader *reader, uint32_t offset, uint32_t size) {
    return reader->table->length >= offset + size;
}

static void check_register(const struct reader *reader, const struct acpi_register *found, uint32_t offset) {
    if (found->space > ACPI_IN_PCI)
        remark_in(reader->remarks, ACPI_VALUE, reader->table, offset);
    /* Below 1 MiB is ordinary memory. Real tables have the port 0xcf9 there and call it memory. */
    else if ((found->space == ACPI_IN_PORTS && found->address > UINT16_MAX) ||
             (found->space == ACPI_IN_MEMORY && found->address < 0x100000))
        remark_in(reader->remarks, ACPI_BAD_ADDRESS, reader->table, offset);
}

static struct acpi_register new_register(const struct reader *reader, uint32_t offset) {
    struct acpi_register found = {0};
    if (has(reader, offset, REGISTER_LENGTH))
        found = get_register(reader->table->bytes + offset);
    if (found.address == 0)
        return (struct acpi_register){0};
    check_register(reader, &found, offset);
    return found;
}

/* A register that is there twice: an old field with a port and its length in bytes elsewhere, and a new one.
 */
static struct acpi_register old_or_new(const struct reader *reader, uint32_t old_at, uint32_t length_at,
                                       uint32_t new_at) {
    const uint8_t *bytes = reader->table->bytes;
    struct acpi_register found = new_register(reader, new_at);
    struct acpi_register old = {.address = get32(bytes + old_at), .space = ACPI_IN_PORTS};
    unsigned width = bytes[length_at] * 8u;
    old.width = (uint8_t)(width > UINT8_MAX ? UINT8_MAX : width);
    if (found.address == 0 && old.address == 0)
        return found;
    if (found.address == 0) {
        check_register(reader, &old, old_at);
        return old;
    }
    if (old.address != 0 &&
        (old.address != found.address || old.space != found.space || old.width != found.width))
        remark_in(reader->remarks, ACPI_DIFFERENT, reader->table, new_at);
    return found;
}

/* The same for the address of a table. */
static void two_addresses(const struct reader *reader, uint32_t old_at, uint32_t new_at, uint64_t out[2]) {
    uint64_t short_one = get32(reader->table->bytes + old_at);
    uint64_t long_one = has(reader, new_at, 8) ? get64(reader->table->bytes + new_at) : 0;
    out[0] = long_one != 0 ? long_one : short_one;
    out[1] = short_one != out[0] ? short_one : 0;
    if (out[1] != 0)
        remark_in(reader->remarks, ACPI_DIFFERENT, reader->table, new_at);
}

static uint32_t length_of(uint8_t version) {
    if (version < 3)
        return LENGTH_1;
    if (version < 5)
        return LENGTH_3;
    return version == 5 ? LENGTH_5 : LENGTH_6;
}

bool acpi_read_fadt(const struct acpi_table *table, struct acpi_fadt *fadt, struct acpi_remarks *remarks) {
    const uint8_t *bytes = table->bytes;
    struct reader reader = {.table = table, .remarks = remarks};
    *fadt = (struct acpi_fadt){.address = table->address};
    if (table->length < length_of(table->revision))
        remark_in(remarks, ACPI_SHORT, table, 4);
    if (table->length < LENGTH_1)
        return false;

    two_addresses(&reader, FACS_ADDRESS, X_FACS_ADDRESS, fadt->facs);
    two_addresses(&reader, DSDT_ADDRESS, X_DSDT_ADDRESS, fadt->dsdt);
    fadt->sci = get16(bytes + SCI);
    fadt->smi_command = get32(bytes + SMI_COMMAND);
    if (fadt->smi_command > UINT16_MAX)
        remark_in(remarks, ACPI_BAD_ADDRESS, table, SMI_COMMAND);
    fadt->acpi_enable = bytes[ACPI_ENABLE];
    fadt->acpi_disable = bytes[ACPI_DISABLE];
    fadt->boot_architecture = get16(bytes + BOOT_ARCHITECTURE);
    fadt->flags = get32(bytes + FLAGS);
    /* The flag exists from version 5 on. Believed in an older table, it would hide the PM1 registers, the
       only ones there that switch the machine off. */
    bool reduced = fadt->flags & HARDWARE_REDUCED;
    fadt->hardware_reduced = reduced && table->revision >= 5;
    if (fadt->flags & ~(uint32_t)FLAGS_KNOWN || reduced != fadt->hardware_reduced)
        remark_in(remarks, ACPI_RESERVED, table, FLAGS);

    fadt->pm1a_event = old_or_new(&reader, PM1A_EVENT, PM1_EVENT_LENGTH, X_PM1A_EVENT);
    fadt->pm1b_event = old_or_new(&reader, PM1B_EVENT, PM1_EVENT_LENGTH, X_PM1B_EVENT);
    fadt->pm1a_control = old_or_new(&reader, PM1A_CONTROL, PM1_CONTROL_LENGTH, X_PM1A_CONTROL);
    fadt->pm1b_control = old_or_new(&reader, PM1B_CONTROL, PM1_CONTROL_LENGTH, X_PM1B_CONTROL);
    fadt->pm_timer = old_or_new(&reader, PM_TIMER, PM_TIMER_LENGTH, X_PM_TIMER);
    fadt->sleep_control = new_register(&reader, SLEEP_CONTROL);
    fadt->sleep_status = new_register(&reader, SLEEP_STATUS);
    /* Without one of these the machine cannot be switched off. */
    if (fadt->hardware_reduced && fadt->sleep_control.address == 0)
        remark_in(remarks, ACPI_NO_ADDRESS, table, SLEEP_CONTROL);
    if (!fadt->hardware_reduced && fadt->pm1a_control.address == 0)
        remark_in(remarks, ACPI_NO_ADDRESS, table, PM1A_CONTROL);

    fadt->reset = new_register(&reader, RESET);
    if (has(&reader, RESET_VALUE, 1))
        fadt->reset_value = bytes[RESET_VALUE];
    fadt->can_reset = fadt->flags & RESET_SUPPORTED && fadt->reset.address != 0;
    if (fadt->flags & RESET_SUPPORTED) {
        if (fadt->reset.address == 0)
            remark_in(remarks, ACPI_NO_ADDRESS, table, RESET);
        else if (fadt->reset.width != 8 || fadt->reset.offset != 0)
            remark_in(remarks, ACPI_VALUE, table, RESET);
    }
    return true;
}

bool acpi_find_dsdt(const struct memory *memory, const struct acpi_fadt *fadt, struct acpi_table *dsdt,
                    struct acpi_remarks *remarks) {
    if (fadt->dsdt[0] == 0) {
        acpi_remark(remarks, ACPI_NO_ADDRESS, "FACP", fadt->address, DSDT_ADDRESS);
        return false;
    }
    return acpi_load(memory, fadt->dsdt[0], "DSDT", dsdt, remarks) ||
           (fadt->dsdt[1] != 0 && acpi_load(memory, fadt->dsdt[1], "DSDT", dsdt, remarks));
}

static bool read_facs(const struct memory *memory, uint64_t address, struct acpi_facs *facs,
                      struct acpi_remarks *remarks) {
    const uint8_t *bytes = acpi_view(memory, address, FACS_LENGTH);
    if (!bytes) {
        acpi_remark(remarks, ACPI_UNREADABLE, "FACS", address, 0);
        return false;
    }
    if (bytes[0] != 'F' || bytes[1] != 'A' || bytes[2] != 'C' || bytes[3] != 'S') {
        acpi_remark(remarks, ACPI_SIGNATURE, "FACS", address, 0);
        return false;
    }
    facs->address = address;
    facs->length = get32(bytes + 4);
    facs->flags = get32(bytes + 20);
    facs->version = bytes[32];
    if (facs->length < FACS_LENGTH) {
        acpi_remark(remarks, ACPI_SHORT, "FACS", address, 4);
        return false;
    }
    if (address % 64 != 0)
        acpi_remark(remarks, ACPI_BAD_ADDRESS, "FACS", address, 0);
    return true;
}

bool acpi_find_facs(const struct memory *memory, const struct acpi_fadt *fadt, struct acpi_facs *facs,
                    struct acpi_remarks *remarks) {
    if (fadt->facs[0] == 0) {
        if (!fadt->hardware_reduced)
            acpi_remark(remarks, ACPI_NO_ADDRESS, "FACP", fadt->address, FACS_ADDRESS);
        return false;
    }
    return read_facs(memory, fadt->facs[0], facs, remarks) ||
           (fadt->facs[1] != 0 && read_facs(memory, fadt->facs[1], facs, remarks));
}
