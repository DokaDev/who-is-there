/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Physical memory: what the memory map says about it, what of it may be read, and registers of devices. */
#ifndef KERNEL_PHYSICAL_H
#define KERNEL_PHYSICAL_H

#include <stdbool.h>
#include <stdint.h>

#include "boot_info.h"
#include "memory.h"

void physical_init(const struct boot_info *info);

/* Kind of the region with this address. False if no region has it. */
bool physical_kind(uint64_t address, uint32_t *kind);
const char *physical_kind_name(uint32_t kind);

/* False if a byte of the range is in a region that the map calls memory, or beyond what the CPU can address.
   For addresses that a table says are registers. */
bool physical_can_be_device(uint64_t address, uint64_t size);

/* For the library: only what the loader has mapped, never registers of a device. */
extern const struct memory physical_memory;

/* Memory that the map calls usable, below `limit`, aligned to a page. Never page 0, never given twice. 0 if
   there is none. */
uint64_t physical_take_low(uint64_t size, uint64_t limit);
void *physical_pointer(uint64_t address);

/* Physical address of something in the image of the kernel. */
uint64_t physical_of_image(const void *place);

/* Maps registers of a device, uncached. The mapping stays. */
volatile void *physical_map_device(uint64_t address, uint64_t size);

#endif
