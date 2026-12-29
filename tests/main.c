/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Cases made by hand. What the library should say is written beside each, from the specification. */

#include "check.h"

#include <unistd.h>

unsigned checks, failures;

void check_remarks(const char *file, int line, const char *function, const struct acpi_remarks *remarks,
                   const enum acpi_problem *wanted, size_t count) {
    checks++;
    bool same = remarks->count == count && count <= remarks->room;
    for (size_t i = 0; same && i < count; i++)
        same = remarks->list[i].problem == wanted[i];
    if (same)
        return;
    failures++;
    printf("%s:%d: %s: %u remarks instead of %zu:\n", file, line, function, remarks->count, count);
    for (uint32_t i = 0; i < remarks->count && i < remarks->room; i++)
        printf("    %.4s +%u %s\n", remarks->list[i].table, remarks->list[i].offset,
               acpi_problem_text(remarks->list[i].problem));
}

/* The argument is tests/ends.asl as AML. */
int main(int count, char **arguments) {
    if (count != 2)
        return 2;
    alarm(20); /* a loop without an end is a failure too */
    test_tables();
    test_madt();
    test_fadt();
    test_others();
    test_s5();
    test_read();
    test_values();
    test_run(arguments[1]);
    printf("by hand: %u checks, %u failed\n", checks, failures);
    return failures != 0;
}
