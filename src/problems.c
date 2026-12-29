/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "acpi.h"

static const char *const texts[ACPI_PROBLEMS] = {
    [ACPI_UNREADABLE] = "memory that may not be read",
    [ACPI_SIGNATURE] = "wrong letters at the beginning",
    [ACPI_SHORT] = "table too short",
    [ACPI_CHECKSUM] = "wrong checksum",
    [ACPI_NO_ADDRESS] = "address is 0",
    [ACPI_BAD_ADDRESS] = "address cannot be right",
    [ACPI_NAMES_ITSELF] = "table names itself",
    [ACPI_TWICE] = "there twice",
    [ACPI_DIFFERENT] = "two places say different things",
    [ACPI_LEFTOVER] = "bytes left over at the end",
    [ACPI_ENTRY_LENGTH] = "wrong length of an entry",
    [ACPI_ENTRY_OVER] = "entry goes over the end",
    [ACPI_ENTRY_TYPE] = "unknown type of entry",
    [ACPI_RESERVED] = "reserved bits set",
    [ACPI_VALUE] = "value does not exist",
    [ACPI_OPCODE] = "code that does not exist",
    [ACPI_NO_NAME] = "no such name",
    [ACPI_TOO_DEEP] = "nested too deep",
};

const char *acpi_problem_text(enum acpi_problem problem) {
    return (unsigned)problem < ACPI_PROBLEMS ? texts[problem] : "unknown";
}
