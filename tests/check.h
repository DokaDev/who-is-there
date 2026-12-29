/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef TESTS_CHECK_H
#define TESTS_CHECK_H

/* A check goes on after a failure and is counted, so that one run shows all of them. */

#include <stdio.h>

#include "fake.h"

extern unsigned checks, failures;

#define CHECK(condition)                                                                                     \
    do {                                                                                                     \
        checks++;                                                                                            \
        if (!(condition)) {                                                                                  \
            failures++;                                                                                      \
            printf("%s:%d: %s: not so: %s\n", __FILE__, __LINE__, __func__, #condition);                     \
        }                                                                                                    \
    } while (0)

/* The remarks are exactly these, in this order. */
#define REMARKS(all, ...)                                                                                    \
    do {                                                                                                     \
        const enum acpi_problem wanted[] = {__VA_ARGS__};                                                    \
        check_remarks(__FILE__, __LINE__, __func__, &(all)->remarks, wanted,                                 \
                      sizeof wanted / sizeof *wanted);                                                       \
    } while (0)
#define NO_REMARKS(all) check_remarks(__FILE__, __LINE__, __func__, &(all)->remarks, NULL, 0)

void check_remarks(const char *file, int line, const char *function, const struct acpi_remarks *remarks,
                   const enum acpi_problem *wanted, size_t count);

void test_tables(void);
void test_madt(void);
void test_fadt(void);
void test_others(void);
void test_s5(void);
void test_read(void);
void test_values(void);
void test_run(const char *path);

#endif
