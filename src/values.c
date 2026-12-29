/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Memory for the values of AML, in the room of the caller. */

#include "values.h"

/* With the address sanitizer there is a gap behind every object that must not be touched, and nothing of the
   room can be touched that has no object in it: what is not used yet, and the other half. */
#if __has_feature(address_sanitizer)
#include <sanitizer/asan_interface.h>
enum { GAP = 8 };
static void close(const void *at, uint64_t size) { __asan_poison_memory_region(at, size); }
static void open(const void *at, uint64_t size) { __asan_unpoison_memory_region(at, size); }
#else
enum { GAP = 0 };
static void close(const void *at, uint64_t size) { (void)at, (void)size; }
static void open(const void *at, uint64_t size) { (void)at, (void)size; }
#endif

struct object {
    uint32_t size;  /* bytes, or values of a package */
    uint32_t moved; /* while copying: where it is in the other half, plus 1 */
    uint8_t kind;
};

enum { HEAD = 16 };
_Static_assert(sizeof(struct object) <= HEAD && sizeof(struct value) == 16,
               "both keep the room aligned to 8");

static uint8_t *half(const struct values *values, bool second) {
    return values->room + (second ? values->half : 0);
}

static struct object *object_at(uint8_t *base, uint32_t at) { return (struct object *)(void *)(base + at); }

static uint64_t used_size(enum value_kind kind, uint32_t size) {
    return HEAD + (kind == VALUE_PACKAGE ? (uint64_t)size * sizeof(struct value) : size);
}

/* With what is left free behind it. */
static uint64_t whole_size(enum value_kind kind, uint32_t size) {
    return ((used_size(kind, size) + 7) & ~(uint64_t)7) + GAP;
}

static bool has_object(const struct value *value) {
    return value->kind == VALUE_STRING || value->kind == VALUE_BUFFER || value->kind == VALUE_PACKAGE ||
           value->kind == VALUE_ELEMENT;
}

bool values_start(struct values *values, uint8_t *room, uint32_t size, uint32_t root_room) {
    uint64_t roots = (uint64_t)root_room * sizeof(struct value);
    if (roots > size)
        return false;
    *values = (struct values){.roots = (struct value *)(void *)room,
                              .root_room = root_room,
                              .room = room + roots,
                              .half = (uint32_t)(size - roots) / 2 & ~7u};
    open(room, size);
    close(values->room, 2 * (uint64_t)values->half);
    return true;
}

/* Copies the object of `value` if that has not been done yet, and lets `value` point to the copy. */
static void move(uint8_t *from, uint8_t *to, uint32_t *used, struct value *value) {
    if (!has_object(value))
        return;
    struct object *old = object_at(from, value->object);
    if (old->moved == 0) {
        uint64_t size = used_size((enum value_kind)old->kind, old->size);
        open(to + *used, size);
        for (uint64_t i = 0; i < size; i++)
            to[*used + i] = from[value->object + i];
        old->moved = *used + 1;
        *used += (uint32_t)whole_size((enum value_kind)old->kind, old->size);
    }
    value->object = old->moved - 1;
}

/* Each object is copied once, so the copies need no more room than the objects had, and the second loop comes
   to the end of them. */
static void collect(struct values *values) {
    uint8_t *from = half(values, values->second), *to = half(values, !values->second);
    uint32_t used = 0;
    for (uint32_t i = 0; i < values->root_count; i++)
        move(from, to, &used, &values->roots[i]);
    for (uint32_t at = 0; at < used;) {
        const struct object *object = object_at(to, at);
        struct value *elements = (struct value *)(void *)(to + at + HEAD);
        for (uint32_t i = 0; object->kind == VALUE_PACKAGE && i < object->size; i++)
            move(from, to, &used, &elements[i]);
        at += (uint32_t)whole_size((enum value_kind)object->kind, object->size);
    }
    values->used = used;
    values->second = !values->second;
    close(from, values->half);
}

bool values_make(struct values *values, enum value_kind kind, uint32_t size, struct value *made) {
    uint64_t whole = whole_size(kind, size);
    if (whole > values->half - values->used)
        collect(values);
    if (whole > values->half - values->used)
        return false;
    uint8_t *base = half(values, values->second);
    open(base + values->used, used_size(kind, size));
    for (uint64_t i = 0; i < used_size(kind, size); i++)
        base[values->used + i] = 0;
    struct object *object = object_at(base, values->used);
    object->size = size;
    object->kind = (uint8_t)kind;
    *made = (struct value){.kind = (uint8_t)kind, .object = values->used};
    values->used += (uint32_t)whole;
    return true;
}

uint32_t values_size(const struct values *values, const struct value *value) {
    return object_at(half(values, values->second), value->object)->size;
}

uint8_t *values_bytes(const struct values *values, const struct value *value) {
    return half(values, values->second) + value->object + HEAD;
}

struct value *values_elements(const struct values *values, const struct value *value) {
    return (struct value *)(void *)values_bytes(values, value);
}

struct value values_element(const struct values *values, const struct value *value, uint64_t index) {
    struct value element = values_elements(values, value)[index];
    return element.kind == VALUE_SAME ? values->roots[element.object] : element;
}

void values_part(struct values *values, uint32_t name) {
    uint8_t *base = half(values, values->second);
    for (uint32_t at = 0; at < values->used;) {
        const struct object *object = object_at(base, at);
        struct value *elements = (struct value *)(void *)(base + at + HEAD);
        for (uint32_t i = 0; object->kind == VALUE_PACKAGE && i < object->size; i++)
            if (elements[i].kind == VALUE_SAME && elements[i].object == name)
                elements[i] = values->roots[name];
        at += (uint32_t)whole_size((enum value_kind)object->kind, object->size);
    }
}

bool values_push(struct values *values, struct value value) {
    if (values->root_count >= values->root_room)
        return false;
    values->roots[values->root_count++] = value;
    return true;
}
