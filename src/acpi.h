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
   - the same address twice, a table that names itself or the way to it: the second one is left out
   - two tables of a kind of which there may be one: the first one is used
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
    ACPI_BAD_ADDRESS,  /* an address that cannot be right: not aligned, or no such port */
    ACPI_NAMES_ITSELF, /* the table names itself or a table on the way to it */
    ACPI_TWICE,        /* something is there twice and may be there once */
    ACPI_DIFFERENT,    /* two places say different things about the same */
    ACPI_LEFTOVER,     /* bytes at the end that are no whole entry */
    ACPI_ENTRY_LENGTH, /* another length than the type of the entry has */
    ACPI_ENTRY_OVER,   /* an entry goes over the end of the table */
    ACPI_ENTRY_TYPE,   /* a type that is not known, or not for this kind of machine */
    ACPI_RESERVED,     /* reserved bits are set */
    ACPI_VALUE,        /* a value that the specification does not have */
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
    uint64_t local_apic;
    bool has_8259; /* two old interrupt controllers are there and have to be masked */
};

/* The caller sets the three lists and their room, everything else is set here.

   A CPU that is named more than once is in the list once. An entry with neither flag says nothing about it
   (the specification: the contents are to be ignored), so one with a flag counts more, whichever comes first.
   Of two with a flag the first one counts, and it is remarked if they say different things or are of the same
   type. Entries without a flag and with the number for "all" (255, or 32 bits set) are empty places and
   left out. */
bool acpi_read_madt(const struct acpi_table *table, struct acpi_madt *madt, struct acpi_remarks *remarks);

#endif
