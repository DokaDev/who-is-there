/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Terms: everything in AML that can have a value. */

#include "machine.h"

/* The place of a local or an argument. There is none where the number of a bank is looked for because the
   caller of the library asks for a field in it. */
static bool slot_of(struct run *run, uint8_t opcode, uint32_t *at) {
    *at = run->slots + opcode - 0x60;
    return run->slots + SLOTS <= top(run) || stop(run, AML_WRONG);
}

/* A place to store something, or something to look at without its value. */
static bool reference(struct run *run, struct aml_code *code, char letter) {
    uint8_t next = code->at < code->end ? code->bytes[code->at] : CODE_ONES;
    if (letter == 'T' && next == CODE_ZERO) {
        code->at++;
        return push(run, (struct value){.kind = VALUE_NONE});
    }
    if (next >= 0x60 && next <= 0x6e) {
        uint32_t slot;
        code->at++;
        return slot_of(run, next, &slot) &&
               push(run, (struct value){.kind = VALUE_SLOT,
                                        .object = slot,
                                        .number = root(run, run->slots + RESULT)->number});
    }
    if (next == CODE_EXTENDED && code->end - code->at >= 2 && code->bytes[code->at + 1] == 0x31) {
        code->at += 2; /* Debug: what is stored there goes nowhere */
        return push(run, (struct value){.kind = VALUE_NONE});
    }
    if (!starts_name(next))
        return run_term(run, code);
    struct aml_code before = *code;
    struct aml_path path;
    if (!code_path(code, &path))
        return stop(run, AML_WRONG);
    uint32_t name = names_find(run->names, code->scope, &path);
    if (name == AML_NONE)
        return stop(run, AML_NO_NAME);
    if (letter == 'T' && run->names->list[name].kind == AML_METHOD) {
        *code = before;
        return run_term(run, code);
    }
    return push(run, reference_to(run, name));
}

/* A name in a package is not called. If it has a value, that is taken; if it is not there, the element is
   empty. In the reference a number or a string is the same object for the name and the package: what is
   stored in the name later changes the package too, but not a copy of the package. Two cases are not done: a
   name that a method made, and a new package in a local, which the reference does not copy. */
static bool push_element(struct run *run, uint32_t scope, const struct aml_path *path) {
    uint32_t name = names_find(run->names, scope, path);
    if (name == AML_NONE)
        return push(run, (struct value){.kind = VALUE_NONE});
    uint8_t kind = run->names->list[name].kind, held = root(run, name)->kind;
    if (kind == AML_VALUE && name < run->lasting && (held == VALUE_NUMBER || held == VALUE_STRING))
        return push(run, (struct value){.kind = VALUE_SAME, .object = name});
    if (kind == AML_VALUE ? root(run, name)->kind != VALUE_NONE
                          : kind >= AML_FIELD && kind <= AML_BUFFER_FIELD)
        return run_push_name(run, name);
    return push(run, reference_to(run, name));
}

/* Looks for the names in the package at `at` that were left open, also in the packages in it. Each is taken
   out first, so a package that has itself inside is no endless loop. */
bool run_resolve(struct run *run, uint32_t at) {
    uint32_t count = top(run);
    if (!enter(run))
        return false;
    for (uint32_t i = 0; i < size_of(run, at); i++) {
        struct value *element = &values_elements(run->values, root(run, at))[i], old = *element;
        if (old.kind == VALUE_PATH) {
            *element = (struct value){.kind = VALUE_NONE};
            uint32_t table = (uint32_t)(old.number >> 32);
            struct aml_code code = {.bytes = run->names->tables[table].bytes,
                                    .at = (uint32_t)old.number,
                                    .end = run->names->tables[table].length};
            struct aml_path path;
            if (!code_path(&code, &path) || !push_element(run, old.object, &path))
                return false;
            values_elements(run->values, root(run, at))[i] = *root(run, count);
        } else if (old.kind == VALUE_PACKAGE &&
                   (!spend(run) || !push(run, old) || !run_resolve(run, count))) {
            return false;
        }
        drop_to(run, count);
    }
    run->depth--;
    return true;
}

/* Buffer and Package. */
static bool data(struct run *run, struct aml_code *code, uint8_t opcode) {
    struct aml_code block;
    uint32_t at = top(run);
    if (!code_block(code, &block))
        return stop(run, AML_WRONG);
    uint8_t elements = 0;
    if (opcode == CODE_PACKAGE) {
        if (!code_byte(&block, &elements) || !push_number(run, elements))
            return stop(run, AML_WRONG);
    } else if (!run_term(run, &block) || !run_to_number(run, at, false)) {
        return false;
    }
    uint64_t size = root(run, at)->number;
    if (opcode == CODE_BUFFER) {
        uint32_t given = block.end - block.at;
        if (!push_object(run, VALUE_BUFFER, size > given ? size : given))
            return false;
        for (uint32_t i = 0; i < given; i++)
            bytes_of(run, at + 1)[i] = block.bytes[block.at + i];
        return keep_top(run, at);
    }
    if (!push_object(run, VALUE_PACKAGE, size))
        return false;
    for (uint64_t i = 0; block.at < block.end;) {
        /* On six of 662 real machines the length is too large, and the next declaration begins in the
           package. As the reference does, it is read to its own end, and the code goes on there. */
        if (block.bytes[block.at] == CODE_NAME) {
            struct aml_code beyond = block;
            beyond.end = code->end;
            if (run_statement(run, &beyond) != FLOW_ON)
                return false;
            block.at = beyond.at;
            continue;
        }
        if (starts_name(block.bytes[block.at])) {
            struct aml_path path;
            struct value later = {
                .kind = VALUE_PATH, .object = block.scope, .number = (uint64_t)block.table << 32 | block.at};
            if (!code_path(&block, &path))
                return stop(run, AML_WRONG);
            /* While a table is loaded the name can be one that comes later. */
            if (run->loading ? !push(run, later) : !push_element(run, block.scope, &path))
                return false;
        } else if (!run_term(run, &block)) {
            return false;
        }
        if (i < size)
            values_elements(run->values, root(run, at + 1))[i++] = *root(run, at + 2);
        drop_to(run, at + 2);
    }
    if (block.at > code->at)
        code->at = block.at;
    return keep_top(run, at);
}

static bool index_of(struct run *run, uint32_t at) {
    struct value object = *root(run, at);
    if (!is_data(object.kind))
        return stop(run, object.kind == VALUE_NONE ? AML_NO_VALUE : AML_WRONG);
    if (!run_to_number(run, at + 1, false))
        return false;
    uint64_t index = root(run, at + 1)->number;
    if (index >= size_of(run, at))
        return stop(run, AML_WRONG);
    return push(
        run, (struct value){
                 .kind = VALUE_ELEMENT, .of = object.kind, .object = root(run, at)->object, .number = index});
}

/* What ObjectType says, as the reference numbers it. */
static bool push_type(struct run *run, struct value value) {
    static const uint8_t kinds[AML_KINDS] = {
        [AML_DEVICE] = 6,     [AML_PROCESSOR] = 12, [AML_POWER] = 11, [AML_THERMAL] = 13,
        [AML_METHOD] = 8,     [AML_REGION] = 10,    [AML_FIELD] = 5,  [AML_INDEX_FIELD] = 5,
        [AML_BANK_FIELD] = 5, [AML_MUTEX] = 9,      [AML_EVENT] = 7,  [AML_BUFFER_FIELD] = 14};
    /* A reference in a reference is followed as often as there are places on the stack. */
    for (uint32_t i = 0; i < top(run); i++) {
        if ((value.kind == VALUE_NAME || value.kind == VALUE_SLOT) && !is_there(run, &value))
            return false;
        if (value.kind == VALUE_NAME && run->names->list[value.object].kind != AML_VALUE)
            return push_number(run, kinds[run->names->list[value.object].kind]);
        if (value.kind == VALUE_NAME || value.kind == VALUE_SLOT) {
            value = *root(run, value.object);
        } else if (value.kind == VALUE_ELEMENT) {
            struct value object = {.kind = value.of, .object = value.object};
            if (value.of != VALUE_PACKAGE)
                return push_number(run, 14);
            value = values_element(run->values, &object, value.number);
        } else {
            break;
        }
    }
    static const uint8_t types[] = {
        [VALUE_NONE] = 0, [VALUE_NUMBER] = 1, [VALUE_STRING] = 2, [VALUE_BUFFER] = 3, [VALUE_PACKAGE] = 4};
    return push_number(run, value.kind < sizeof types ? types[value.kind] : 0);
}

static uint64_t to_bcd(uint64_t number) {
    uint64_t result = 0;
    for (uint32_t i = 0; i < 16; i++, number /= 10)
        result |= number % 10 << 4 * i;
    return result;
}

static uint64_t from_bcd(uint64_t number) {
    uint64_t result = 0, unit = 1;
    for (uint32_t i = 0; i < 16; i++, unit *= 10)
        result += (number >> 4 * i & 15) * unit;
    return result;
}

/* The operations on two numbers. False if there is no such one. */
static bool calculate(uint16_t opcode, uint64_t a, uint64_t b, uint64_t *result) {
    switch (opcode) {
    case 0x72:
        *result = a + b;
        return true;
    case 0x74:
        *result = a - b;
        return true;
    case 0x77:
        *result = a * b;
        return true;
    case 0x79:
        *result = b < 64 ? a << b : 0;
        return true;
    case 0x7a:
        *result = b < 64 ? a >> b : 0;
        return true;
    case 0x7b:
        *result = a & b;
        return true;
    case 0x7c:
        *result = ~(a & b);
        return true;
    case 0x7d:
        *result = a | b;
        return true;
    case 0x7e:
        *result = ~(a | b);
        return true;
    case 0x7f:
        *result = a ^ b;
        return true;
    default:
        return false;
    }
}

/* What an operation does with its arguments, which are on the stack from `at` on. Leaves the result on top.
 */
static bool operate(struct run *run, uint16_t opcode, uint32_t at, uint32_t scope) {
    uint64_t a, b, result = 0;
    uint32_t count = top(run);
    int order;
    if (opcode >= 0x72 && opcode <= 0x7f && opcode != 0x73 && opcode != 0x75 && opcode != 0x76 &&
        opcode != 0x78) {
        if (!run_to_number(run, at, false) || !run_to_number(run, at + 1, false))
            return false;
        a = root(run, at)->number, b = root(run, at + 1)->number;
        return calculate(opcode, a, b, &result) && push_number(run, result) && run_store_result(run, at + 2);
    }
    const struct aml_registers *registers = &run->machine->registers;
    switch (opcode) {
    case 0x70: /* Store */
        return push(run, *root(run, at)) && run_store_result(run, at + 1);
    case CODE_COPY: {
        struct value to = *root(run, at + 1);
        if (root(run, at)->kind == VALUE_NONE)
            return stop(run, AML_NO_VALUE);
        if (!push(run, *root(run, at)) || !run_copy(run, count))
            return false;
        if ((to.kind == VALUE_NAME || to.kind == VALUE_SLOT) && !is_there(run, &to))
            return false;
        if (to.kind == VALUE_NAME && run->names->list[to.object].kind != AML_VALUE)
            return stop(run, AML_UNKNOWN);
        if (to.kind != VALUE_NAME && to.kind != VALUE_SLOT)
            return stop(run, AML_WRONG);
        if (to.kind == VALUE_NAME)
            values_part(run->values, to.object);
        *root(run, to.object) = *root(run, count);
        return true;
    }
    case 0x73:
        return run_concatenate(run, at) && run_store_result(run, at + 2);
    case 0x84:
        return run_join_resources(run, at) && run_store_result(run, at + 2);
    case 0x75: /* Increment, Decrement */
    case 0x76:
        if (!push(run, *root(run, at)) || !run_follow(run, count) || !run_to_number(run, count, false))
            return false;
        root(run, count)->number = (root(run, count)->number + (opcode == 0x75 ? 1 : UINT64_MAX)) & run->mask;
        return run_store_result(run, at);
    case 0x78: /* Divide: rest, then quotient */
    case 0x85: /* Mod */
        if (!run_to_number(run, at, false) || !run_to_number(run, at + 1, false))
            return false;
        a = root(run, at)->number, b = root(run, at + 1)->number;
        if (b == 0)
            return stop(run, AML_WRONG);
        if (!push_number(run, a % b) || !run_store_result(run, at + 2))
            return false;
        return opcode == 0x85 || (push_number(run, a / b) && run_store_result(run, at + 3));
    case 0x80: /* Not */
    case 0x81: /* FindSetLeftBit, FindSetRightBit: 1 for the lowest bit, 0 for none */
    case 0x82:
    case 0x5b28: /* FromBCD, ToBCD */
    case 0x5b29:
        if (!run_to_number(run, at, false))
            return false;
        a = root(run, at)->number;
        if (opcode == 0x80)
            result = ~a;
        else if (opcode == 0x81)
            for (; a; a >>= 1)
                result++;
        else if (opcode == 0x82)
            result = a ? (uint64_t)__builtin_ctzll(a) + 1 : 0;
        else
            result = opcode == 0x5b28 ? from_bcd(a) : to_bcd(a);
        return push_number(run, result) && run_store_result(run, at + 1);
    case 0x71: /* RefOf */
        return push(run, *root(run, at));
    case 0x83: { /* DerefOf */
        if (!push(run, *root(run, at)))
            return false;
        if (root(run, at)->kind != VALUE_STRING)
            return run_follow(run, count);
        /* A string is a path. */
        char path[64];
        uint32_t size = size_of(run, at);
        if (size >= sizeof path)
            return stop(run, AML_WRONG);
        for (uint32_t i = 0; i < size; i++)
            path[i] = (char)bytes_of(run, at)[i];
        path[size] = 0;
        uint32_t name = aml_find(run->names, scope, path);
        if (name == AML_NONE)
            return stop(run, AML_NO_NAME);
        drop_to(run, count);
        return run_push_name(run, name);
    }
    case 0x87: /* SizeOf. Every round costs a step: a reference can lead to itself */
        if (!push(run, *root(run, at)))
            return false;
        while (root(run, count)->kind == VALUE_NAME || root(run, count)->kind == VALUE_ELEMENT) {
            struct value value = *root(run, count);
            if (value.kind == VALUE_NAME && !is_there(run, &value))
                return false;
            if (value.kind == VALUE_NAME && run->names->list[value.object].kind != AML_VALUE)
                return stop(run, AML_WRONG);
            if (!spend(run) || !run_follow(run, count))
                return false;
        }
        if (!is_data(root(run, count)->kind))
            return stop(run, AML_WRONG);
        result = size_of(run, count);
        return push_number(run, result);
    case 0x8e: /* ObjectType */
        return push_type(run, *root(run, at));
    case 0x88:
        return index_of(run, at) && run_store_result(run, at + 2);
    case 0x9e:
        return run_mid(run, at) && run_store_result(run, at + 3);
    case 0x90: /* LAnd, LOr, LNot */
    case 0x91:
    case 0x92:
        if (!run_to_number(run, at, false) || (opcode != 0x92 && !run_to_number(run, at + 1, false)))
            return false;
        a = root(run, at)->number;
        b = opcode == 0x92 ? 0 : root(run, at + 1)->number;
        return push_number(run, (opcode == 0x90 ? a && b : opcode == 0x91 ? a || b : !a) ? UINT64_MAX : 0);
    case 0x93: /* LEqual, LGreater, LLess */
    case 0x94:
    case 0x95:
        if (!run_compare(run, at, &order))
            return false;
        return push_number(run, (opcode == 0x93   ? !order
                                 : opcode == 0x94 ? order > 0
                                                  : order < 0)
                                    ? UINT64_MAX
                                    : 0);
    case 0x96: /* ToBuffer, ToDecimalString, ToHexString, ToInteger */
    case 0x97:
    case 0x98:
    case 0x99:
        if (!push(run, *root(run, at)) || !run_copy(run, count))
            return false;
        if (opcode == 0x96   ? !run_to_buffer(run, count)
            : opcode == 0x99 ? !run_to_number(run, count, true)
                             : !run_to_string(run, count, opcode == 0x97 ? TEXT_DECIMAL : TEXT_HEX))
            return false;
        return run_store_result(run, at + 1);
    case 0x9c: { /* ToString: up to a 0, or to the length that is given */
        if (!run_to_buffer(run, at) || !run_to_number(run, at + 1, false))
            return false;
        uint64_t length = 0, most = root(run, at + 1)->number;
        while (length < size_of(run, at) && length < most && bytes_of(run, at)[length])
            length++;
        if (!push_object(run, VALUE_STRING, length))
            return false;
        for (uint64_t i = 0; i < length; i++)
            bytes_of(run, count)[i] = bytes_of(run, at)[i];
        return run_store_result(run, at + 2);
    }
    case 0x86:   /* Notify: nobody listens */
    case 0x5b27: /* Release: one thing runs at a time */
    case 0xa3:   /* Noop, BreakPoint */
    case 0xcc:
        return push(run, (struct value){.kind = VALUE_NONE});
    case 0x5b24: /* Signal, Wait, Reset: how often it was signaled is kept as the value of the name */
    case 0x5b25:
    case 0x5b26: {
        struct value name = *root(run, at);
        if (name.kind == VALUE_NAME && !is_there(run, &name))
            return false;
        if (name.kind != VALUE_NAME || run->names->list[name.object].kind != AML_EVENT)
            return stop(run, AML_WRONG);
        struct value *event = root(run, name.object);
        if (opcode != 0x5b25) {
            *event = (struct value){.kind = VALUE_NUMBER, .number = opcode == 0x5b24 ? event->number + 1 : 0};
            return push(run, (struct value){.kind = VALUE_NONE});
        }
        if (!run_to_number(run, at + 1, false))
            return false;
        if (event->number > 0) {
            event->number--;
            return push_number(run, 0);
        }
        /* Nothing else runs that could signal it, so the time runs out. 0xffff is without a limit. */
        a = root(run, at + 1)->number & 0xffff;
        if (a == 0xffff)
            return stop(run, AML_TOO_LONG);
        registers->wait(registers->context, a * 1000, true);
        return push_number(run, UINT64_MAX);
    }
    case 0x5b23: /* Acquire: 0, it was not in use */
        return push_number(run, 0);
    case 0x5b21: /* Stall, Sleep */
    case 0x5b22:
        if (!run_to_number(run, at, false))
            return false;
        a = root(run, at)->number;
        registers->wait(registers->context, opcode == 0x5b22 ? a * 1000 : a, opcode == 0x5b22);
        return push(run, (struct value){.kind = VALUE_NONE});
    case 0x5b30: /* Revision: of the interpreter. The reference has the date of its version here */
        return stop(run, AML_UNKNOWN);
    case 0x5b33:
        return push_number(run, registers->timer(registers->context));
    default:
        return stop(run, AML_UNKNOWN);
    }
}

/* Whether a name is there. If so, the target gets a reference to it. */
static bool cond_ref_of(struct run *run, struct aml_code *code) {
    uint32_t at = top(run);
    struct aml_path path;
    if (code->at < code->end && starts_name(code->bytes[code->at])) {
        if (!code_path(code, &path))
            return stop(run, AML_WRONG);
        uint32_t name = names_find(run->names, code->scope, &path);
        if (!push(run, name == AML_NONE ? (struct value){.kind = VALUE_NONE} : reference_to(run, name)))
            return false;
    } else if (!reference(run, code, 'r')) {
        return false;
    }
    bool there = root(run, at)->kind != VALUE_NONE;
    if (!reference(run, code, 'T') || (there && !run_store(run, at, at + 1)))
        return false;
    drop_to(run, at);
    return push_number(run, there ? UINT64_MAX : 0);
}

/* Match: the first element from an index on for which both comparisons are true, or all ones. */
static bool match(struct run *run, struct aml_code *code) {
    uint32_t at = top(run);
    uint8_t first, second;
    if (!run_term(run, code) || !code_byte(code, &first) || !run_term(run, code) ||
        !code_byte(code, &second) || !run_term(run, code) || !run_term(run, code))
        return stop(run, AML_WRONG);
    if (root(run, at)->kind != VALUE_PACKAGE || first > 5 || second > 5)
        return stop(run, AML_WRONG);
    if (!run_to_number(run, at + 3, false))
        return false;
    uint64_t found = UINT64_MAX;
    for (uint64_t i = root(run, at + 3)->number; i < size_of(run, at) && found == UINT64_MAX; i++) {
        bool all = true;
        for (uint32_t k = 0; k < 2 && all; k++) {
            uint8_t how = k ? second : first;
            struct value element = values_element(run->values, root(run, at), i);
            if (how == 0) /* always true */
                continue;
            /* An element that is no data does not match. */
            if (element.kind != VALUE_NUMBER && element.kind != VALUE_STRING &&
                element.kind != VALUE_BUFFER) {
                all = false;
                break;
            }
            /* The element gets the type of the operand. */
            int order;
            if (!push(run, *root(run, at + 1 + k)) || !push(run, element) ||
                !run_compare(run, at + 4, &order))
                return false;
            order = -order;
            all = how == 1   ? order == 0
                  : how == 2 ? order <= 0
                  : how == 3 ? order < 0
                  : how == 4 ? order >= 0
                             : order > 0;
            drop_to(run, at + 4);
        }
        if (all)
            found = i;
    }
    drop_to(run, at);
    return push_number(run, found);
}

/* A term with its value on top of the stack: VALUE_NONE if it has none. */
bool run_term(struct run *run, struct aml_code *code) {
    uint32_t at = top(run), start = code->at;
    if (!spend(run))
        return false;
    if (code->at >= code->end)
        return stop(run, AML_WRONG);
    if (!enter(run))
        return false;
    uint8_t next = code->bytes[code->at];
    uint64_t number;
    const uint8_t *text;
    uint32_t length;
    bool done;
    if (starts_name(next)) {
        struct aml_path path;
        if (!code_path(code, &path))
            return stop(run, AML_WRONG);
        uint32_t name = names_find(run->names, code->scope, &path);
        if (name == AML_NONE) {
            code->at = start;
            return stop(run, AML_NO_NAME);
        }
        if (run->names->list[name].kind == AML_METHOD) {
            uint32_t count = run->names->list[name].arguments;
            for (uint32_t i = 0; i < count; i++) {
                if (!run_term(run, code))
                    return false;
                if (root(run, at + i)->kind == VALUE_NONE)
                    return stop(run, AML_NO_VALUE);
            }
            done = run_call(run, name, count);
        } else {
            done = run_push_name(run, name);
        }
    } else if (code_number(code, &number)) {
        done = push_number(run, number);
    } else if (code_string(code, &text, &length)) {
        done = push_object(run, VALUE_STRING, length);
        for (uint32_t i = 0; done && i < length; i++)
            bytes_of(run, at)[i] = text[i];
    } else if (next >= 0x60 && next <= 0x6e) {
        uint32_t slot;
        code->at++;
        done = slot_of(run, next, &slot) &&
               (root(run, slot)->kind == VALUE_NONE ? stop(run, AML_NO_VALUE) : push(run, *root(run, slot)));
    } else {
        uint16_t opcode;
        if (!code_opcode(code, &opcode))
            return stop(run, AML_WRONG);
        const char *arguments = code_arguments(opcode);
        if (!arguments)
            return stop(run, AML_WRONG);
        if (opcode == CODE_BUFFER || opcode == CODE_PACKAGE || opcode == CODE_VAR_PACKAGE) {
            done = data(run, code, (uint8_t)opcode);
        } else if (opcode == 0x5b12) {
            done = cond_ref_of(run, code);
        } else if (opcode == 0x89) {
            done = match(run, code);
        } else {
            for (; *arguments; arguments++) {
                uint8_t low, high;
                if (*arguments == 't' ? !run_term(run, code)
                    : *arguments == 'T' || *arguments == 'r'
                        ? !reference(run, code, *arguments)
                        : *arguments != 'w' || !code_byte(code, &low) || !code_byte(code, &high))
                    return stop(run, AML_UNKNOWN);
            }
            done = operate(run, opcode, at, code->scope);
        }
    }
    if (!done)
        return false;
    run->depth--;
    return keep_top(run, at);
}
