/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef WHO_VALUES_H
#define WHO_VALUES_H

/* Room for the values that AML makes while it runs. Not for the users of the library. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum value_kind {
    VALUE_NONE, /* nothing was stored here */
    VALUE_NUMBER,
    VALUE_STRING, /* `object` has the bytes, without a 0 at the end */
    VALUE_BUFFER,
    VALUE_PACKAGE, /* `object` has values */
    /* References, to the name `object` and to a local or an argument, with its place on the stack in
       `object`. `number` is that of the call whose name or local it is, 0 for a name that stays. */
    VALUE_NAME,
    VALUE_SLOT,
    VALUE_ELEMENT, /* a reference to the element `number` of `object` */
    VALUE_PATH,    /* in a package: a name that is looked for later, from the place `object`. `number` is the
                      table << 32 | the offset of the name in it */
    VALUE_SAME,    /* in a package: the number or the string that the name `object` has now */
    VALUE_CALL,    /* a call that is running: its `number`, and how many names were there before, `object` */
};

struct value {
    uint8_t kind;
    uint8_t of;      /* of an element: VALUE_STRING, VALUE_BUFFER or VALUE_PACKAGE */
    uint32_t object; /* where it is in the room */
    uint64_t number;
};

/* What has more than a number is an object in one half of the room. If that is full, all objects that can
   still be reached are copied to the other half. They can be reached from the roots only, so a value that is
   used after something was made has to be in one of them, and no pointer to an object stays valid. */
struct values {
    struct value *roots; /* the values of the names, then the stack */
    uint32_t root_count; /* in use */
    uint32_t root_room;
    uint8_t *room;
    uint32_t half;  /* bytes in each half */
    uint32_t used;  /* in the half that is in use */
    bool second;    /* which one that is */
    uint64_t calls; /* so far, for their numbers: none of them comes twice */
};

/* Takes the room, which has to be aligned to 8. False if it is too small for the roots. */
bool values_start(struct values *values, uint8_t *room, uint32_t size, uint32_t root_room);

/* A new object: `size` bytes, or `size` values of a package, all 0. False if there is no room. */
bool values_make(struct values *values, enum value_kind kind, uint32_t size, struct value *made);

uint32_t values_size(const struct values *values, const struct value *value);
uint8_t *values_bytes(const struct values *values, const struct value *value);
struct value *values_elements(const struct values *values, const struct value *value);
/* An element as it is now: what it stands for, if it is VALUE_SAME. */
struct value values_element(const struct values *values, const struct value *value, uint64_t index);
/* The name gets another object: the elements that are VALUE_SAME keep the old value from now on. */
void values_part(struct values *values, uint32_t name);

/* Behind the roots that are there. False if there is no room. */
bool values_push(struct values *values, struct value value);

#endif
