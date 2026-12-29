/* SPDX-License-Identifier: GPL-2.0-or-later */
/* What the library says about tables that are given as files. Each argument is a machine, its files with
   commas between them. One line for each value: the argument, what it is, the numbers in hexadecimal. Read by
   tests/expected.py. */

#define _POSIX_C_SOURCE 200809L
#include "fake.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print(void *name, const char *what, const uint64_t *values, uint32_t count) {
    printf("%s %s", (const char *)name, what);
    for (uint32_t i = 0; i < count; i++)
        printf(" %" PRIx64, values[i]);
    putchar('\n');
}

int main(int count, char **names) {
    static struct everything all;
    bool alone = count > 1 && strcmp(names[1], "-1") == 0;
    for (int i = alone ? 2 : 1; i < count; i++) {
        struct file files[16];
        uint32_t file_count = 0;
        struct fake fake;
        char *names_left = strdup(names[i]);
        for (char *name = strtok(names_left, ","); name && file_count < 16; name = strtok(NULL, ",")) {
            if (!file_read(&files[file_count++], name)) {
                fprintf(stderr, "show: cannot read %s\n", name);
                return 1;
            }
        }
        fake_start(&fake);
        if (alone)
            fake_one_table(&fake, files);
        else
            fake_machine(&fake, files, file_count, false);
        read_everything(&fake.memory, MACHINE_RSDP, &all);
        visit_everything(&all, print, names[i]);
        for (uint32_t k = 0; k < all.remarks.count && k < all.remarks.room; k++) {
            const struct acpi_remark *remark = &all.remark_list[k];
            printf("%s remark %.4s +%" PRIu32 " %s\n", names[i], remark->table, remark->offset,
                   acpi_problem_text(remark->problem));
        }
        fake_end(&fake);
        while (file_count > 0)
            free(files[--file_count].bytes);
        free(names_left);
    }
    return 0;
}
