/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef WHO_CODE_H
#define WHO_CODE_H

/* Shared by the files that read AML, not for the users of the library. */

#include <stddef.h>

#include "aml.h"
#include "internal.h"

/* The opcodes. Those with 0x5b in front have it in the upper byte. */
enum aml_code_byte {
    CODE_ZERO = 0x00,
    CODE_ONE = 0x01,
    CODE_ALIAS = 0x06,
    CODE_NAME = 0x08,
    CODE_BYTE = 0x0a,
    CODE_WORD = 0x0b,
    CODE_DWORD = 0x0c,
    CODE_STRING = 0x0d,
    CODE_QWORD = 0x0e,
    CODE_SCOPE = 0x10,
    CODE_BUFFER = 0x11,
    CODE_PACKAGE = 0x12,
    CODE_VAR_PACKAGE = 0x13,
    CODE_METHOD = 0x14,
    CODE_EXTERNAL = 0x15,
    CODE_TWO_NAMES = 0x2e,
    CODE_MANY_NAMES = 0x2f,
    CODE_EXTENDED = 0x5b,
    CODE_ROOT = 0x5c,
    CODE_PARENT = 0x5e,
    CODE_CREATE_DWORD = 0x8a,
    CODE_CREATE_WORD = 0x8b,
    CODE_CREATE_BYTE = 0x8c,
    CODE_CREATE_BIT = 0x8d,
    CODE_CREATE_QWORD = 0x8f,
    CODE_COPY = 0x9d,
    CODE_IF = 0xa0,
    CODE_ELSE = 0xa1,
    CODE_WHILE = 0xa2,
    CODE_RETURN = 0xa4,
    CODE_ONES = 0xff,
    CODE_MUTEX = 0x5b01,
    CODE_EVENT = 0x5b02,
    CODE_CREATE_FIELD = 0x5b13,
    CODE_REGION = 0x5b80,
    CODE_FIELD = 0x5b81,
    CODE_DEVICE = 0x5b82,
    CODE_PROCESSOR = 0x5b83,
    CODE_POWER = 0x5b84,
    CODE_THERMAL = 0x5b85,
    CODE_INDEX_FIELD = 0x5b86,
    CODE_BANK_FIELD = 0x5b87,
    CODE_DATA_REGION = 0x5b88,
};

/* A piece of code: from `at` up to `end`. */
struct aml_code {
    const uint8_t *bytes; /* of the whole table */
    uint32_t at;
    uint32_t end;
    uint32_t table; /* in the list of the tables */
    uint32_t scope; /* names in it are looked for from here */
};

/* A name as it is in the code. */
struct aml_path {
    const uint8_t *letters; /* 4 for each part */
    uint32_t letters_at;    /* where the last part is in the table */
    uint8_t parts;          /* 0: only a prefix, or no name at all */
    uint8_t up;             /* how many ^ */
    bool from_root;
};

/* Terms in terms, blocks in blocks. Outside of methods, 662 real machines need at most 12. */
#define AML_DEEPEST 64

/* Each moves `at` behind what it has read, or returns false and moves nothing if that is not there. */
bool code_byte(struct aml_code *code, uint8_t *value);
bool code_opcode(struct aml_code *code, uint16_t *opcode);
bool code_length(struct aml_code *code, uint32_t *value); /* only the number, for bits of fields */
bool code_block(struct aml_code *code, struct aml_code *block);
bool code_number(struct aml_code *code, uint64_t *value);
bool code_string(struct aml_code *code, const uint8_t **bytes, uint32_t *length);
bool code_path(struct aml_code *code, struct aml_path *path);

/* One letter for each thing that follows the opcode, NULL if there is no such opcode:
   b w d q  a number of 1, 2, 4, 8 bytes
   s        a string
   n        a name that is declared or named, never called
   r        the same, or a term in its place
   t        a term
   T        a place to store something: a name, a term, or 0 for nothing
   p        a length, up to the end of which everything belongs to it */
const char *code_arguments(uint16_t opcode);

/* What is wrong in a term, and where. */
struct code_fault {
    enum acpi_problem problem; /* ACPI_PROBLEMS: nothing */
    uint32_t at;
};

/* Step over a term with everything in it. Needs the names, for the number of arguments of a call. If it
   returns false, `at` is somewhere in the term and `*fault` is set. A name that is not there is taken for one
   without arguments: it returns true then, with ACPI_NO_NAME in `*fault`, which is left alone otherwise.
   Only for code at the level of a table: a name that something is stored in is marked as `uncertain`. */
bool code_skip(const struct aml_names *names, struct aml_code *code, uint32_t depth,
               struct code_fault *fault);

/* A constant, or the name of one. False if it has to be run. */
bool code_constant(const struct aml_names *names, struct aml_code *code, struct aml_constant *value);

/* As aml_constant, but gives the constant even if it may not count, and says so in `*counts`. */
enum aml_known names_constant(const struct aml_names *names, uint32_t name, struct aml_constant *value,
                              bool *counts);

static inline bool starts_name(uint8_t byte) {
    return (byte >= 'A' && byte <= 'Z') || byte == '_' || byte == CODE_ROOT || byte == CODE_PARENT ||
           byte == CODE_TWO_NAMES || byte == CODE_MANY_NAMES;
}

/* The names that are there before the first table. */
bool names_start(struct aml_names *names, const struct acpi_table *tables, uint32_t count);
uint32_t names_below(const struct aml_names *names, uint32_t parent, const uint8_t *letters);
uint32_t names_find(const struct aml_names *names, uint32_t from, const struct aml_path *path);

/* A new name for `path`. AML_NONE with `*problem` set if it is there already or its place is not, and with
   ACPI_PROBLEMS if there is no room. */
uint32_t names_add(struct aml_names *names, uint32_t from, const struct aml_path *path, enum aml_kind kind,
                   bool conditional, enum acpi_problem *problem);

/* Whether a value of _HID or _CID, or an element of it, is the id. */
bool names_is_id(const struct aml_constant *value, const char *id);

/* The names in the list of a Field, an IndexField or a BankField. `like` has what is the same for all. */
bool names_add_fields(struct aml_names *names, struct aml_code *list, const struct aml_name *like,
                      struct acpi_remarks *remarks);

#endif
