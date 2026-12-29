/* SPDX-License-Identifier: GPL-2.0-or-later */
/* For the fuzzer that comes with the compiler. The input is a machine:

     1 byte     bit 0: make all checksums right, bit 1: an RSDP of version 0 without an XSDT
     1 byte     how many tables, at most 8
     for each   2 bytes length, that many bytes
     the rest   5 bytes each: which piece of memory, 2 bytes where in it, how many bytes (1 to 4), the value

   Beside the sanitizers this looks at what has to be true for every input. tests/seeds.py makes the first
   inputs out of the tables of QEMU. */

#include "fake.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MUST(condition)                                                                                      \
    do {                                                                                                     \
        if (!(condition)) {                                                                                  \
            fprintf(stderr, "fuzz: not so: %s\n", #condition);                                               \
            abort();                                                                                         \
        }                                                                                                    \
    } while (0)

static struct everything all;

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

static void look_at_results(const struct fake *fake) {
    /* Each name in the root table is looked at twice at most, everything else has a fixed number. */
    uint32_t largest = 0;
    for (uint32_t i = 0; i < fake->piece_count; i++) {
        if (fake->pieces[i].size > largest)
            largest = fake->pieces[i].size;
    }
    MUST(fake->view_count <= largest / 4 * 2 + 16);

    if (all.remarks.count == 0) {
        MUST(all.have_tables && all.tables.root.sum_right);
        for (uint32_t i = 0; i < all.tables.count && i < all.tables.room; i++)
            MUST(all.table_list[i].sum_right);
        MUST(!all.have_fadt || all.have_dsdt);
        MUST(!all.have_fadt || all.have_facs || all.fadt.hardware_reduced);
    }
    if (all.have_madt) {
        for (uint32_t i = 0; i < all.madt.cpu_count && i < all.madt.cpu_room; i++) {
            MUST(all.cpus[i].in_apic || all.cpus[i].in_x2apic);
            for (uint32_t k = 0; k < i; k++)
                MUST(all.cpus[k].apic_id != all.cpus[i].apic_id);
        }
    }
    if (all.have_mcfg) {
        for (uint32_t i = 0; i < all.mcfg.count && i < all.mcfg.room; i++)
            MUST(all.ranges[i].address != 0 && all.ranges[i].first_bus <= all.ranges[i].last_bus);
    }
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    struct file files[8];
    uint8_t bytes[8][4096];
    uint32_t file_count = 0;
    struct fake fake;
    if (size < 2)
        return -1;
    uint8_t flags = data[0];
    uint32_t wanted = data[1] % 9;
    size_t at = 2;
    while (file_count < wanted && size - at >= 2) {
        size_t length = data[at] | (size_t)data[at + 1] << 8;
        at += 2;
        if (length > size - at)
            length = size - at;
        if (length > sizeof bytes[0])
            length = sizeof bytes[0];
        memcpy(bytes[file_count], data + at, length);
        files[file_count] = (struct file){.name = "", .bytes = bytes[file_count], .size = (uint32_t)length};
        file_count++;
        at += length;
    }
    fake_start(&fake);
    fake_machine(&fake, files, file_count, flags & 2);
    for (; size - at >= 5; at += 5) {
        struct piece *piece = &fake.pieces[data[at] % fake.piece_count];
        uint32_t where = data[at + 1] | (uint32_t)data[at + 2] << 8;
        for (uint32_t i = 0; i <= data[at + 3] % 4u; i++) {
            if (where + i < piece->size)
                piece->bytes[where + i] = data[at + 4];
        }
    }
    if (flags & 1) {
        for (uint32_t i = 0; i < fake.piece_count; i++) {
            struct piece *piece = &fake.pieces[i];
            if (piece->address == MACHINE_RSDP)
                repair_sums("RSDP", piece->bytes, piece->size);
            else if (piece->size < 4 || memcmp(piece->bytes, "FACS", 4) != 0)
                repair_sums("", piece->bytes, piece->size);
        }
    }
    uint64_t first = read_and_hash(&fake, &all);
    look_at_results(&fake);
    /* The library keeps nothing: a second time gives the same. */
    uint32_t remarks = all.remarks.count;
    fake_forget(&fake);
    MUST(read_and_hash(&fake, &all) == first && all.remarks.count == remarks);
    fake_end(&fake);
    return 0;
}
