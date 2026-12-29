/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "power.h"

#include "clock.h"
#include "cpu.h"
#include "physical.h"

enum : uint16_t {
    /* PM1 status */
    WAKE = 1 << 15,
    /* PM1 control */
    ACPI_ON = 1 << 0,
    SLEEP_TYPE = 7 << 10,
    SLEEP = 1 << 13,
};

static const char *const still_on = "nothing happened";

/* Ports and memory, 8 or 16 bits. A register in the memory of a device is mapped each time it is used, which
   is a few times in the life of a kernel. */
static bool can_use(const struct acpi_register *r) {
    if (r->address == 0 || r->offset != 0)
        return false;
    if (r->space == ACPI_IN_PORTS)
        return r->address <= UINT16_MAX;
    return r->space == ACPI_IN_MEMORY && physical_can_be_device(r->address, 2);
}

static uint16_t read16(const struct acpi_register *r) {
    if (r->space == ACPI_IN_PORTS)
        return in16((uint16_t)r->address);
    return *(volatile uint16_t *)physical_map_device(r->address, 2);
}

static void write16(const struct acpi_register *r, uint16_t value) {
    if (r->space == ACPI_IN_PORTS)
        out16((uint16_t)r->address, value);
    else
        *(volatile uint16_t *)physical_map_device(r->address, 2) = value;
}

static void write8(const struct acpi_register *r, uint8_t value) {
    if (r->space == ACPI_IN_PORTS)
        out8((uint16_t)r->address, value);
    else
        *(volatile uint8_t *)physical_map_device(r->address, 1) = value;
}

/* Until then the registers belong to the firmware. */
static bool turn_acpi_on(const struct acpi_fadt *fadt) {
    if (read16(&fadt->pm1a_control) & ACPI_ON)
        return true;
    if (fadt->smi_command == 0 || fadt->smi_command > UINT16_MAX || fadt->acpi_enable == 0)
        return false;
    out8((uint16_t)fadt->smi_command, fadt->acpi_enable);
    for (int ms = 0; ms < 3000; ms++) {
        if (read16(&fadt->pm1a_control) & ACPI_ON)
            return true;
        clock_wait(1000);
    }
    return false;
}

const char *power_off(const struct acpi_fadt *fadt, uint8_t type_a, uint8_t type_b) {
    if (fadt->hardware_reduced)
        return "the machine has other registers than PM1";
    const struct acpi_register *a = &fadt->pm1a_control, *b = &fadt->pm1b_control;
    if (!can_use(a) || (b->address && !can_use(b)))
        return "the control register cannot be used";
    if (!turn_acpi_on(fadt))
        return "ACPI cannot be turned on";
    /* A wake that is still noted would end the sleep at once. Writing 1 clears it. */
    if (can_use(&fadt->pm1a_event))
        write16(&fadt->pm1a_event, WAKE);
    if (can_use(&fadt->pm1b_event))
        write16(&fadt->pm1b_event, WAKE);
    /* First the kind of sleep, then the same with the bit that begins it. */
    const uint16_t value_a = (uint16_t)((read16(a) & ~(SLEEP_TYPE | SLEEP)) | (type_a & 7) << 10);
    const uint16_t value_b =
        (uint16_t)((b->address ? read16(b) & ~(SLEEP_TYPE | SLEEP) : 0) | (type_b & 7) << 10);
    write16(a, value_a);
    if (b->address)
        write16(b, value_b);
    write16(a, value_a | SLEEP);
    if (b->address)
        write16(b, value_b | SLEEP);
    clock_wait(1000000);
    return still_on;
}

const char *power_reset(const struct acpi_fadt *fadt) {
    if (!fadt->can_reset)
        return "the table says that there is no register for it";
    if (!can_use(&fadt->reset))
        return "the register cannot be used";
    write8(&fadt->reset, fadt->reset_value);
    clock_wait(1000000);
    return still_on;
}
