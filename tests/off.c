/* SPDX-License-Identifier: GPL-2.0-or-later */
/* What each way says about switching off. Each argument is a machine: its DSDT, then its SSDTs, with commas
   between the files. A line for each way: the argument, the way, "nothing" or the two values, the file and
   the offset. Read by tests/off.py. */

#define _POSIX_C_SOURCE 200809L
#include "../src/aml.h"
#include "fake.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MOST_TABLES 256

typedef bool way(const struct acpi_table *tables, uint32_t count, struct acpi_off *off);

static const struct {
    const char *name;
    way *find;
} ways[] = {{"letters", acpi_off_by_letters}, {"bytes", acpi_off_by_bytes}};

int main(int count, char **names) {
    static struct file files[MOST_TABLES];
    static struct acpi_table tables[MOST_TABLES];
    for (int i = 1; i < count; i++) {
        uint32_t table_count = 0;
        char *left = strdup(names[i]);
        for (char *name = strtok(left, ","); name; name = strtok(NULL, ",")) {
            struct file *file = &files[table_count];
            if (table_count == MOST_TABLES || !file_read(file, name) || file->size < 36 ||
                get32_at(file->bytes + 4) > file->size) {
                fprintf(stderr, "off: cannot use %s\n", name);
                return 1;
            }
            /* Only as many bytes as the table has, so that the sanitizer sees its end. */
            uint32_t length = get32_at(file->bytes + 4);
            uint8_t *bytes = malloc(length);
            if (!bytes)
                abort();
            memcpy(bytes, file->bytes, length);
            free(file->bytes);
            tables[table_count] = (struct acpi_table){.address = machine_address(table_count),
                                                      .bytes = bytes,
                                                      .length = length,
                                                      .revision = bytes[8]};
            memcpy(tables[table_count].signature, bytes, 4);
            table_count++;
        }
        for (size_t w = 0; w < sizeof ways / sizeof *ways; w++) {
            struct acpi_off off;
            printf("%s\t%s\t", names[i], ways[w].name);
            if (!ways[w].find(tables, table_count, &off))
                puts("nothing");
            else
                for (uint32_t t = 0; t < table_count; t++) {
                    if (tables[t].address == off.table)
                        printf("%u %u\t%s\t%" PRIu32 "\n", off.pm1a, off.pm1b, files[t].name, off.offset);
                }
        }
        while (table_count > 0)
            free((void *)(uintptr_t)tables[--table_count].bytes);
        free(left);
    }
    return 0;
}
