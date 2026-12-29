/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef WHO_AML_H
#define WHO_AML_H

/* AML: the programs of the firmware in the DSDT and the SSDTs.

   Every function here gets the DSDT and all SSDTs as one list, the DSDT first. The order of the SSDTs
   matters: a table uses names of the tables before it. */

#include "acpi.h"

/* 1. By looking for the letters.

   The value of SLP_TYP for each of the two PM1 control registers that switches the machine off. */
struct acpi_off {
    uint64_t table;  /* the address of the table where it was found */
    uint32_t offset; /* of the letters _S5_ in that table */
    uint8_t pm1a;
    uint8_t pm1b;
};

/* Each of the ways to find it returns false if it found nothing: 0 is a value like others.

   As many small kernels do it: the first _S5_ in the DSDT, with the byte for a name before it and the one for
   a package after it. What follows the length and the number of elements is taken for the values, whatever it
   is; only the byte that announces a number of 8 bits is stepped over. */
bool acpi_off_by_letters(const struct acpi_table *tables, uint32_t count, struct acpi_off *off);

/* Every _S5_ in all tables, until one has a package whose first elements are numbers. Nothing is guessed, but
   the letters could still be in the middle of something else, or in code that is not run. */
bool acpi_off_by_bytes(const struct acpi_table *tables, uint32_t count, struct acpi_off *off);

/* 2. By reading the names, without running anything. */

enum aml_kind {
    AML_SCOPE, /* only a place for other names */
    AML_DEVICE,
    AML_PROCESSOR,
    AML_POWER,
    AML_THERMAL,
    AML_METHOD,
    AML_VALUE,        /* Name(): a number, a string, a buffer or a package */
    AML_REGION,       /* registers or memory */
    AML_FIELD,        /* bits of a region */
    AML_INDEX_FIELD,  /* bits behind an index and a data register */
    AML_BANK_FIELD,   /* bits of a region after a bank has been chosen */
    AML_BUFFER_FIELD, /* bits of a buffer */
    AML_MUTEX,
    AML_EVENT,
    AML_ALIAS, /* another name for `target`; aml_find gives the target */
    AML_KINDS
};

#define AML_NONE UINT32_MAX /* no such name */

/* A name. They are in a list of the caller and know each other by their place in it, the root is the first.
   One that is `conditional` may not be there. */
struct aml_name {
    uint8_t letters[4];
    uint8_t kind;         /* enum aml_kind */
    bool conditional : 1; /* below an If or a While at the level of a table, or in such a place */
    bool uncertain : 1;   /* it is there, but code at the level of a table can have changed the value */
    uint8_t arguments;    /* of a method */
    uint8_t flags;        /* of a method or a field, as they are in the table */
    uint32_t parent;
    uint32_t first; /* child; AML_NONE if there is none */
    uint32_t last;
    uint32_t next;  /* of the same parent */
    uint32_t table; /* in the list of the tables; AML_NONE for the names that are there before any table */
    uint32_t letters_at;
    /* The code of a method, the value of a Name(), what follows the name of a region, the terms before the
       name of a buffer field, the value for the bank register of a bank field. */
    uint32_t at;
    uint32_t end;
    /* Of an alias; the region of a field; the index register of an index field. The last two are AML_NONE if
       the table names one that is not there. */
    uint32_t target;
    uint32_t second; /* the data register of an index field, the bank register of a bank field; or AML_NONE */
    uint32_t first_bit;
    uint32_t bits; /* 0 for a buffer field whose length has to be run */
};

struct aml_names {
    struct aml_name *list; /* `room` of them, from the caller */
    uint32_t room;
    uint32_t count;
    const struct acpi_table *tables; /* have to stay where they are */
    uint32_t table_count;
    bool narrow; /* numbers have 32 bits: the DSDT is older than version 2 */
};

/* All names that the tables declare outside of methods. Code at that level is not run: what is below an If is
   there and marked, whatever the condition is. `list` and `room` are set by the caller.

   Remarked: code that does not exist (the rest of the block around it is left out), a length that goes over
   the end of what is around it (the same), a name that is there twice (the first one is used, or the first
   that is not `conditional`), a name that is used and not there (what needs it is left out, but for the names
   of fields). False if the room was not enough: the names up to there are right, but nothing follows from a
   name that is not in the list. A root of PCI whose _CRS was cut off looks like one that has none. */
bool aml_read(const struct acpi_table *tables, uint32_t count, struct aml_names *names,
              struct acpi_remarks *remarks);

/* The name for a path like "\\_SB_.PCI0._CRS", "_HID" or "^BUS0": as the language looks for it, so one that
   is a single name is looked for at `from` and then in every place above it. AML_NONE if there is none. */
uint32_t aml_find(const struct aml_names *names, uint32_t from, const char *path);

/* Only directly below `parent`. For _HID and the like, which say something about the place where they are. */
uint32_t aml_find_below(const struct aml_names *names, uint32_t parent, const char *letters);

/* What a reader can know about the value of a name. Code that is run while the tables are loaded can change
   it. What the reader sees of that: a store to the name itself, and another declaration below an If before
   this one, which counts if the If is run. What it does not see: a store in a method that is called, through
   a reference or through a field of a buffer. What is run later, _INI for example, can change every value. */
enum aml_known {
    AML_NOT_THERE, /* no such name */
    AML_CONSTANT,  /* the value is in the table */
    AML_RETURNS,   /* a method that does nothing but return a constant */
    /* Anything else, and what may not count: `uncertain`, or `conditional` in a place that is not. */
    AML_HAS_TO_RUN
};

enum aml_type { AML_NUMBER, AML_STRING, AML_BUFFER, AML_PACKAGE };

struct aml_constant {
    enum aml_type type;
    uint64_t number; /* of a buffer the length that it should have, of a package the number of elements */
    const uint8_t *bytes; /* of a string or a buffer. If a buffer has less than `number` of them, 0 follows */
    uint32_t length;      /* of the bytes that are there */
};

enum aml_known aml_constant(const struct aml_names *names, uint32_t name, struct aml_constant *value);

/* What a device says about itself in _HID or _CID: is it, or can it be used like, an `id` like "PNP0A03"?
   AML_CONSTANT: yes. AML_HAS_TO_RUN: a constant says so, but whether it counts has to be run. AML_NOT_THERE:
   no constant says so. An `id` of another length, like "ACPI0007", can only be there as a string. _HID: ACPI
   6.5, 6.1.5. */
enum aml_known aml_has_id(const struct aml_names *names, uint32_t device, const char *id);

/* Where PCI begins: a bridge from the CPU to a first bus. */
struct acpi_root {
    uint32_t name;
    uint16_t segment;
    uint8_t first_bus;
    uint8_t last_bus; /* 255 if nothing says where it ends */
    /* AML_HAS_TO_RUN: something of it has to be run, perhaps whether it is a root at all. */
    enum aml_known from;
};

struct acpi_roots {
    struct acpi_root *list;
    uint32_t room;
    uint32_t count;
};

/* All that are not `conditional`. The first bus is that of _CRS, else of _BBN, else 0. */
void aml_read_roots(const struct aml_names *names, struct acpi_roots *roots);

/* The buses in the resources of a root, as _CRS has them. False if they name none. */
bool aml_find_buses(const uint8_t *resources, uint32_t length, uint8_t *first, uint8_t *last);

/* The value for "off" from the name \\_S5_. False if there is none, or if it has to be run. */
bool acpi_off_by_names(const struct aml_names *names, struct acpi_off *off);

#endif
