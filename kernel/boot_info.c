/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "boot_info.h"

#include "print.h"

void boot_info_check(const struct boot_info *info) {
    if (info->magic != 0xeea6e7b41e726fd4)
        panic("boot info: magic is %lx", info->magic);
    if (info->major != 0)
        panic("boot info: major version is %u", info->major);
    if (info->total_size < sizeof *info)
        panic("boot info: only %u bytes", info->total_size);
    if (info->memmap_stride < sizeof(struct memory_region) || info->memmap_stride % 8 != 0)
        panic("boot info: %lu bytes from region to region", info->memmap_stride);
}
