/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "cpus.h"

#include <stdatomic.h>
#include <stddef.h>

#include "apic.h"
#include "clock.h"
#include "cpu.h"
#include "exceptions.h"
#include "physical.h"
#include "print.h"

/* In the page below 1 MiB, see others.S. */
struct others_start {
    _Atomic uint32_t arrived;
    uint32_t low_cr3, cr0, cr4;
    uint64_t cr3, entry;
    uint32_t jump32;
    uint16_t jump32_segment, unused;
    uint32_t jump64;
    uint16_t jump64_segment;
    uint16_t gdt_limit;
    uint32_t gdt_base;
};
static_assert(offsetof(struct others_start, low_cr3) == 4);
static_assert(offsetof(struct others_start, cr0) == 8);
static_assert(offsetof(struct others_start, cr4) == 12);
static_assert(offsetof(struct others_start, cr3) == 16);
static_assert(offsetof(struct others_start, entry) == 24);
static_assert(offsetof(struct others_start, jump32) == 32);
static_assert(offsetof(struct others_start, jump64) == 40);
static_assert(offsetof(struct others_start, gdt_limit) == 46);
static_assert(OTHERS_MOST == 256); /* in others.S too */

enum : uint32_t { PAGE = 4096, START = 2048, GDT = 3072, LOW_PAGES = 4 };

extern const uint8_t others_code[], others_code32[], others_code64[], others_code_end[];
void others_entry(void);
[[noreturn]] void others_main(uint32_t ticket);

_Atomic uint32_t others_tickets;
alignas(16) uint8_t others_stacks[OTHERS_MOST][4096];

static struct cpu_numbers reports[OTHERS_MOST];
static struct cpu_state states[OTHERS_MOST];
static _Atomic uint32_t reported;
static uint64_t low;
static struct others_start *start;
static uint64_t late_us;

struct cpu_numbers cpu_read_numbers(void) {
    const uint32_t last = cpuid(0, 0).a, last_extended = cpuid(0x80000000, 0).a;
    struct cpu_numbers n = {.leaf_1 = cpuid(1, 0).b >> 24, .apic = apic_id(), .x2 = apic_is_x2()};
    /* A leaf without a level says nothing. */
    struct cpuid leaf = last >= 0x0b ? cpuid(0x0b, 0) : (struct cpuid){};
    n.has_b = leaf.b & 0xffff;
    n.leaf_b = leaf.d;
    leaf = last >= 0x1f ? cpuid(0x1f, 0) : (struct cpuid){};
    n.has_1f = leaf.b & 0xffff;
    n.leaf_1f = leaf.d;
    n.has_8000001e = last_extended >= 0x8000001e && cpuid(0x80000001, 0).c & 1 << 22;
    n.leaf_8000001e = n.has_8000001e ? cpuid(0x8000001e, 0).a : 0;
    return n;
}

uint32_t cpu_number(const struct cpu_numbers *n) {
    return n->has_1f ? n->leaf_1f : n->has_b ? n->leaf_b : n->has_8000001e ? n->leaf_8000001e : n->leaf_1;
}

static struct cpu_state read_state(void) {
    return (struct cpu_state){read_cr0(), read_cr3(), read_cr4(), read_msr(0xc0000080), read_msr(0x277)};
}

void others_main(uint32_t ticket) {
    exceptions_init_other();
    if (late_us)
        clock_wait(late_us);
    reports[ticket] = cpu_read_numbers();
    states[ticket] = read_state();
    atomic_fetch_add(&reported, 1);
    for (;;)
        __asm__ volatile("cli; hlt");
}

bool cpus_prepare(void) {
    /* The number of the page goes into the message. A0h to BFh are reserved: MP specification 1.4, B.4.2. */
    low = physical_take_low(LOW_PAGES * PAGE, 0xa0000);
    if (!low)
        return false;
    uint8_t *page = physical_pointer(low);
    for (uint32_t i = 0; i < LOW_PAGES * PAGE; i++)
        page[i] = 0;
    const uint32_t length = (uint32_t)(others_code_end - others_code);
    if (length > START)
        panic("the first code of the other CPUs has %u bytes", length);
    for (uint32_t i = 0; i < length; i++)
        page[i] = others_code[i];

    /* Their first tables: the lowest 2 MiB where they are, and the upper half of this CPU. The real tables
       may lie above 4 GiB, where CR3 cannot point to before the CPU has 64 bits. */
    uint64_t *tables = (uint64_t *)(page + PAGE);
    const uint64_t *top = physical_pointer(read_cr3() & 0x000ffffffffff000);
    for (int i = 256; i < 512; i++)
        tables[i] = top[i];
    tables[0] = (low + 2 * PAGE) | 3;
    tables[512] = (low + 3 * PAGE) | 3;
    tables[1024] = 0x83;

    uint64_t *gdt = (uint64_t *)(page + GDT);
    gdt[1] = 0x00af9b000000ffff; /* 64 bits */
    gdt[2] = 0x00cf93000000ffff;
    gdt[3] = 0x00cf9b000000ffff; /* 32 bits */

    start = (struct others_start *)(page + START);
    *start = (struct others_start){
        .low_cr3 = (uint32_t)low + PAGE,
        .cr0 = (uint32_t)read_cr0(),
        .cr4 = (uint32_t)read_cr4(),
        .cr3 = read_cr3(),
        .entry = (uint64_t)others_entry,
        .jump32 = (uint32_t)low + (uint32_t)(others_code32 - others_code),
        .jump32_segment = 0x18,
        .jump64 = (uint32_t)low + (uint32_t)(others_code64 - others_code),
        .jump64_segment = 0x08,
        .gdt_limit = 4 * 8 - 1,
        .gdt_base = (uint32_t)low + GDT,
    };
    return true;
}

static bool send(bool all, uint32_t id, uint32_t what) {
    return all ? apic_call_all_others(what) : apic_call(id, what);
}

static struct cpu_call call(bool all, uint32_t id, uint32_t expected, uint64_t wait_us, uint64_t limit_us) {
    /* Before INIT and not after the wait: QEMU without KVM keeps the second start of the last call for a CPU
       that had already begun, and INIT then lets it begin at once. */
    atomic_store(&reported, 0);
    atomic_store(&others_tickets, 0);
    atomic_store(&start->arrived, 0);
    struct cpu_call result = {};
    const uint32_t begin_at_page = APIC_START | (uint32_t)(low / PAGE);
    const uint64_t begin = read_tsc(), limit = clock_ticks(limit_us);
    result.sent = send(all, id, APIC_INIT);
    clock_wait(wait_us);
    result.start = read_tsc() - begin;
    result.sent = result.sent && send(all, id, begin_at_page);
    clock_wait(200);
    /* One that has already begun does not listen to a second one. */
    result.sent = result.sent && send(all, id, begin_at_page);
    for (;;) {
        const uint64_t now = read_tsc() - begin;
        const uint32_t count = atomic_load(&reported);
        if (count != result.reported) {
            result.reported = count;
            result.last = now;
        }
        if (count >= expected || now > limit)
            break;
        pause();
    }
    result.arrived = atomic_load(&start->arrived);
    /* Whoever comes later would take a place, a stack and a line in the list of the next call. */
    if (result.reported < expected) {
        send(all, id, APIC_INIT);
        clock_wait(CPUS_AFTER_INIT);
    }
    return result;
}

struct cpu_call cpus_call_all(uint32_t expected, uint64_t wait_us, uint64_t limit_us) {
    return call(true, 0, expected, wait_us, limit_us);
}

struct cpu_call cpus_call_one(uint32_t id, uint64_t wait_us, uint64_t limit_us) {
    return call(false, id, 1, wait_us, limit_us);
}

void cpus_set_late(uint64_t us) { late_us = us; }

const struct cpu_numbers *cpus_reported(uint32_t i) { return &reports[i]; }

bool cpus_has_same_state(uint32_t i) {
    const struct cpu_state own = read_state(), *other = &states[i];
    return own.cr0 == other->cr0 && own.cr3 == other->cr3 && own.cr4 == other->cr4 &&
           own.efer == other->efer && own.pat == other->pat;
}
