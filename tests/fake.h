/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef TESTS_FAKE_H
#define TESTS_FAKE_H

/* Physical memory that is played: a few pieces with nothing between them. Every view is an allocation of its
   own of exactly the size that was asked for, so that the sanitizer reports each access outside. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../src/acpi.h"

#define FAKE_PIECES 48

struct piece {
    uint64_t address;
    uint32_t size;
    uint8_t *bytes;
};

struct fake {
    struct memory memory;
    struct piece pieces[FAKE_PIECES];
    uint32_t piece_count;
    void **views;
    uint32_t view_count;
    uint32_t view_room;
    uint64_t viewed; /* bytes in all views since the last fake_forget */
};

void fake_start(struct fake *fake);
void fake_end(struct fake *fake);
/* The bytes are copied. The result may be changed until the piece is added to or the memory ends. */
uint8_t *fake_add(struct fake *fake, uint64_t address, const void *bytes, uint32_t size);
struct piece *fake_piece(struct fake *fake, uint64_t address);
void fake_forget(struct fake *fake); /* frees all views */

/* Sets the byte at `at` so that `length` bytes add up to 0. */
void set_sum(uint8_t *bytes, uint32_t length, uint32_t at);
/* All checksums of a table right again, as far as the length in it allows it. "RSDP" has two. */
void repair_sums(const char *name, uint8_t *bytes, uint32_t size);
void put32(uint8_t *at, uint32_t value);
void put64(uint8_t *at, uint64_t value);
uint32_t get32_at(const uint8_t *at);

/* A table with a header, a length and a right checksum around `body`. */
uint8_t *fake_table(struct fake *fake, uint64_t address, const char *signature, uint8_t revision,
                    const void *body, uint32_t body_size);

struct file {
    const char *name;
    uint8_t *bytes;
    uint32_t size;
};

bool file_read(struct file *file, const char *path);

/* A machine whose root table names one table, which is as it is in the file. */
void fake_one_table(struct fake *fake, const struct file *file);

/* A whole machine around tables that are given as files: they lie at machine_address(i), the root tables name
   all but the DSDT and the FACS, those are named by the FADT. With `old` the RSDP is of version 0 and there
   is no XSDT, which is what QEMU makes for its machine "pc". */
#define MACHINE_RSDP 0xf5a30u
#define MACHINE_RSDT 0x7fe00000u
#define MACHINE_XSDT 0x7fe10000u
uint32_t machine_address(uint32_t i);
void fake_machine(struct fake *fake, const struct file *files, uint32_t count, bool old);

/* Everything that the library says about a machine. */
struct everything {
    struct acpi_remarks remarks;
    struct acpi_tables tables;
    struct acpi_madt madt;
    struct acpi_fadt fadt;
    struct acpi_table dsdt;
    struct acpi_facs facs;
    struct acpi_mcfg mcfg;
    struct acpi_hpet hpet;
    struct acpi_srat srat;
    bool have_tables;
    bool have_madt;
    bool have_fadt;
    bool have_dsdt;
    bool have_facs;
    bool have_mcfg;
    bool have_hpet;
    bool have_srat;

    struct acpi_remark remark_list[64];
    struct acpi_table table_list[32];
    struct acpi_cpu cpus[512];
    struct acpi_ioapic ioapics[16];
    struct acpi_override overrides[32];
    struct acpi_pci_range ranges[16];
    struct acpi_cpu_domain domains[512];
};

void read_everything(const struct memory *memory, uint64_t rsdp, struct everything *all);

/* All values but the remarks, one call for each line, in the same order every time. */
typedef void visitor(void *context, const char *what, const uint64_t *values, uint32_t count);
void visit_everything(const struct everything *all, visitor *visit, void *context);

/* Adds one line to the uint64_t at `context`. A hash is enough to see that something is different. */
visitor add_value;

/* Reads the machine at MACHINE_RSDP. The hash is over all values but the length, the version and the checksum
   of a table, and not over the remarks. */
uint64_t read_and_hash(struct fake *fake, struct everything *all);

#endif
