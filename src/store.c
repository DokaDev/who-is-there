/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Names and references: what they stand for, and storing there. */

#include "machine.h"

/* What a name stands for, where a value is wanted. */
bool run_push_name(struct run *run, uint32_t name) {
    if (name >= run->names->count)
        return stop(run, AML_NO_NAME);
    switch ((enum aml_kind)run->names->list[name].kind) {
    case AML_VALUE:
        if (root(run, name)->kind == VALUE_NONE)
            return stop(run, AML_NO_VALUE);
        if (run->open && root(run, name)->kind == VALUE_PACKAGE && !run_resolve(run, name))
            return false;
        return push(run, *root(run, name));
    case AML_FIELD:
    case AML_INDEX_FIELD:
    case AML_BANK_FIELD:
    case AML_BUFFER_FIELD:
        return run_read_field(run, name);
    case AML_METHOD:
        return run_call(run, name, 0);
    default:
        return push(run, reference_to(run, name));
    }
}

/* What the reference at `at` leads to takes its place. */
bool run_follow(struct run *run, uint32_t at) {
    struct value value = *root(run, at);
    uint32_t count = top(run);
    switch (value.kind) {
    case VALUE_NAME:
        if (!is_there(run, &value) || !run_push_name(run, value.object))
            return false;
        break;
    case VALUE_SLOT:
        if (!is_there(run, &value) || !push(run, *root(run, value.object)))
            return false;
        break;
    case VALUE_ELEMENT: {
        struct value object = {.kind = value.of, .object = value.object};
        if (value.number >= values_size(run->values, &object))
            return stop(run, AML_WRONG);
        if (value.of != VALUE_PACKAGE) {
            if (!push_number(run, values_bytes(run->values, &object)[value.number]))
                return false;
        } else if (!push(run, values_element(run->values, &object, value.number))) {
            return false;
        }
        break;
    }
    case VALUE_NONE:
        return stop(run, AML_NO_VALUE);
    default:
        return stop(run, AML_WRONG);
    }
    if (root(run, count)->kind == VALUE_NONE)
        return stop(run, AML_NO_VALUE);
    *root(run, at) = *root(run, count);
    drop_to(run, count);
    return true;
}

/* Bytes into an object that stays, with 0 behind them: fields of a buffer keep their buffer. */
static void fill(struct run *run, const struct value *to, uint32_t from) {
    uint32_t size = values_size(run->values, to), given = size_of(run, from);
    for (uint32_t i = 0; i < size; i++)
        values_bytes(run->values, to)[i] = i < given ? bytes_of(run, from)[i] : 0;
}

static bool store_in_name(struct run *run, uint32_t from, uint32_t name) {
    if (name >= run->names->count)
        return stop(run, AML_NO_NAME);
    enum aml_kind kind = (enum aml_kind)run->names->list[name].kind;
    if (kind >= AML_FIELD && kind <= AML_BUFFER_FIELD)
        return run_write_field(run, name, from);
    if (kind != AML_VALUE)
        return stop(run, AML_WRONG);
    switch (root(run, name)->kind) {
    case VALUE_NUMBER:
        if (!run_to_number(run, from, false))
            return false;
        break;
    case VALUE_STRING:
        if (!run_to_string(run, from, TEXT_IMPLICIT))
            return false;
        break;
    case VALUE_BUFFER:
        if (!run_to_buffer(run, from))
            return false;
        if (size_of(run, name) != 0) {
            fill(run, root(run, name), from);
            return true;
        }
        break;
    case VALUE_PACKAGE:
        if (root(run, from)->kind != VALUE_PACKAGE)
            return stop(run, AML_WRONG);
        break;
    default:
        break;
    }
    if (!run_copy(run, from))
        return false;
    *root(run, name) = *root(run, from);
    return true;
}

/* The value at `from` to where the reference at `to` leads. `from` may be converted by it. */
bool run_store(struct run *run, uint32_t from, uint32_t to) {
    struct value target = *root(run, to);
    if (root(run, from)->kind == VALUE_NONE && target.kind != VALUE_NONE)
        return stop(run, AML_NO_VALUE);
    switch (target.kind) {
    case VALUE_NONE:
        return true;
    case VALUE_NAME:
        return is_there(run, &target) && store_in_name(run, from, target.object);
    case VALUE_SLOT: {
        if (!is_there(run, &target))
            return false;
        const struct value *held = root(run, target.object);
        bool argument = (target.object - run->slots) % SLOTS >= ARGUMENT;
        if (argument &&
            (held->kind == VALUE_NAME || held->kind == VALUE_ELEMENT || held->kind == VALUE_SLOT)) {
            struct value behind = *held;
            if (behind.kind == VALUE_NAME && !is_there(run, &behind))
                return false;
            if (behind.kind == VALUE_NAME && run->names->list[behind.object].kind == AML_VALUE) {
                /* Through a reference in an argument nothing is converted. */
                if (!run_copy(run, from))
                    return false;
                values_part(run->values, behind.object);
                *root(run, behind.object) = *root(run, from);
                return true;
            }
            uint32_t count = top(run);
            if (!enter(run) || !push(run, behind) || !run_store(run, from, count))
                return false;
            run->depth--;
            drop_to(run, count);
            return true;
        }
        if (!run_copy(run, from))
            return false;
        *root(run, target.object) = *root(run, from);
        return true;
    }
    case VALUE_ELEMENT: {
        struct value object = {.kind = target.of, .object = target.object};
        if (target.number >= values_size(run->values, &object))
            return stop(run, AML_WRONG);
        if (target.of == VALUE_PACKAGE) {
            if (!run_copy(run, from))
                return false;
            object.object = root(run, to)->object; /* it can have moved */
            values_elements(run->values, &object)[target.number] = *root(run, from);
            return true;
        }
        const struct value *value = root(run, from);
        uint8_t byte = (uint8_t)value->number;
        if (value->kind == VALUE_STRING || value->kind == VALUE_BUFFER)
            byte = size_of(run, from) ? bytes_of(run, from)[0] : 0;
        else if (value->kind != VALUE_NUMBER)
            return stop(run, AML_WRONG);
        values_bytes(run->values, &object)[target.number] = byte;
        return true;
    }
    default:
        return stop(run, AML_WRONG);
    }
}

/* A copy of the result goes to a target, so that a conversion does not change the result. */
bool run_store_result(struct run *run, uint32_t to) {
    if (root(run, to)->kind == VALUE_NONE)
        return true;
    uint32_t result = top(run) - 1;
    if (!push(run, *root(run, result)) || !run_store(run, result + 1, to))
        return false;
    drop_to(run, result + 1);
    return true;
}
