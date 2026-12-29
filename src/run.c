/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Declarations, statements, blocks and calls. */

#include "machine.h"

static struct aml_name *declare(struct run *run, const struct aml_code *code, const struct aml_path *path,
                                enum aml_kind kind) {
    enum acpi_problem problem;
    uint32_t name = names_add(run->names, code->scope, path, kind, false, &problem);
    if (name == AML_NONE) {
        stop(run, problem == ACPI_PROBLEMS ? AML_NO_ROOM : problem == ACPI_NO_NAME ? AML_NO_NAME : AML_WRONG);
        return NULL;
    }
    *root(run, name) = (struct value){.kind = VALUE_NONE};
    struct aml_name *new = &run->names->list[name];
    new->table = code->table;
    new->letters_at = path->letters_at;
    return new;
}

static uint32_t place_of(const struct run *run, const struct aml_name *name) {
    return (uint32_t)(name - run->names->list);
}

/* A Return in it ends the method or the table around it. */
static enum flow place(struct run *run, uint16_t opcode, struct aml_code *code) {
    struct aml_code block;
    struct aml_path path;
    if (!code_block(code, &block) || !code_path(&block, &path))
        return stop(run, AML_WRONG), FLOW_STOP;
    if (opcode == CODE_SCOPE) {
        block.scope = names_find(run->names, block.scope, &path);
        if (block.scope == AML_NONE)
            return stop(run, AML_NO_NAME), FLOW_STOP;
        if (run->names->list[block.scope].kind > AML_THERMAL)
            return stop(run, AML_WRONG), FLOW_STOP;
        return run_block(run, &block);
    }
    uint32_t bytes = opcode == CODE_POWER ? 3 : opcode == CODE_PROCESSOR ? 6 : opcode == CODE_METHOD ? 1 : 0;
    enum aml_kind kind = opcode == CODE_DEVICE      ? AML_DEVICE
                         : opcode == CODE_POWER     ? AML_POWER
                         : opcode == CODE_PROCESSOR ? AML_PROCESSOR
                         : opcode == CODE_THERMAL   ? AML_THERMAL
                                                    : AML_METHOD;
    if (block.end - block.at < bytes)
        return stop(run, AML_WRONG), FLOW_STOP;
    struct aml_name *new = declare(run, &block, &path, kind);
    if (!new)
        return FLOW_STOP;
    if (kind == AML_METHOD) {
        new->flags = block.bytes[block.at];
        new->arguments = new->flags & 7;
        new->at = block.at + 1;
        new->end = block.end;
        return FLOW_ON;
    }
    block.at += bytes;
    block.scope = place_of(run, new);
    return run_block(run, &block);
}

static bool fields(struct run *run, uint16_t opcode, struct aml_code *code) {
    struct aml_code list;
    struct aml_path path;
    struct aml_name like = {.kind = opcode == CODE_FIELD         ? AML_FIELD
                                    : opcode == CODE_INDEX_FIELD ? AML_INDEX_FIELD
                                                                 : AML_BANK_FIELD,
                            .second = AML_NONE};
    struct code_fault fault = {ACPI_PROBLEMS, 0};
    if (!code_block(code, &list) || !code_path(&list, &path))
        return stop(run, AML_WRONG);
    like.target = names_find(run->names, code->scope, &path);
    if (opcode != CODE_FIELD) {
        if (!code_path(&list, &path))
            return stop(run, AML_WRONG);
        like.second = names_find(run->names, code->scope, &path);
    }
    like.at = list.at;
    if (opcode == CODE_BANK_FIELD && !code_skip(run->names, &list, 0, &fault))
        return stop(run, AML_WRONG);
    like.end = list.at;
    if (!code_byte(&list, &like.flags))
        return stop(run, AML_WRONG);
    uint32_t before = run->names->count;
    struct acpi_remarks none = {0};
    if (!names_add_fields(run->names, &list, &like, &none))
        return stop(run, AML_NO_ROOM);
    for (uint32_t i = before; i < run->names->count; i++)
        *root(run, i) = (struct value){.kind = VALUE_NONE};
    /* The names are there even if their registers are not. Else a use of them could find others with the same
       letters further up. */
    return (like.target != AML_NONE && (opcode == CODE_FIELD || like.second != AML_NONE)) ||
           stop(run, AML_NO_NAME);
}

static bool region(struct run *run, struct aml_code *code) {
    struct aml_path path;
    uint8_t space;
    uint32_t at = top(run);
    if (!code_path(code, &path) || !code_byte(code, &space))
        return stop(run, AML_WRONG);
    if (!run_term(run, code) || !run_to_number(run, at, false) || !run_term(run, code) ||
        !run_to_number(run, at + 1, false))
        return false;
    uint64_t offset = root(run, at)->number, length = root(run, at + 1)->number;
    drop_to(run, at);
    struct aml_name *new = declare(run, code, &path, AML_REGION);
    if (!new)
        return false;
    new->flags = space;
    new->bits = length > UINT32_MAX ? UINT32_MAX : (uint32_t)length;
    *root(run, place_of(run, new)) = (struct value){.kind = VALUE_NUMBER, .number = offset};
    return true;
}

static bool buffer_field(struct run *run, uint16_t opcode, struct aml_code *code) {
    uint32_t at = top(run);
    struct aml_path path;
    uint64_t bits = opcode == CODE_CREATE_BYTE    ? 8
                    : opcode == CODE_CREATE_WORD  ? 16
                    : opcode == CODE_CREATE_DWORD ? 32
                    : opcode == CODE_CREATE_QWORD ? 64
                                                  : 1;
    if (!run_term(run, code) || !run_term(run, code) || !run_to_number(run, at + 1, false))
        return false;
    uint64_t first = root(run, at + 1)->number;
    if (opcode == CODE_CREATE_FIELD) {
        if (!run_term(run, code) || !run_to_number(run, at + 2, false))
            return false;
        bits = root(run, at + 2)->number;
    } else if (opcode != CODE_CREATE_BIT) {
        first = first > UINT32_MAX ? first : first * 8;
    }
    if (!code_path(code, &path) || root(run, at)->kind != VALUE_BUFFER)
        return stop(run, AML_WRONG);
    struct aml_name *new = declare(run, code, &path, AML_BUFFER_FIELD);
    if (!new)
        return false;
    /* Over the end of the buffer: the name is there, without a value. */
    if (bits == 0 || first > UINT32_MAX || bits > UINT32_MAX ||
        first + bits > (uint64_t)size_of(run, at) * 8 || first + bits > UINT32_MAX)
        return stop(run, AML_WRONG);
    new->first_bit = (uint32_t)first;
    new->bits = (uint32_t)bits;
    new->flags = opcode == CODE_CREATE_FIELD; /* read as a buffer, however small it is */
    *root(run, place_of(run, new)) = *root(run, at);
    drop_to(run, at);
    return true;
}

/* An If, with the Else behind it. */
static enum flow branch(struct run *run, struct aml_code *code) {
    struct aml_code block, other;
    uint32_t at = top(run);
    if (!code_block(code, &block))
        return stop(run, AML_WRONG), FLOW_STOP;
    bool has_else = code->at < code->end && code->bytes[code->at] == CODE_ELSE;
    if (has_else) {
        code->at++;
        if (!code_block(code, &other))
            return stop(run, AML_WRONG), FLOW_STOP;
    }
    if (!run_term(run, &block) || !run_to_number(run, at, false))
        return FLOW_STOP;
    bool yes = root(run, at)->number;
    drop_to(run, at);
    return yes ? run_block(run, &block) : has_else ? run_block(run, &other) : FLOW_ON;
}

/* Ends at the latest when the steps are used up: the condition is a term. */
static enum flow loop(struct run *run, struct aml_code *code) {
    struct aml_code block;
    uint32_t at = top(run);
    if (!code_block(code, &block))
        return stop(run, AML_WRONG), FLOW_STOP;
    for (;;) {
        struct aml_code round = block;
        if (!run_term(run, &round) || !run_to_number(run, at, false))
            return FLOW_STOP;
        bool yes = root(run, at)->number;
        drop_to(run, at);
        if (!yes)
            return FLOW_ON;
        enum flow flow = run_block(run, &round);
        if (flow == FLOW_BREAK)
            return FLOW_ON;
        if (flow == FLOW_RETURN || flow == FLOW_STOP)
            return flow;
    }
}

enum flow run_statement(struct run *run, struct aml_code *code) {
    uint32_t at = top(run);
    struct aml_code after = *code;
    struct aml_path path, other;
    uint16_t opcode;
    uint8_t byte;
    bool done;
    if (!starts_name(code->bytes[code->at]) && code_opcode(&after, &opcode)) {
        struct aml_code before = *code;
        *code = after;
        switch (opcode) {
        case CODE_IF:
            return branch(run, code);
        case CODE_WHILE:
            return loop(run, code);
        case 0xa5:
            return FLOW_BREAK;
        case 0x9f:
            return FLOW_CONTINUE;
        case CODE_RETURN:
            if (!run_term(run, code))
                return FLOW_STOP;
            *root(run, run->slots + RESULT) = *root(run, at);
            drop_to(run, at);
            return FLOW_RETURN;
        case CODE_SCOPE:
        case CODE_DEVICE:
        case CODE_POWER:
        case CODE_PROCESSOR:
        case CODE_THERMAL:
        case CODE_METHOD:
            return place(run, opcode, code);
        case CODE_FIELD:
        case CODE_INDEX_FIELD:
        case CODE_BANK_FIELD:
            return fields(run, opcode, code) ? FLOW_ON : FLOW_STOP;
        case CODE_REGION:
            return region(run, code) ? FLOW_ON : FLOW_STOP;
        case CODE_CREATE_BIT:
        case CODE_CREATE_BYTE:
        case CODE_CREATE_WORD:
        case CODE_CREATE_DWORD:
        case CODE_CREATE_QWORD:
        case CODE_CREATE_FIELD:
            return buffer_field(run, opcode, code) ? FLOW_ON : FLOW_STOP;
        case CODE_NAME: {
            done = code_path(code, &path) ? run_term(run, code) && run_copy(run, at) : stop(run, AML_WRONG);
            struct aml_name *new = done ? declare(run, code, &path, AML_VALUE) : NULL;
            if (!new)
                return FLOW_STOP;
            /* For the functions that read constants. */
            new->at = path.letters_at + 4;
            new->end = code->at;
            *root(run, place_of(run, new)) = *root(run, at);
            drop_to(run, at);
            return FLOW_ON;
        }
        case CODE_ALIAS: {
            uint32_t target = code_path(code, &path) && code_path(code, &other)
                                  ? names_find(run->names, code->scope, &path)
                                  : AML_NONE;
            struct aml_name *new = target != AML_NONE ? declare(run, code, &other, AML_ALIAS) : NULL;
            if (!new)
                return stop(run, AML_NO_NAME), FLOW_STOP;
            new->target = target;
            return FLOW_ON;
        }
        case CODE_MUTEX:
        case CODE_EVENT:
            done = code_path(code, &path) && (opcode == CODE_EVENT || code_byte(code, &byte));
            return done && declare(run, code, &path, opcode == CODE_MUTEX ? AML_MUTEX : AML_EVENT)
                       ? FLOW_ON
                       : (stop(run, AML_WRONG), FLOW_STOP);
        case CODE_EXTERNAL:
            return code_path(code, &path) && code_byte(code, &byte) && code_byte(code, &byte)
                       ? FLOW_ON
                       : (stop(run, AML_WRONG), FLOW_STOP);
        default:
            *code = before;
        }
    }
    if (!run_term(run, code))
        return FLOW_STOP;
    drop_to(run, at);
    return FLOW_ON;
}

/* Every round takes at least one byte of the block. */
enum flow run_block(struct run *run, struct aml_code *code) {
    if (!enter(run))
        return FLOW_STOP;
    enum flow flow = FLOW_ON;
    while (flow == FLOW_ON && code->at < code->end) {
        uint32_t start = code->at, depth = run->depth, count = top(run), slots = run->slots;
        bool loading = run->loading;
        flow = run_statement(run, code);
        if (flow != FLOW_STOP)
            continue;
        if (run->machine->end_offset == 0) {
            run->machine->end_table = run->names->tables[code->table].address;
            run->machine->end_offset = start;
        }
        enum aml_end end = run->machine->end;
        if (!loading || end == AML_NO_ROOM || end == AML_TOO_DEEP || end == AML_TOO_LONG)
            break;
        /* While a table is loaded, the next term is tried, as the reference does. But the reference gives up
           the whole table if it was a method that failed. That happens on 5 of 662 real machines, and the
           names in the rest of the table are missing there. */
        struct code_fault fault = {ACPI_PROBLEMS, 0};
        code->at = start;
        if (!code_skip(run->names, code, 0, &fault))
            break;
        run->machine->ignored[end]++;
        run->machine->end = AML_DONE;
        run->machine->end_offset = 0;
        run->depth = depth;
        run->slots = slots;
        run->loading = true;
        drop_to(run, count);
        flow = FLOW_ON;
    }
    if (flow != FLOW_STOP)
        run->depth--;
    return flow;
}

/* The names that a method made are the last ones in the list, and the last ones below their places. */
void run_forget(struct run *run, uint32_t count) {
    struct aml_names *names = run->names;
    while (names->count > count) {
        uint32_t name = --names->count;
        struct aml_name *above = &names->list[names->list[name].parent];
        uint32_t before = AML_NONE;
        for (uint32_t i = above->first; i != name; i = names->list[i].next)
            before = i;
        if (before == AML_NONE)
            above->first = AML_NONE;
        else
            names->list[before].next = AML_NONE;
        above->last = before;
        *root(run, name) = (struct value){.kind = VALUE_NONE};
    }
}

/* What the reference answers to _OSI: the versions of Windows, and these. */
static bool knows(const uint8_t *text, uint32_t length) {
    static const char *const known[] = {
        "Windows 2000",     "Windows 2001",       "Windows 2001 SP1", "Windows 2001.1",
        "Windows 2001 SP2", "Windows 2001.1 SP1", "Windows 2006",     "Windows 2006.1",
        "Windows 2006 SP1", "Windows 2006 SP2",   "Windows 2009",     "Windows 2012",
        "Windows 2013",     "Windows 2015",       "Windows 2016",     "Windows 2017",
        "Windows 2017.2",   "Windows 2018",       "Windows 2018.2",   "Windows 2019",
        "Windows 2020",     "Windows 2021",       "Windows 2022",     "Extended Address Space Descriptor"};
    for (uint32_t i = 0; i < sizeof known / sizeof *known; i++) {
        uint32_t k = 0;
        while (k < length && known[i][k] && text[k] == (uint8_t)known[i][k])
            k++;
        if (k == length && !known[i][k])
            return true;
    }
    return false;
}

bool run_call(struct run *run, uint32_t name, uint32_t count) {
    const struct aml_name *method = &run->names->list[name];
    uint32_t at = top(run) - count, slots = run->slots, names = run->names->count, lasting = run->lasting;
    bool loading = run->loading;
    if (method->arguments != count)
        return stop(run, AML_WRONG);
    if (method->table == AML_NONE) {
        if (root(run, at)->kind != VALUE_STRING)
            return stop(run, AML_WRONG);
        bool known = knows(bytes_of(run, at), size_of(run, at));
        drop_to(run, at);
        return push_number(run, known ? UINT64_MAX : 0);
    }
    if (!enter(run))
        return false;
    uint32_t base = top(run);
    /* The places are found from their distance to each other, so every call begins at a multiple. */
    while ((top(run) - run->names->room) % SLOTS)
        if (!push(run, (struct value){.kind = VALUE_NONE}))
            return false;
    uint32_t new = top(run);
    for (uint32_t i = 0; i < SLOTS; i++) {
        bool argument = i >= ARGUMENT && i < ARGUMENT + count;
        if (!push(run, argument ? *root(run, at + i - ARGUMENT) : (struct value){.kind = VALUE_NONE}))
            return false;
    }
    run->slots = new;
    begin_call(run, names);
    run->loading = false;
    run->lasting = lasting < names ? lasting : names;
    struct aml_code code = {.bytes = run->names->tables[method->table].bytes,
                            .at = method->at,
                            .end = method->end,
                            .table = method->table,
                            .scope = name};
    enum flow flow = run_block(run, &code);
    run->slots = slots;
    run->loading = loading;
    run->lasting = lasting;
    run_forget(run, names);
    if (flow == FLOW_BREAK || flow == FLOW_CONTINUE)
        return stop(run, AML_WRONG);
    if (flow == FLOW_STOP)
        return false;
    struct value result = *root(run, new + RESULT);
    if (result.kind == VALUE_CALL)
        result = (struct value){.kind = VALUE_NONE};
    run->depth--;
    drop_to(run, base);
    if (!push(run, result))
        return false;
    /* The place of the first argument, or a new one. */
    return keep_top(run, at);
}
