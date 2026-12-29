/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef WHO_ACPI_H
#define WHO_ACPI_H

/* Tables of the firmware that hold data. Names and layouts are those of ACPI.

   Refused, the function returns false or the table is left out of the list:
   - memory that may not be read, address 0, a range that goes over the end of the address space
   - other letters at the beginning than expected
   - a length smaller than what every version of the table has
   - the RSDP if its first 20 bytes do not add up to 0: nothing else says that it is one

   Remarked only, what can be read is used:
   - a wrong checksum of a table. It says that something is wrong, not what. The table says so in `sum_right`,
     for a caller who does not want to write to a register that such a table names. An XSDT with a wrong
     checksum is not used if there is an RSDT with a right one.
   - an entry with a length of 0 or 1, or one that goes over the end: where the next one begins is then not
     known. The entries before it are used, nothing after it is.
   - an entry too short for its type: left out. Longer than its type: used.
   - the same table twice in the root table, a root table that names itself, the other one or the RSDP: left
   out
   - two tables of a kind of which there may be one: the first one is used
   - interrupt controllers, overrides and PCI ranges that are there twice or overlap: all are in the list
   - an interrupt controller or a PCI range with address 0: left out
   - reserved bits that are set, values that the specification does not have: used as they are

   Every remark goes into the list of the caller. If nothing is remarked the table keeps all rules that are
   looked at here. It can still be wrong. */

#include <stdbool.h>
#include <stdint.h>

#include "memory.h"

enum acpi_problem {
    ACPI_UNREADABLE,   /* the memory may not be read */
    ACPI_SIGNATURE,    /* other letters than expected, or no letters */
    ACPI_SHORT,        /* the table is shorter than its version has to be */
    ACPI_CHECKSUM,     /* the bytes do not add up to 0 */
    ACPI_NO_ADDRESS,   /* an address is 0 where one has to be */
    ACPI_BAD_ADDRESS,  /* an address that cannot be right: not aligned, no such port, ordinary memory */
    ACPI_NAMES_ITSELF, /* the table names itself or a table on the way to it */
    ACPI_TWICE,        /* something is there twice and may be there once */
    ACPI_DIFFERENT,    /* two places say different things about the same */
    ACPI_LEFTOVER,     /* bytes at the end that are no whole entry */
    ACPI_ENTRY_LENGTH, /* another length than the type of the entry has */
    ACPI_ENTRY_OVER,   /* an entry goes over the end of the table */
    ACPI_ENTRY_TYPE,   /* a type that is not known, or not for this kind of machine */
    ACPI_RESERVED,     /* reserved bits are set */
    ACPI_VALUE,        /* a value that the specification does not have */
    ACPI_OPCODE,       /* code that does not exist */
    ACPI_NO_NAME,      /* a name is used that is not there */
    ACPI_TOO_DEEP,     /* blocks or terms in each other, more than there is room for */
    ACPI_PROBLEMS      /* how many there are */
};

/* A few words for each, for printing. */
const char *acpi_problem_text(enum acpi_problem problem);

struct acpi_remark {
    enum acpi_problem problem;
    char table[4];    /* "RSDP" for the first one, whose own letters are longer */
    uint64_t address; /* of the table */
    uint32_t offset;  /* in the table */
};

/* For every list here: the caller sets the list and its room. The count goes on when the room is full, so
   count > room means that something is missing in the list. */
struct acpi_remarks {
    struct acpi_remark *list;
    uint32_t room;
    uint32_t count; /* set to 0 by the caller, every function adds to it */
};

struct acpi_table {
    uint64_t address;
    const uint8_t *bytes; /* `length` of them, from `view` */
    uint32_t length;
    char signature[4];
    uint8_t revision;
    bool sum_right;
};

struct acpi_tables {
    struct acpi_table *list;
    uint32_t room;
    uint32_t count;         /* set by acpi_find_tables */
    struct acpi_table root; /* the RSDT or XSDT that was used */
};

/* From the RSDP to all tables that the root table names. The DSDT and the FACS are not among them, they are
   named by the FADT. False if no root table can be used. */
bool acpi_find_tables(const struct memory *memory, uint64_t rsdp, struct acpi_tables *tables,
                      struct acpi_remarks *remarks);

/* The first table with these four letters, NULL if there is none. For tables of which there may be one: a
   second one is remarked. SSDTs are found by going through the list. */
const struct acpi_table *acpi_get_table(const struct acpi_tables *tables, const char *signature,
                                        struct acpi_remarks *remarks);

/* MADT, letters "APIC" */

struct acpi_cpu {
    uint32_t apic_id;
    uint32_t uid; /* the number by which AML names it */
    /* Both false: the firmware has a place for it and nothing more is said. */
    bool enabled;
    bool online_capable; /* off, can be switched on while the machine runs */
    bool in_apic;        /* an entry of type 0 names it */
    bool in_x2apic;      /* an entry of type 9 names it */
};

struct acpi_ioapic {
    uint32_t address;
    uint32_t gsi_base;
    uint8_t id;
};

struct acpi_override {
    uint32_t gsi;
    uint16_t flags; /* bits 0-1 polarity, 2-3 trigger mode, 0 is what the bus has */
    uint8_t source; /* the ISA interrupt */
};

struct acpi_madt {
    struct acpi_cpu *cpus;
    uint32_t cpu_room;
    uint32_t cpu_count;
    struct acpi_ioapic *ioapics;
    uint32_t ioapic_room;
    uint32_t ioapic_count;
    struct acpi_override *overrides;
    uint32_t override_room;
    uint32_t override_count;
    uint64_t local_apic; /* 0 only if the table says so, which is remarked */
    bool has_8259;       /* two old interrupt controllers are there and have to be masked */
};

/* The caller sets the three lists and their room, everything else is set here.

   A CPU that is named more than once is in the list once. One that has neither flag is not to be used, as in
   Linux on a real machine (acpi_is_processor_usable in arch/x86/kernel/acpi/boot.c; in a virtual one with an
   older FADT it is a place for a CPU that comes later). So an entry with a flag counts more, whichever comes
   first.
   Of two with a flag the first one counts, and it is remarked if they say different things or are of the same
   type. Entries without a flag and with the number for "all" (255, or 32 bits set) are empty places and
   left out. */
bool acpi_read_madt(const struct acpi_table *table, struct acpi_madt *madt, struct acpi_remarks *remarks);

/* FADT, letters "FACP" */

/* Where a register is. ACPI calls it Generic Address Structure. */
struct acpi_register {
    uint64_t address; /* 0: there is no such register, and all of the others are 0 too */
    uint8_t space;    /* ACPI_IN_MEMORY and so on */
    uint8_t width;    /* in bits */
    uint8_t offset;   /* in bits */
    uint8_t access;   /* 0 not said, 1 to 4: 1, 2, 4, 8 bytes at once */
};

enum { ACPI_IN_MEMORY = 0, ACPI_IN_PORTS = 1, ACPI_IN_PCI = 2 };

/* An old FADT is shorter. A field that is not in it is 0 here: the length decides, not the version. For
   registers that are there with 32 and with 64 bits the longer one counts unless it is 0. */
struct acpi_fadt {
    uint64_t address;                /* of the FADT itself */
    struct acpi_register pm1a_event; /* the first half is the status, the second half what is enabled */
    struct acpi_register pm1b_event;
    struct acpi_register pm1a_control;
    struct acpi_register pm1b_control;
    struct acpi_register pm_timer;
    struct acpi_register reset;
    struct acpi_register sleep_control; /* these two instead of PM1 if hardware_reduced */
    struct acpi_register sleep_status;
    uint64_t dsdt[2]; /* the address that counts, then the other one if it is different; 0: none */
    uint64_t facs[2];
    uint32_t smi_command; /* a port; 0: there is none, ACPI is always on */
    uint32_t flags;
    uint16_t sci; /* the interrupt for all of ACPI */
    uint16_t boot_architecture;
    uint8_t acpi_enable; /* written to smi_command; 0: there is nothing to switch on */
    uint8_t acpi_disable;
    uint8_t reset_value;
    bool can_reset; /* the flag for it is set and the register is there */
    bool hardware_reduced;
};

bool acpi_read_fadt(const struct acpi_table *table, struct acpi_fadt *fadt, struct acpi_remarks *remarks);

/* The table that the FADT names. If there is none at the address that counts, the other one is tried. */
bool acpi_find_dsdt(const struct memory *memory, const struct acpi_fadt *fadt, struct acpi_table *dsdt,
                    struct acpi_remarks *remarks);

struct acpi_facs {
    uint64_t address; /* the lock shared with the firmware is at address + 16 */
    uint32_t length;
    uint32_t flags;
    uint8_t version;
};

/* It has no checksum, only its letters and its length can be looked at. A machine that is hardware_reduced
   need not have one. */
bool acpi_find_facs(const struct memory *memory, const struct acpi_fadt *fadt, struct acpi_facs *facs,
                    struct acpi_remarks *remarks);

/* MCFG: PCI through memory */

struct acpi_pci_range {
    uint64_t address; /* of bus 0, also if first_bus is another one */
    uint16_t segment;
    uint8_t first_bus;
    uint8_t last_bus;
};

struct acpi_mcfg {
    struct acpi_pci_range *ranges;
    uint32_t room;
    uint32_t count;
};

/* The caller sets the list and its room. A range that ends before it begins, or with address 0, is left out.
 */
bool acpi_read_mcfg(const struct acpi_table *table, struct acpi_mcfg *mcfg, struct acpi_remarks *remarks);

/* HPET: a timer */

struct acpi_hpet {
    struct acpi_register registers;
    uint32_t block_id; /* what the timer says about itself in its first register */
    uint16_t least_ticks;
    uint8_t number;
    uint8_t protection;
};

bool acpi_read_hpet(const struct acpi_table *table, struct acpi_hpet *hpet, struct acpi_remarks *remarks);

/* SRAT: which CPU belongs to which domain. Its entries for memory and devices are not read. */

struct acpi_cpu_domain {
    uint32_t apic_id;
    uint32_t domain;
};

struct acpi_srat {
    struct acpi_cpu_domain *cpus;
    uint32_t room;
    uint32_t count;
};

/* The caller sets the list and its room. Entries that are not enabled say nothing and are left out. */
bool acpi_read_srat(const struct acpi_table *table, struct acpi_srat *srat, struct acpi_remarks *remarks);

#endif
