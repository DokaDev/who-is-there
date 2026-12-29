/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef WHO_MACHINE_H
#define WHO_MACHINE_H

/* Shared by the files that run AML, not for the users of the library. ACPICA 20250404 is the reference for
   what the language leaves open: which value is converted to what, and what is an error.

   Every function that returns bool returns false if the call has to end. The reason is in the machine then.
 */

#include "code.h"
#include "run.h"
#include "values.h"

/* The places of a call on the stack: 8 locals, 7 arguments, what it returns. Until it returns there is its
   number in the last one, as VALUE_CALL. */
enum { ARGUMENT = 8, RESULT = 15, SLOTS = 16 };

struct run {
    struct aml_machine *machine;
    struct aml_names *names;
    struct values *values; /* at the beginning of the room */
    uint64_t steps;
    uint32_t depth;
    uint32_t slots;   /* of the call that is running, or of the table that is loaded */
    uint32_t lasting; /* the names below this one stay when the outermost call is over */
    bool loading;     /* the level of a table: no method is running */
    bool open;        /* not all tables are loaded: a package can have names that are not looked for yet */
    uint64_t mask;    /* of a number */
};

/* The first reason counts. */
static inline bool stop(struct run *run, enum aml_end end) {
    if (run->machine->end == AML_DONE)
        run->machine->end = end;
    return false;
}

static inline struct value *root(const struct run *run, uint32_t at) { return &run->values->roots[at]; }
static inline uint32_t top(const struct run *run) { return run->values->root_count; }
static inline void drop_to(struct run *run, uint32_t count) { run->values->root_count = count; }

static inline bool push(struct run *run, struct value value) {
    return values_push(run->values, value) || stop(run, AML_NO_ROOM);
}

static inline bool push_number(struct run *run, uint64_t number) {
    return push(run, (struct value){.kind = VALUE_NUMBER, .number = number & run->mask});
}

/* On the stack, so that it can be reached from the beginning. */
static inline bool push_object(struct run *run, enum value_kind kind, uint64_t size) {
    struct value made;
    if (size > UINT32_MAX || !values_make(run->values, kind, (uint32_t)size, &made))
        return stop(run, AML_NO_ROOM);
    return push(run, made);
}

static inline bool spend(struct run *run) {
    if (run->steps == 0)
        return stop(run, AML_TOO_LONG);
    run->steps--;
    return true;
}

static inline uint32_t size_of(const struct run *run, uint32_t at) {
    return values_size(run->values, root(run, at));
}
static inline uint8_t *bytes_of(const struct run *run, uint32_t at) {
    return values_bytes(run->values, root(run, at));
}

/* The value on top moves to `at`; what lies between stays. */
static inline bool replace(struct run *run, uint32_t at) {
    *root(run, at) = *root(run, top(run) - 1);
    drop_to(run, top(run) - 1);
    return true;
}

/* The value on top takes the place of all above `count`. */
static inline bool keep_top(struct run *run, uint32_t count) {
    *root(run, count) = *root(run, top(run) - 1);
    drop_to(run, count + 1);
    return true;
}

static inline void begin_call(struct run *run, uint32_t names) {
    *root(run, run->slots + RESULT) =
        (struct value){.kind = VALUE_CALL, .object = names, .number = ++run->values->calls};
}

/* The number of the call that made a name, 0 if the name stays. That is the innermost one that began when the
   name was not there yet. The places of the calls lie at multiples of SLOTS, with other values between them.
 */
static inline uint64_t made_by(const struct run *run, uint32_t name) {
    for (uint32_t at = run->slots; name >= run->lasting; at -= SLOTS) {
        const struct value *call = root(run, at + RESULT);
        if (call->kind == VALUE_CALL && call->object <= name)
            return call->number;
    }
    return 0;
}

static inline struct value reference_to(const struct run *run, uint32_t name) {
    return (struct value){.kind = VALUE_NAME, .object = name, .number = made_by(run, name)};
}

/* What a reference leads to can be gone: the call is over whose local or name it was. Its place can be in use
   again, by another call or by the same method. */
static inline bool is_there(struct run *run, const struct value *value) {
    bool there;
    if (value->kind == VALUE_NAME) {
        there = value->object < run->names->count && made_by(run, value->object) == value->number;
    } else {
        uint32_t last = value->object - (value->object - run->names->room) % SLOTS + RESULT;
        there = last < top(run) && root(run, last)->kind == VALUE_CALL &&
                root(run, last)->number == value->number;
    }
    return there || stop(run, AML_GONE);
}

static inline bool enter(struct run *run) {
    if (run->depth == AML_DEEPEST_RUN)
        return stop(run, AML_TOO_DEEP);
    if (++run->depth > run->machine->deepest)
        run->machine->deepest = run->depth;
    return true;
}

static inline bool is_data(uint8_t kind) {
    return kind == VALUE_STRING || kind == VALUE_BUFFER || kind == VALUE_PACKAGE;
}

/* convert.c. Each works on a place in the stack and leaves the result there; what lies above stays. */

enum text { TEXT_IMPLICIT, TEXT_HEX, TEXT_DECIMAL };

/* An object of its own, with everything in it. */
bool run_copy(struct run *run, uint32_t at);
/* `asked`: by ToInteger, which reads a string in another way than a conversion that nothing asks for. */
bool run_to_number(struct run *run, uint32_t at, bool asked);
bool run_to_buffer(struct run *run, uint32_t at);
bool run_to_string(struct run *run, uint32_t at, enum text form);
/* These take what is at `at` and behind it. Less than 0, 0 or more in `*order`; the others push the result.
 */
bool run_compare(struct run *run, uint32_t at, int *order);
bool run_concatenate(struct run *run, uint32_t at);
bool run_join_resources(struct run *run, uint32_t at);
bool run_mid(struct run *run, uint32_t at);

/* store.c */

/* What a name stands for where a value is wanted: a method is called. */
bool run_push_name(struct run *run, uint32_t name);
/* What the reference at `at` leads to takes its place. */
bool run_follow(struct run *run, uint32_t at);
/* The value at `from` to where the reference at `to` leads. `from` may be converted by it. */
bool run_store(struct run *run, uint32_t from, uint32_t to);
/* The value on top to where the reference at `to` leads, and stays on top as it is. */
bool run_store_result(struct run *run, uint32_t to);

/* fields.c */

bool run_read_field(struct run *run, uint32_t name); /* pushes it */
bool run_write_field(struct run *run, uint32_t name, uint32_t from);
/* Whether a device says so now, in a constant or by what a method returns. */
bool run_says(struct run *run, uint32_t device, const char *letters, const char *id, bool *yes);

/* terms.c */

/* Pushes the value of a term: VALUE_NONE if it has none. */
bool run_term(struct run *run, struct aml_code *code);
/* Looks for the names in the package at `at` that were left open, also in the packages in it. */
bool run_resolve(struct run *run, uint32_t at);

/* run.c */

enum flow { FLOW_ON, FLOW_BREAK, FLOW_CONTINUE, FLOW_RETURN, FLOW_STOP };

enum flow run_statement(struct run *run, struct aml_code *code);
enum flow run_block(struct run *run, struct aml_code *code);
/* The arguments are the last `count` values on the stack. What it returns takes their place. */
bool run_call(struct run *run, uint32_t name, uint32_t count);
/* The names from `count` on are gone: a method made them. */
void run_forget(struct run *run, uint32_t count);

#endif
