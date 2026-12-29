/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "physical.h"

#include <stddef.h>

#include "cpu.h"
#include "print.h"

enum : uint64_t {
    PAGE = 4096,
    LARGE_PAGE = 2 << 20,
    TOP_ENTRY = 1ull << 39, /* what one entry of the top table covers */

    PRESENT = 1 << 0,
    WRITABLE = 1 << 1,
    WRITE_THROUGH = 1 << 3,
    UNCACHED = 1 << 4,
    LARGE = 1 << 7,
    NO_EXECUTE = 1ull << 63,
    ADDRESS = 0x000ffffffffff000,
    /* Entry 3 of the PAT: both bits set, the third one 0. */
    DEVICE = PRESENT | WRITABLE | WRITE_THROUGH | UNCACHED | NO_EXECUTE,
};

/* 256 MiB in large pages take three tables. */
enum { TABLES = 32 };

static const struct boot_info *boot;
static uint64_t low_taken = PAGE;

alignas(4096) static uint64_t tables[TABLES][512];
static unsigned tables_used;
static uint64_t window, window_end; /* virtual addresses for devices that are still free */

static const struct memory_region *region(uint64_t i) {
    return physical_pointer(boot->memmap_addr + i * boot->memmap_stride);
}

void *physical_pointer(uint64_t address) { return (void *)(boot->hhdm_offset + address); }

uint64_t physical_of_image(const void *place) {
    return (uint64_t)place - boot->kernel_virt_base + boot->kernel_phys_base;
}

static const struct memory_region *find(uint64_t address) {
    for (uint64_t i = 0; i < boot->memmap_count; i++) {
        const struct memory_region *r = region(i);
        if (address >= r->base && address - r->base < r->length)
            return r;
    }
    return nullptr;
}

bool physical_kind(uint64_t address, uint32_t *kind) {
    const struct memory_region *r = find(address);
    if (!r)
        return false;
    *kind = r->kind;
    return true;
}

const char *physical_kind_name(uint32_t kind) {
    static const char *const names[] = {"Reserved",   "Usable",          "BootloaderReclaimable",
                                        "Kernel",     "AcpiReclaimable", "AcpiNvs",
                                        "EfiRuntime", "Unusable"};
    return kind < sizeof names / sizeof *names ? names[kind] : "Reserved";
}

static bool is_mapped(uint32_t kind) {
    switch (kind) {
    case REGION_USABLE:
    case REGION_BOOTLOADER_RECLAIMABLE:
    case REGION_KERNEL:
    case REGION_ACPI_RECLAIMABLE:
    case REGION_ACPI_NVS:
    case REGION_EFI_RUNTIME:
        return true;
    default:
        return false;
    }
}

bool physical_can_be_device(uint64_t address, uint64_t size) {
    const uint64_t limit = 1ull << (cpuid(0x80000008, 0).a & 0xff);
    if (address >= limit || size > limit - address)
        return false;
    for (uint64_t i = 0; i < boot->memmap_count; i++) {
        const struct memory_region *r = region(i);
        if (is_mapped(r->kind) && r->base < address + size && address < r->base + r->length)
            return false;
    }
    return true;
}

static const uint8_t *view(void *, uint64_t address, uint64_t size) {
    if (size == 0 || address + size < address)
        return nullptr;
    /* A table may go on in the next region. */
    for (uint64_t at = address, end = address + size; at < end;) {
        const struct memory_region *r = find(at);
        if (!r || !is_mapped(r->kind))
            return nullptr;
        at = r->base + r->length;
    }
    return physical_pointer(address);
}

const struct memory physical_memory = {view, nullptr};

uint64_t physical_take_low(uint64_t size, uint64_t limit) {
    size = (size + PAGE - 1) & ~(PAGE - 1);
    for (uint64_t i = 0; i < boot->memmap_count; i++) {
        const struct memory_region *r = region(i);
        uint64_t start = r->base > low_taken ? r->base : low_taken;
        uint64_t end = r->base + r->length < limit ? r->base + r->length : limit;
        if (r->kind == REGION_USABLE && start < end && end - start >= size) {
            low_taken = start + size;
            return start;
        }
    }
    return 0;
}

static uint64_t *next_table(uint64_t *entry) {
    if (!(*entry & PRESENT)) {
        if (tables_used == TABLES)
            panic("no page table left for devices");
        *entry = physical_of_image(tables[tables_used++]) | PRESENT | WRITABLE;
    }
    return (uint64_t *)((*entry & ADDRESS) - boot->kernel_phys_base + boot->kernel_virt_base);
}

volatile void *physical_map_device(uint64_t address, uint64_t size) {
    uint64_t first = address & ~(PAGE - 1);
    uint64_t left = (address + size - first + PAGE - 1) & ~(PAGE - 1);
    /* The same place within a large page, so that large pages can be used where they fit. */
    window = ((window + LARGE_PAGE - 1) & ~(LARGE_PAGE - 1)) + (first & (LARGE_PAGE - 1));
    if (left > window_end - window)
        panic("no addresses left for devices");
    volatile uint8_t *result = (volatile uint8_t *)(window + (address - first));

    uint64_t *top = physical_pointer(read_cr3() & ADDRESS);
    while (left) {
        uint64_t *upper = next_table(&top[window >> 39 & 511]);
        uint64_t *middle = next_table(&upper[window >> 30 & 511]);
        uint64_t *entry = &middle[window >> 21 & 511];
        uint64_t step = LARGE_PAGE;
        if (window % LARGE_PAGE == 0 && left >= LARGE_PAGE) {
            *entry = first | DEVICE | LARGE;
        } else {
            step = PAGE;
            next_table(entry)[window >> 12 & 511] = first | DEVICE;
        }
        /* None of these addresses was mapped before, so there is nothing old to throw away. */
        first += step;
        window += step;
        left -= step;
    }
    return result;
}

void physical_init(const struct boot_info *info) {
    boot = info;
    if ((read_msr(0x277) >> 24 & 7) != 0)
        panic("entry 3 of the PAT is not uncached: %lx", read_msr(0x277));
    /* The loader leaves the upper half empty but for the direct map and the kernel. */
    const uint64_t *top = physical_pointer(read_cr3() & ADDRESS);
    for (unsigned i = 510; i >= 256; i--) {
        if (top[i] & PRESENT)
            continue;
        window = 0xffff000000000000 | (uint64_t)i << 39;
        window_end = window + TOP_ENTRY;
        return;
    }
    panic("no room for devices in the upper half");
}
