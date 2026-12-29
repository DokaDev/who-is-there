/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef WHO_RUN_H
#define WHO_RUN_H

/* 3. Running AML. */

#include "aml.h"

/* Spaces of registers, as AML numbers them. */
enum aml_space {
    AML_MEMORY = 0,
    AML_PORTS = 1,
    AML_PCI = 2, /* the address is segment << 32 | bus << 20 | device << 15 | function << 12 | register */
    AML_EMBEDDED = 3,
    AML_SMBUS = 4, /* 4, 7, 8, 9, 10 and 11 are never asked for: code that uses them ends with AML_UNKNOWN */
    AML_CMOS = 5,
    AML_BAR = 6,
    AML_MESSAGES = 11,
};

/* What the code may do outside of itself. Everything is done by the caller, one register at a time, in the
   order and the width that the code asks for. */
struct aml_registers {
    /* `bits` is 8, 16, 32 or 64. False if there is no such register or it may not be used: the call ends with
       AML_NO_REGISTER. */
    bool (*read)(void *context, uint8_t space, uint64_t address, uint32_t bits, uint64_t *value);
    bool (*write)(void *context, uint8_t space, uint64_t address, uint32_t bits, uint64_t value);
    /* Stall and Sleep. Something else may run meanwhile only if `sleep`. */
    void (*wait)(void *context, uint64_t microseconds, bool sleep);
    uint64_t (*timer)(void *context); /* in units of 100 ns */
    void *context;
    /* The spaces that `read` and `write` know, but for memory and ports. The firmware is told so by _REG, and
       does without the others. */
    const uint8_t *spaces;
    uint32_t space_count;
};

/* Why a call ended. Nothing is guessed: what is not known ends it. */
enum aml_end {
    AML_DONE,
    /* Code that exists and that this does not run, or registers that are reached with a protocol: 12 of 662
       real machines have a _STA that needs these. */
    AML_UNKNOWN,
    AML_WRONG,    /* code that does not exist, a length over the end, a value of a kind that does not fit */
    AML_NO_NAME,  /* a name that is not there */
    AML_NO_VALUE, /* nothing was stored there, or a field without registers */
    AML_NO_REGISTER, /* see struct aml_registers */
    AML_NO_ROOM,     /* the room for values or names was not enough */
    AML_TOO_DEEP,    /* calls, blocks and terms in each other: more than AML_DEEPEST_RUN */
    AML_TOO_LONG,    /* more steps than the caller allows */
    AML_GONE,        /* a reference to a local, an argument or a name of a call that is over */
    AML_ENDS
};

const char *aml_end_text(enum aml_end end);

/* Calls, blocks and terms together. */
#define AML_DEEPEST_RUN 128

/* The state between calls: what was stored in names stays. */
struct aml_machine {
    struct aml_names *names; /* begun anew by aml_start. Needs some room left: methods declare names too */
    struct aml_registers registers;
    /* The most terms and accesses to registers together that one call may run. A term can take as long as
       copying what is in use of `room`. */
    uint64_t steps;
    /* For values, from the caller, aligned to 8: 16 bytes for each name that there is room for, and more. */
    uint8_t *room;
    uint32_t room_size;
    /* Of the last call. */
    enum aml_end end;
    uint64_t end_table; /* the address of the table, and the offset of the code in it, where it ended */
    uint32_t end_offset;
    /* By aml_start, for each reason: terms at the level of a table, and calls, that ended with it. It goes on
       after them. */
    uint32_t ignored[AML_ENDS];
    uint32_t deepest; /* of all calls */
};

/* What a call returned. Valid until the next call. */
struct aml_result {
    enum aml_type type;
    uint64_t number;      /* of a package the number of elements */
    const uint8_t *bytes; /* of a string or a buffer */
    uint32_t length;
    uint32_t value; /* for aml_element */
    uint32_t name;  /* of what is no value but names something, as in _PRT; else AML_NONE */
};

/* Has to be called once, before the others. `names` needs only a list and its room, `machine` everything up
   to `room_size`. Runs the code at the level of the tables, in their order, and then what the firmware
   expects before a device is used: _REG, _STA and _INI. What fails there is left out and counted. The end is
   AML_DONE, or the reason why it could not go on: AML_NO_ROOM, AML_TOO_DEEP or AML_TOO_LONG at the level of a
   table. The names up to there can be used. */
enum aml_end aml_start(struct aml_machine *machine, const struct acpi_table *tables, uint32_t count);

/* The value of a name, or what the method returns, called with these numbers as arguments. False if there is
   none: `end` is AML_DONE then if the method ran and returned nothing. */
bool aml_run(struct aml_machine *machine, uint32_t name, const uint64_t *arguments, uint32_t count,
             struct aml_result *result);

/* An element of a package that aml_run gave. False if there is no such element or nothing in it, or if it
   refers to something that is gone: `end` is AML_GONE then. */
bool aml_element(struct aml_machine *machine, const struct aml_result *package, uint32_t index,
                 struct aml_result *result);

/* The value for "off" from \\_S5_, whatever has to be run for it. False if there is none; the reason is in
   the machine if a call ended. */
bool acpi_off_by_running(struct aml_machine *machine, struct acpi_off *off);

#endif
