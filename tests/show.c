/* SPDX-License-Identifier: GPL-2.0-or-later */
/* What the library says about tables that are given as files, each in a machine of its own. One line for each
   value: the file, what it is, the numbers in hexadecimal. Read by tests/expected.py. */

#include "fake.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>

static void print(void *name, const char *what, const uint64_t *values, uint32_t count) {
    printf("%s %s", (const char *)name, what);
    for (uint32_t i = 0; i < count; i++)
        printf(" %" PRIx64, values[i]);
    putchar('\n');
}

int main(int count, char **names) {
    static struct everything all;
    for (int i = 1; i < count; i++) {
        struct file file;
        struct fake fake;
        if (!file_read(&file, names[i])) {
            fprintf(stderr, "show: cannot read %s\n", names[i]);
            return 1;
        }
        fake_start(&fake);
        fake_machine(&fake, &file, 1, false);
        read_everything(&fake.memory, MACHINE_RSDP, &all);
        visit_everything(&all, print, names[i]);
        for (uint32_t k = 0; k < all.remarks.count && k < all.remarks.room; k++) {
            const struct acpi_remark *remark = &all.remark_list[k];
            printf("%s remark %.4s +%" PRIu32 " %s\n", names[i], remark->table, remark->offset,
                   acpi_problem_text(remark->problem));
        }
        fake_end(&fake);
        free(file.bytes);
    }
    return 0;
}
