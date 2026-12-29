/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The names that the tables declare, without running anything. ACPI 5.4 and 20.2.5. */

#include "code.h"

struct reader {
    struct aml_names *names;
    struct acpi_remarks *remarks;
    bool full; /* no room for more names */
};

static void remark(struct reader *reader, enum acpi_problem problem, const struct aml_code *code,
                   uint32_t at) {
    remark_in(reader->remarks, problem, &reader->names->tables[code->table], at);
}

/* A name with `path`, or NULL. In code that may not be run, a name can be there twice, and what it needs can
   be missing: that is what the condition is for. */
static struct aml_name *declare(struct reader *reader, const struct aml_code *code,
                                const struct aml_path *path, enum aml_kind kind, bool conditional,
                                uint32_t start) {
    enum acpi_problem problem;
    uint32_t name = names_add(reader->names, code->scope, path, kind, conditional, &problem);
    if (name == AML_NONE) {
        if (problem == ACPI_PROBLEMS)
            reader->full = true;
        else if (!conditional)
            remark(reader, problem, code, start);
        return NULL;
    }
    struct aml_name *new = &reader->names->list[name];
    new->conditional = conditional;
    new->table = code->table;
    new->letters_at = path->letters_at;
    new->at = code->at;
    new->end = code->end;
    return new;
}

static uint32_t place_of(const struct reader *reader, const struct aml_name *name) {
    return (uint32_t)(name - reader->names->list);
}

static bool holds_names(enum aml_kind kind) { return kind <= AML_THERMAL; }

static void read_block(struct reader *reader, struct aml_code *code, bool conditional, uint32_t depth);

/* Scope, Device, Processor, PowerResource, ThermalZone, Method. `code` begins behind the opcode. */
static bool read_place(struct reader *reader, uint16_t opcode, struct aml_code *code, bool conditional,
                       uint32_t depth) {
    uint32_t start = code->at;
    struct aml_code block;
    struct aml_path path;
    if (!code_block(code, &block) || !code_path(&block, &path))
        return false;
    if (opcode == CODE_SCOPE) {
        block.scope = names_find(reader->names, block.scope, &path);
        if (block.scope != AML_NONE && holds_names((enum aml_kind)reader->names->list[block.scope].kind))
            read_block(reader, &block, conditional || reader->names->list[block.scope].conditional,
                       depth + 1);
        else if (!conditional)
            remark(reader, ACPI_NO_NAME, code, start);
        return true;
    }
    static const struct {
        uint16_t opcode;
        uint8_t kind, bytes; /* between the name and the terms */
    } kinds[] = {{CODE_DEVICE, AML_DEVICE, 0},
                 {CODE_THERMAL, AML_THERMAL, 0},
                 {CODE_POWER, AML_POWER, 3},
                 {CODE_PROCESSOR, AML_PROCESSOR, 6},
                 {CODE_METHOD, AML_METHOD, 1}};
    uint32_t i = 0;
    while (kinds[i].opcode != opcode)
        i++;
    if (block.end - block.at < kinds[i].bytes)
        return false;
    struct aml_name *new = declare(reader, &block, &path, (enum aml_kind)kinds[i].kind, conditional, start);
    if (!new)
        return true;
    block.at += kinds[i].bytes;
    if (opcode == CODE_METHOD) {
        new->flags = block.bytes[new->at++];
        new->arguments = new->flags & 7;
        return true;
    }
    block.scope = place_of(reader, new);
    read_block(reader, &block, conditional, depth + 1);
    return true;
}

/* Field, IndexField, BankField. */
static bool read_fields(struct reader *reader, uint16_t opcode, struct aml_code *code, bool conditional) {
    uint32_t start = code->at;
    struct aml_code list;
    struct aml_path path, second;
    struct aml_name like = {.kind = AML_FIELD, .conditional = conditional, .second = AML_NONE};
    if (!code_block(code, &list) || !code_path(&list, &path))
        return false;
    like.target = names_find(reader->names, code->scope, &path);
    bool there = like.target != AML_NONE;
    if (opcode != CODE_FIELD) {
        if (!code_path(&list, &second))
            return false;
        like.kind = opcode == CODE_INDEX_FIELD ? AML_INDEX_FIELD : AML_BANK_FIELD;
        like.second = names_find(reader->names, code->scope, &second);
        there = there && like.second != AML_NONE;
    }
    like.at = list.at;
    struct code_fault fault = {ACPI_PROBLEMS, 0};
    if (opcode == CODE_BANK_FIELD && !code_skip(reader->names, &list, 0, &fault))
        return false;
    there = there && fault.problem == ACPI_PROBLEMS;
    like.end = list.at;
    /* The names of the fields are there all the same. Else a use of one of them could find another name with
       the same letters further up. */
    if (!there && !conditional)
        remark(reader, ACPI_NO_NAME, code, start);
    if (!code_byte(&list, &like.flags))
        return false;
    if (!names_add_fields(reader->names, &list, &like, reader->remarks))
        reader->full = true;
    return true;
}

/* The terms that belong to a declaration. If one of them uses a name that is not there, nothing is declared:
   what it is for cannot be known. */
static bool read_terms(struct reader *reader, struct aml_code *code, int count, struct code_fault *fault) {
    for (; count > 0; count--)
        if (!code_skip(reader->names, code, 0, fault))
            return false;
    return true;
}

/* One term, with `code` behind it afterwards. False if it is not known where it ends. */
static bool read_term(struct reader *reader, struct aml_code *code, bool conditional, uint32_t depth,
                      struct code_fault *fault) {
    const struct aml_names *names = reader->names;
    uint32_t start = code->at, terms, end;
    if (starts_name(code->bytes[code->at]))
        return code_skip(names, code, 0, fault);
    *fault = (struct code_fault){ACPI_OPCODE, start};
    uint16_t opcode;
    if (!code_opcode(code, &opcode))
        return false;
    struct aml_path path, other;
    struct aml_code block;
    struct aml_name *new;
    switch (opcode) {
    case CODE_SCOPE:
    case CODE_DEVICE:
    case CODE_THERMAL:
    case CODE_POWER:
    case CODE_PROCESSOR:
    case CODE_METHOD:
        fault->problem = ACPI_ENTRY_OVER;
        if (!read_place(reader, opcode, code, conditional, depth))
            return false;
        break;
    case CODE_FIELD:
    case CODE_INDEX_FIELD:
    case CODE_BANK_FIELD:
        fault->problem = ACPI_ENTRY_OVER;
        if (!read_fields(reader, opcode, code, conditional))
            return false;
        break;
    case CODE_IF:
    case CODE_ELSE:
    case CODE_WHILE:
        fault->problem = ACPI_ENTRY_OVER;
        if (!code_block(code, &block))
            return false;
        fault->problem = ACPI_PROBLEMS;
        if (opcode != CODE_ELSE)
            code_skip(names, &block, 0, fault);
        /* If the condition cannot be read, it is not known where the block begins: it is left out. */
        if (fault->problem == ACPI_PROBLEMS)
            read_block(reader, &block, true, depth + 1);
        return true;
    case CODE_NAME:
    case CODE_REGION:
    case CODE_DATA_REGION:
        if (!code_path(code, &path) || (opcode == CODE_REGION && code->at >= code->end))
            return false;
        terms = code->at;
        code->at += opcode == CODE_REGION; /* the space */
        fault->problem = ACPI_PROBLEMS;
        if (!read_terms(reader, code, opcode == CODE_NAME ? 1 : opcode == CODE_REGION ? 2 : 3, fault))
            return false;
        if (fault->problem != ACPI_PROBLEMS)
            return true;
        new = declare(reader, code, &path, opcode == CODE_NAME ? AML_VALUE : AML_REGION, conditional, start);
        if (new) {
            new->at = terms;
            new->end = code->at;
            new->flags = opcode == CODE_DATA_REGION; /* there is no byte for the space */
        }
        break;
    case CODE_ALIAS:
        if (!code_path(code, &path) || !code_path(code, &other))
            return false;
        uint32_t target = names_find(names, code->scope, &path);
        fault->problem = ACPI_NO_NAME;
        if (target == AML_NONE)
            return true;
        new = declare(reader, code, &other, AML_ALIAS, conditional, start);
        if (new)
            new->target = target;
        break;
    case CODE_MUTEX:
    case CODE_EVENT:
        if (!code_path(code, &path) || (opcode == CODE_MUTEX && code->at >= code->end))
            return false;
        declare(reader, code, &path, opcode == CODE_MUTEX ? AML_MUTEX : AML_EVENT, conditional, start);
        code->at += opcode == CODE_MUTEX;
        break;
    case CODE_CREATE_BIT:
    case CODE_CREATE_BYTE:
    case CODE_CREATE_WORD:
    case CODE_CREATE_DWORD:
    case CODE_CREATE_QWORD:
    case CODE_CREATE_FIELD: {
        uint64_t bits = opcode == CODE_CREATE_BIT     ? 1
                        : opcode == CODE_CREATE_BYTE  ? 8
                        : opcode == CODE_CREATE_WORD  ? 16
                        : opcode == CODE_CREATE_DWORD ? 32
                        : opcode == CODE_CREATE_QWORD ? 64
                                                      : 0;
        terms = code->at;
        fault->problem = ACPI_PROBLEMS;
        if (!read_terms(reader, code, 2, fault) ||
            (bits == 0 && !code_number(code, &bits) && !read_terms(reader, code, 1, fault)))
            return false;
        end = code->at;
        if (!code_path(code, &path)) {
            *fault = (struct code_fault){ACPI_OPCODE, end};
            return false;
        }
        if (fault->problem != ACPI_PROBLEMS)
            return true;
        new = declare(reader, code, &path, AML_BUFFER_FIELD, conditional, start);
        if (new) {
            new->at = terms;
            new->end = end;
            new->bits = (uint32_t)bits;
        }
        break;
    }
    default:
        code->at = start;
        fault->problem = ACPI_PROBLEMS;
        return code_skip(names, code, 0, fault);
    }
    fault->problem = ACPI_PROBLEMS;
    return true;
}

/* Every round goes on by at least one byte, and no block is deeper than AML_DEEPEST. What is wrong in a block
   has no effect on the one around it, which knows where the block ends. */
static void read_block(struct reader *reader, struct aml_code *code, bool conditional, uint32_t depth) {
    if (depth >= AML_DEEPEST) {
        remark(reader, ACPI_TOO_DEEP, code, code->at);
        return;
    }
    bool known = true;
    while (known && code->at < code->end && !reader->full) {
        struct code_fault fault = {ACPI_PROBLEMS, 0};
        known = read_term(reader, code, conditional, depth, &fault);
        if (fault.problem != ACPI_PROBLEMS && !(conditional && fault.problem == ACPI_NO_NAME))
            remark(reader, fault.problem, code, fault.at);
    }
}

bool aml_read(const struct acpi_table *tables, uint32_t count, struct aml_names *names,
              struct acpi_remarks *remarks) {
    struct reader reader = {.names = names, .remarks = remarks};
    if (!names_start(names, tables, count))
        return false;
    for (uint32_t i = 0; i < count && !reader.full; i++) {
        struct aml_code code = {
            .bytes = tables[i].bytes, .at = ACPI_HEADER_LENGTH, .end = tables[i].length, .table = i};
        read_block(&reader, &code, false, 0);
    }
    return !reader.full;
}

/* The value at the beginning of `code`, if it is one that is in the table. */
static bool read_constant(const struct aml_names *names, struct aml_code *code, struct aml_constant *value) {
    *value = (struct aml_constant){.type = AML_NUMBER};
    if (code_number(code, &value->number)) {
        value->number &= names->narrow ? UINT32_MAX : UINT64_MAX;
        return true;
    }
    value->type = AML_STRING;
    if (code_string(code, &value->bytes, &value->length))
        return true;
    uint8_t opcode;
    struct aml_code block;
    if (!code_byte(code, &opcode) || (opcode != CODE_BUFFER && opcode != CODE_PACKAGE) ||
        !code_block(code, &block))
        return false;
    if (opcode == CODE_BUFFER) {
        value->type = AML_BUFFER;
        if (!code_number(&block, &value->number))
            return false;
    } else {
        uint8_t elements;
        value->type = AML_PACKAGE;
        if (!code_byte(&block, &elements))
            return false;
        value->number = elements;
    }
    value->bytes = block.bytes + block.at;
    value->length = block.end - block.at;
    return true;
}

static struct aml_code code_of(const struct aml_names *names, uint32_t name) {
    const struct aml_name *from = &names->list[name];
    return (struct aml_code){.bytes = names->tables[from->table].bytes,
                             .at = from->at,
                             .end = from->end,
                             .table = from->table,
                             .scope = name};
}

/* A name that is conditional like the place where it is, is as certain as that place. */
static bool counts_there(const struct aml_names *names, uint32_t name) {
    const struct aml_name *this = &names->list[name];
    return !this->uncertain &&
           (!this->conditional || (this->parent != AML_NONE && names->list[this->parent].conditional));
}

bool code_constant(const struct aml_names *names, struct aml_code *code, struct aml_constant *value) {
    if (code->at >= code->end || !starts_name(code->bytes[code->at]))
        return read_constant(names, code, value);
    struct aml_path path;
    if (!code_path(code, &path))
        return false;
    uint32_t name = names_find(names, code->scope, &path);
    if (name == AML_NONE || names->list[name].kind != AML_VALUE || names->list[name].table == AML_NONE ||
        !counts_there(names, name))
        return false;
    struct aml_code there = code_of(names, name);
    return read_constant(names, &there, value);
}

enum aml_known names_constant(const struct aml_names *names, uint32_t name, struct aml_constant *value,
                              bool *counts) {
    if (name == AML_NONE)
        return AML_NOT_THERE;
    *counts = counts_there(names, name);
    if (names->list[name].table == AML_NONE)
        return AML_HAS_TO_RUN;
    struct aml_code code = code_of(names, name);
    if (names->list[name].kind == AML_VALUE && read_constant(names, &code, value))
        return AML_CONSTANT;
    uint8_t opcode;
    if (names->list[name].kind == AML_METHOD && code_byte(&code, &opcode) && opcode == CODE_RETURN &&
        code_constant(names, &code, value))
        return AML_RETURNS;
    return AML_HAS_TO_RUN;
}

enum aml_known aml_constant(const struct aml_names *names, uint32_t name, struct aml_constant *value) {
    bool counts;
    enum aml_known known = names_constant(names, name, value, &counts);
    return known == AML_NOT_THERE || counts ? known : AML_HAS_TO_RUN;
}

bool acpi_off_by_names(const struct aml_names *names, struct acpi_off *off) {
    uint32_t name = aml_find_below(names, 0, "_S5_");
    struct aml_constant package, first, second;
    enum aml_known known = aml_constant(names, name, &package);
    if ((known != AML_CONSTANT && known != AML_RETURNS) || package.type != AML_PACKAGE || package.number == 0)
        return false;
    const struct aml_name *from = &names->list[name];
    const struct acpi_table *table = &names->tables[from->table];
    struct aml_code code = {.bytes = package.bytes, .end = package.length, .scope = from->parent};
    if (!code_constant(names, &code, &first) || first.type != AML_NUMBER)
        return false;
    second = (struct aml_constant){.type = AML_NUMBER, .number = first.number >> 8};
    if (package.number > 1 && (!code_constant(names, &code, &second) || second.type != AML_NUMBER))
        return false;
    *off = (struct acpi_off){.table = table->address,
                             .offset = from->letters_at,
                             .pm1a = (uint8_t)first.number,
                             .pm1b = (uint8_t)second.number};
    return true;
}
