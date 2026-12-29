/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef WHO_MEMORY_H
#define WHO_MEMORY_H

#include <stdint.h>

/* What the library may see of physical memory. Returns a pointer to exactly `size` bytes, or NULL if any
   byte of the range may not be read. What was returned stays as it is while the library is in use. */
struct memory {
    const uint8_t *(*view)(void *context, uint64_t address, uint64_t size);
    void *context;
};

#endif
