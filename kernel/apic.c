/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "apic.h"

#include "clock.h"
#include "cpu.h"
#include "physical.h"
#include "print.h"

enum : uint32_t {
    MSR_BASE = 0x1b,
    BASE_X2 = 1 << 10,
    BASE_ON = 1 << 11,

    ID = 0x20,
    COMMAND_LOW = 0x300,
    COMMAND_HIGH = 0x310,
    COMMAND_WAITING = 1 << 12,
    COMMAND_ALL_OTHERS = 3 << 18,

    MSR_X2 = 0x800, /* plus the offset / 16 */
};

static volatile uint8_t *registers;

static uint32_t read(uint32_t offset) { return *(volatile uint32_t *)(registers + offset); }
static void write(uint32_t offset, uint32_t value) { *(volatile uint32_t *)(registers + offset) = value; }

uint64_t apic_init(void) {
    uint64_t base = read_msr(MSR_BASE);
    if (!(base & BASE_ON))
        panic("the local interrupt controller is off: %lx", base);
    uint64_t address = base & 0x000ffffffffff000;
    registers = physical_map_device(address, 4096);
    return address;
}

/* Of the CPU that asks: the others may differ. */
bool apic_is_x2(void) { return read_msr(MSR_BASE) & BASE_X2; }

bool apic_use_x2(void) {
    if (!(cpuid(1, 0).c & 1 << 21))
        return false;
    write_msr(MSR_BASE, read_msr(MSR_BASE) | BASE_X2);
    return true;
}

uint32_t apic_id(void) {
    if (apic_is_x2())
        return (uint32_t)read_msr(MSR_X2 + (ID >> 4));
    return read(ID) >> 24;
}

static bool wait_until_sent(void) {
    const uint64_t begin = read_tsc(), limit = clock_ticks(100000);
    while (read(COMMAND_LOW) & COMMAND_WAITING)
        if (read_tsc() - begin > limit)
            return false;
    return true;
}

static bool send(uint32_t id, uint32_t command) {
    if (apic_is_x2()) {
        write_msr(MSR_X2 + (COMMAND_LOW >> 4), (uint64_t)id << 32 | command);
        return true;
    }
    if (!wait_until_sent())
        return false;
    write(COMMAND_HIGH, id << 24);
    write(COMMAND_LOW, command);
    return wait_until_sent();
}

bool apic_call(uint32_t id, uint32_t what) {
    /* 255 would be everybody, this CPU too. */
    if (!apic_is_x2() && id >= 255)
        return false;
    return send(id, what);
}

bool apic_call_all_others(uint32_t what) { return send(0, COMMAND_ALL_OTHERS | what); }
