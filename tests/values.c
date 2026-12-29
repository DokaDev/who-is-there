/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The memory for values. */

#include "../src/values.h"
#include "check.h"

#include <stdlib.h>
#include <string.h>

/* Random values in 16 roots, and beside them what each has to be: a package is described by the numbers in
 * it. */
void test_values(void) {
    enum { ROOTS = 16, SIZE = 16 * 16 + 2 * 4096 };
    uint8_t *room = aligned_alloc(8, SIZE);
    struct values values;
    if (!room)
        abort();
    CHECK(!values_start(&values, room, 100, 16) && values_start(&values, room, SIZE, ROOTS));
    uint32_t size[ROOTS] = {0}, seed[ROOTS] = {0};
    for (int i = 0; i < ROOTS; i++)
        CHECK(values_push(&values, (struct value){0}));
    CHECK(!values_push(&values, (struct value){0}));
    srand(1);
    unsigned no_room = 0;
    for (uint32_t round = 1; round <= 20000; round++) {
        uint32_t i = (uint32_t)rand() % ROOTS, n = (uint32_t)rand() % 40;
        struct value made;
        if (round % 3) {
            if (!values_make(&values, VALUE_BUFFER, n, &made)) {
                no_room++;
                continue;
            }
            memset(values_bytes(&values, &made), (int)(round & 255), n);
        } else {
            if (!values_make(&values, VALUE_PACKAGE, n, &made)) {
                no_room++;
                continue;
            }
            struct value *e = values_elements(&values, &made);
            for (uint32_t k = 0; k < n; k++)
                e[k] = (struct value){.kind = VALUE_NUMBER, .number = round + k};
            /* The last one refers to the package itself: a ring. */
            if (n)
                e[n - 1] = (struct value){.kind = VALUE_ELEMENT, .of = VALUE_PACKAGE, .object = made.object};
        }
        values.roots[i] = made;
        size[i] = n;
        seed[i] = round;
        for (uint32_t r = 0; r < ROOTS; r++) {
            const struct value *v = &values.roots[r];
            if (v->kind == VALUE_NONE)
                continue;
            bool right = values_size(&values, v) == size[r];
            for (uint32_t k = 0; right && k < size[r]; k++) {
                if (v->kind == VALUE_BUFFER)
                    right = values_bytes(&values, v)[k] == (seed[r] & 255);
                else if (k + 1 < size[r])
                    right = values_elements(&values, v)[k].number == seed[r] + k;
                else
                    right = values_elements(&values, v)[k].object == v->object;
            }
            CHECK(right);
        }
    }
    struct value big;
    CHECK(!values_make(&values, VALUE_PACKAGE, UINT32_MAX, &big) &&
          !values_make(&values, VALUE_BUFFER, 4096, &big));
    CHECK(no_room > 0);
    free(room);
}
