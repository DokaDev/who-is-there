/* SPDX-License-Identifier: GPL-2.0-or-later */
/* What the loader hands over, see docs/boot-info.md in uefi-elf-loader. */
#ifndef KERNEL_BOOT_INFO_H
#define KERNEL_BOOT_INFO_H

#include <stddef.h>
#include <stdint.h>

struct boot_info {
    uint64_t magic;
    uint16_t major, minor;
    uint32_t total_size;
    uint64_t flags;
    uint64_t hhdm_offset;
    uint64_t memmap_addr, memmap_count, memmap_stride;
    uint64_t fb_addr, fb_size;
    uint32_t fb_width, fb_height, fb_pitch;
    uint16_t fb_bpp, reserved0;
    uint32_t fb_red_mask, fb_green_mask, fb_blue_mask, reserved1;
    uint64_t rsdp_addr;
    uint64_t kernel_phys_base, kernel_virt_base, kernel_size;
    uint64_t efi_system_table, efi_memmap_addr, efi_memmap_size;
    uint32_t efi_desc_size, efi_desc_version;
};
static_assert(sizeof(struct boot_info) == 168);
static_assert(offsetof(struct boot_info, hhdm_offset) == 24);
static_assert(offsetof(struct boot_info, fb_addr) == 56);
static_assert(offsetof(struct boot_info, fb_bpp) == 84);
static_assert(offsetof(struct boot_info, rsdp_addr) == 104);
static_assert(offsetof(struct boot_info, efi_system_table) == 136);

enum region_kind : uint32_t {
    REGION_RESERVED,
    REGION_USABLE,
    REGION_BOOTLOADER_RECLAIMABLE,
    REGION_KERNEL,
    REGION_ACPI_RECLAIMABLE,
    REGION_ACPI_NVS,
    REGION_EFI_RUNTIME,
    REGION_UNUSABLE,
};

struct memory_region {
    uint64_t base, length;
    uint32_t kind, reserved;
};
static_assert(sizeof(struct memory_region) == 24);

/* Panics if the loader speaks another version. */
void boot_info_check(const struct boot_info *info);

#endif
