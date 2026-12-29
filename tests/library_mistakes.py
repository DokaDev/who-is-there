# SPDX-License-Identifier: GPL-2.0-or-later
"""Puts single mistakes into copies of src/, builds the tests with them, and sees which of the tests notice.

In the container, after tests/run.sh, whose tables and answers are used:
  python3 -I tests/library_mistakes.py [which]
Which ones: a part of a name, or numbers as in 3,10-20. Without it all of them.
  python3 -I tests/library_mistakes.py list
only looks whether each mistake still fits the code, and prints them.
All steps of tests/run.sh are tried with every mistake, but for those whose program does not contain the file. The
result is a table: number, file, mistake, whether it was noticed, and by which steps, or the reason why nothing
can. Two steps only count what becomes of changed tables; for them it is noted if the counts are others than
without a mistake.
Fails if a mistake without such a reason is not noticed, or if one with a reason is.
"""
import collections
import concurrent.futures
import os
import pathlib
import re
import shutil
import signal
import subprocess
import sys
import time

ROOT = pathlib.Path(__file__).resolve().parent.parent
OUT = ROOT / "build" / "tables"  # of tests/run.sh
BELOW = OUT / "mistakes"
AT_ONCE = 4
# Without warnings: a mistake often leaves something unused.
COMPILE = "clang -std=c23 -w -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all".split()
PROGRAMS = {
    "by-hand": "main tables madt fadt others s5 read values run",
    "show": "show",
    "aml": "aml",
    "play": "play",
    "broken": "broken",
}

TABLES, MADT, MCFG, FADT, HPET, SRAT = (f"src/{name}.c" for name in "tables madt mcfg fadt hpet srat".split())
S5, NAMES, CODE, READ, ROOTS = (f"src/{name}.c" for name in "s5 names code read roots".split())
RUN, TERMS, STORE, FIELDS, CONVERT, START, VALUES = (
    f"src/{name}.c" for name in "run terms store fields convert start values".split()
)
MACHINE = "src/machine.h"


class Mistake:
    """`texts`: as it is, with the mistake, and so on in pairs. Each has to be there exactly once."""

    def __init__(self, file, name, *texts, no_effect=None):
        self.file, self.name, self.no_effect = file, name, no_effect
        self.pairs = list(zip(texts[::2], texts[1::2]))

    def put_in(self, text):
        for right, wrong in self.pairs:
            found = text.count(right)
            if found != 1:
                sys.exit(f"{self.file}: {self.name}: the text is there {found} times: {right!r}")
            text = text.replace(right, wrong)
        return text


MISTAKES = [
    # From the RSDP to the tables.
    Mistake(TABLES, "view: address 0 allowed", "if (address == 0 || size == 0 ||", "if (size == 0 ||"),
    Mistake(TABLES, "view: over the end of the address space", " || size - 1 > UINT64_MAX - address", ""),
    Mistake(TABLES, "checksum: last byte left out", "i < length; i++)\n        sum", "i + 1 < length; i++)\n        sum"),
    Mistake(TABLES, "table: other letters than expected", "expected ? header[i] != (uint8_t)expected[i]", "expected ? false"),
    Mistake(TABLES, "table: letters that cannot be printed", "header[i] < 0x20 || header[i] > 0x7e", "false"),
    Mistake(TABLES, "table: shorter than its header", "if (table->length < ACPI_HEADER_LENGTH) {", "if (false) {"),
    Mistake(TABLES, "table: only the header asked for", "acpi_view(memory, address, table->length)",
            "acpi_view(memory, address, ACPI_HEADER_LENGTH)"),
    Mistake(TABLES, "table: wrong checksum not said",
            "    if (!table->sum_right)\n        remark_in(remarks, ACPI_CHECKSUM, table, 9);\n", ""),
    Mistake(TABLES, "entries: length 0", "if (entry->length < 2) {", "if (false) {"),
    Mistake(TABLES, "entries: over the end", "if (entry->length > left) {", "if (false) {"),
    Mistake(TABLES, "entries: over the end by one", "if (entry->length > left) {", "if (entry->length > left + 1) {"),
    Mistake(TABLES, "entries: a byte left over not said", "        remark_in(remarks, ACPI_LEFTOVER, table, *at);\n", ""),
    Mistake(TABLES, "RSDP: seven letters", "for (int i = 0; i < 8; i++) {", "for (int i = 0; i < 7; i++) {"),
    Mistake(TABLES, "RSDP: first checksum", "if (!adds_up(old, RSDP_OLD_LENGTH)) {", "if (false) {"),
    Mistake(TABLES, "RSDP: second checksum", "if (!adds_up(all, length)) {", "if (false) {"),
    Mistake(TABLES, "RSDP: revision 1 has the new part", "if (old[RSDP_REVISION] < 2) {", "if (old[RSDP_REVISION] < 1) {"),
    Mistake(TABLES, "RSDP: new part too short", "if (all && length < RSDP_NEW_LENGTH) {", "if (false) {"),
    Mistake(TABLES, "RSDP: XSDT with 32 bits", "get64(all + RSDP_XSDT)", "get32(all + RSDP_XSDT)"),
    Mistake(TABLES, "roots: RSDT before the XSDT", "if (have && root->sum_right)", "if (have && root->sum_right && !roots->rsdt)"),
    Mistake(TABLES, "roots: RSDT never", "if (roots->rsdt != 0 && acpi_load", "if (false && acpi_load"),
    Mistake(TABLES, "roots: wrong RSDT for a wrong XSDT", "(!have || rsdt.sum_right)", "true"),
    Mistake(TABLES, "roots: XSDT with entries of 4 bytes", "root->signature[0] == 'X' ? 8 : 4", "4"),
    Mistake(TABLES, "roots: last entry left out", "root->length - at >= size;", "root->length - at > size;"),
    Mistake(TABLES, "roots: entry 0 not said", "        if (address == 0) {\n", "        if (false) {\n"),
    Mistake(TABLES, "roots: names itself",
            "if (address == rsdp || address == roots.rsdt || address == roots.xsdt) {", "if (false) {"),
    Mistake(TABLES, "roots: a table twice", "if (same < kept) {", "if (false) {"),
    Mistake(TABLES, "roots: one table more than there is room",
            "if (tables->count < tables->room)", "if (tables->count <= tables->room)"),
    Mistake(TABLES, "roots: too little room not said",
            "        tables->count++;\n", "        tables->count += tables->count < tables->room;\n"),
    Mistake(TABLES, "search: last table with the letters", "        if (!first)\n            first = table;\n        else\n",
            "        const struct acpi_table *before = first;\n        first = table;\n        if (before)\n"),

    # MADT.
    Mistake(MADT, "CPU: can be switched on, not looked at", "= flags & CPU_ONLINE_CAPABLE;", "= false;"),
    Mistake(MADT, "CPU: its two numbers exchanged", "cpu.uid = bytes[2];\n        cpu.apic_id = bytes[3];",
            "cpu.uid = bytes[3];\n        cpu.apic_id = bytes[2];"),
    Mistake(MADT, "CPU: long number with 8 bits", "cpu.apic_id = get32(bytes + 4);", "cpu.apic_id = bytes[4];"),
    Mistake(MADT, "CPU: number 255 is one", "everyone = cpu.apic_id == 0xff;", "everyone = false;"),
    Mistake(MADT, "CPU: long number of all is one", "everyone = cpu.apic_id == UINT32_MAX;", "everyone = false;"),
    Mistake(MADT, "CPU: in both lists counts twice", "if (old->apic_id != cpu.apic_id) {",
            "if (old->apic_id != cpu.apic_id || old->in_apic != cpu.in_apic) {"),
    Mistake(MADT, "CPU: an entry that is off hides a later one", "} else if (usable) {", "} else if (false) {"),
    Mistake(MADT, "CPU: same second number not said", "    if (same_uid)\n", "    if (false)\n"),
    Mistake(MADT, "CPU: one more than there is room", "if (madt->cpu_count < madt->cpu_room)", "if (madt->cpu_count <= madt->cpu_room)"),
    Mistake(MADT, "I/O APIC: address and first interrupt exchanged",
            ".address = get32(entry->bytes + 4), .gsi_base = get32(entry->bytes + 8)",
            ".address = get32(entry->bytes + 8), .gsi_base = get32(entry->bytes + 4)"),
    Mistake(MADT, "I/O APIC: address 0", "if (ioapic.address == 0) {", "if (false) {"),
    Mistake(MADT, "override: flags with 8 bits", ".flags = get16(entry->bytes + 8)", ".flags = entry->bytes[8]"),
    Mistake(MADT, "override: reserved kinds not said",
            "(override.flags & 3) == 2 ||\n        (override.flags >> 2 & 3) == 2", "false"),
    Mistake(MADT, "override: interrupt of another bus not said", "if (entry->bytes[2] != 0 || override.source > 15)", "if (false)"),
    Mistake(MADT, "unknown type not said", "            remark_in(remarks, ACPI_ENTRY_TYPE, table, entry.offset);\n", ""),
    Mistake(MADT, "entry that is too short is read", "        if (entry.length < expected)\n            continue;\n", ""),
    Mistake(MADT, "address of the local APIC with 32 bits", "get64(entry.bytes + 4)", "get32(entry.bytes + 4)"),
    Mistake(MADT, "second address of the local APIC wins", "if (local_apic_from != MADT_LOCAL_APIC) {", "if (false) {"),

    # MCFG.
    Mistake(MCFG, "last range left out", "table->length - at >= RANGE_LENGTH;", "table->length - at > RANGE_LENGTH;"),
    Mistake(MCFG, "over the end", "table->length - at >= RANGE_LENGTH;", "at < table->length;"),
    Mistake(MCFG, "segment with 8 bits", "get16(bytes + 8)", "bytes[8]"),
    Mistake(MCFG, "first and last bus exchanged", ".first_bus = bytes[10],", ".first_bus = bytes[11],",
            ".last_bus = bytes[11]}", ".last_bus = bytes[10]}"),
    Mistake(MCFG, "first bus after the last", "if (range.first_bus > range.last_bus) {", "if (false) {"),
    Mistake(MCFG, "two segments with the same buses", "old->segment == range.segment && ", ""),
    Mistake(MCFG, "buses twice only with the same first one", "old->first_bus <= range.last_bus &&\n                range.first_bus <= old->last_bus",
            "old->first_bus == range.first_bus"),
    Mistake(MCFG, "address between two buses not said", "range.address % BYTES_PER_BUS != 0 ||", ""),

    # FADT and what it names.
    Mistake(FADT, "short address before the long one", "long_one != 0 ? long_one : short_one;", "short_one != 0 ? short_one : long_one;"),
    Mistake(FADT, "two addresses not said", "    if (out[1] != 0)\n        remark_in(reader->remarks, ACPI_DIFFERENT, reader->table, new_at);\n", ""),
    Mistake(FADT, "second DSDT not tried", "(fadt->dsdt[1] != 0 && acpi_load(", "(false && acpi_load("),
    Mistake(FADT, "second FACS not tried", "(fadt->facs[1] != 0 && read_facs(", "(false && read_facs("),
    Mistake(FADT, "field that begins in the table and ends behind it", "length >= offset + size;", "length >= offset;"),
    Mistake(FADT, "old register: width in bytes", "bytes[length_at] * 8u", "bytes[length_at] * 1u"),
    Mistake(FADT, "new registers not used", "= new_register(reader, new_at);", "= {0};"),
    Mistake(FADT, "no PM1 registers believed in an old table", "reduced && table->revision >= 5;", "reduced;"),
    Mistake(FADT, "reset without its flag", "fadt->flags & RESET_SUPPORTED && fadt->reset.address != 0;", "fadt->reset.address != 0;"),
    Mistake(FADT, "reset value of a table without one", "if (has(&reader, RESET_VALUE, 1))", "if (true)"),
    Mistake(FADT, "register below 1 MiB not said", "found->address < 0x100000", "false"),
    Mistake(FADT, "port above 65535 not said", "found->address > UINT16_MAX", "false"),
    Mistake(FADT, "length of version 4", "if (version < 5)", "if (version < 4)"),
    Mistake(FADT, "FACS that nothing has to have is missed", "        if (!fadt->hardware_reduced)\n            acpi_remark", "            acpi_remark"),

    # HPET and SRAT.
    Mistake(HPET, "address 0", "if (hpet->registers.address == 0) {", "if (false) {"),
    Mistake(HPET, "least ticks with 8 bits", "get16(table->bytes + HPET_LEAST_TICKS)", "table->bytes[HPET_LEAST_TICKS]"),
    Mistake(SRAT, "domain with 8 bits", "if (table->revision >= 2)", "if (false)"),
    Mistake(SRAT, "domain with 32 bits in version 1", "if (table->revision >= 2)", "if (true)"),
    Mistake(SRAT, "CPU that is off", "        if (flags & CPU_ENABLED)\n", ""),
    Mistake(SRAT, "domain and CPU exchanged", "cpu.domain = get32(bytes + 4);\n            cpu.apic_id = get32(bytes + 8);",
            "cpu.domain = get32(bytes + 8);\n            cpu.apic_id = get32(bytes + 4);"),

    # The value for off.
    Mistake(S5, "letters anywhere",
            "if (bytes[at - 1] == NAME || (bytes[at - 1] == ROOT && bytes[at - 2] == NAME))", "if (true)"),
    Mistake(S5, "name with \\ not found", "if (bytes[at - 1] == NAME || (bytes[at - 1] == ROOT && bytes[at - 2] == NAME))",
            "if (bytes[at - 1] == NAME)"),
    Mistake(S5, "length of the package has one byte", "(table->bytes[at] >> 6) + 2u", "2u"),
    Mistake(S5, "letters: byte before a number is the number", "dsdt->bytes[at] == BYTE", "false"),
    Mistake(S5, "bytes: one number, second value", "values[0] >> 8 & 0xff;", "values[0] & 0xff;"),
    Mistake(S5, "bytes: only the first table", "for (uint32_t i = 0; i < count; i++) {\n        const struct acpi_table *table",
            "for (uint32_t i = 0; i < 1; i++) {\n        const struct acpi_table *table"),
    Mistake(S5, "bytes: only the first name", "name = find_name(table, name + 1)", "name = table->length"),
    Mistake(S5, "bytes: number over the end", "    if (end - *at <= size)\n        return false;\n", ""),
    Mistake(READ, "names: one number, second value", ".number = first.number >> 8}", ".number = first.number}"),
    Mistake(START, "running: one number, second value", ".number = first.number >> 8,", ".number = first.number,"),

    # Bytes of AML.
    Mistake(CODE, "length: 6 bits of a long one", "first & 0x0f : first & 0x3f", "first & 0x3f : first & 0x3f"),
    Mistake(CODE, "length: next bytes 2 bits too high", "<< (8 * i - 4)", "<< (8 * i - 2)"),
    Mistake(CODE, "block: over the end", "if (length > code->end - start || length", "if (length"),
    Mistake(CODE, "block: shorter than its length", " || length < inside - start)", ")"),
    Mistake(CODE, "number: over the end", "    if (code->end - code->at <= size)\n        return false;\n    uint64_t", "    uint64_t"),
    Mistake(CODE, "number: all ones with 32 bits", "*value = UINT64_MAX;", "*value = UINT32_MAX;"),
    Mistake(CODE, "string: without an end", "for (uint32_t i = code->at + 1; i < code->end; i++) {", "for (uint32_t i = code->at + 1;; i++) {"),
    Mistake(CODE, "name: digit at the beginning", "(!digit || i % 4 == 0)", "!digit"),
    Mistake(CODE, "name: over the end", "    if (code->end - at < size)\n        return false;\n", ""),
    Mistake(CODE, "arguments: one of a method not skipped", "i < names->list[name].arguments; i++", "i + 1 < names->list[name].arguments; i++"),
    Mistake(CODE, "arguments: Mid has three", 'return "tttT";', 'return "ttT";'),
    Mistake(CODE, "arguments: Divide has three", 'return "ttTT";', 'return "ttT";'),
    Mistake(CODE, "arguments: nested without a limit", "if (depth >= AML_DEEPEST)", "if (false)"),
    Mistake(CODE, "a name that is stored to keeps its value", "        names->list[name].uncertain = true;\n", "        ;\n"),

    # Names.
    Mistake(NAMES, "search: not further up", "name = names->list[name].parent)\n            found", "name = AML_NONE)\n            found"),
    Mistake(NAMES, "search: ^NAME further up too", "path->parts == 1 && !path->from_root && path->up == 0", "path->parts == 1 && !path->from_root"),
    Mistake(NAMES, "search: ^^ goes up once", "i < path->up && from", "i < path->up && i < 1 && from"),
    Mistake(NAMES, "search: alias not followed", "names->list[name].kind == AML_ALIAS ? names->list[name].target : name", "false ? 0 : name"),
    Mistake(NAMES, "second name takes the place of the first", "if (conditional || !name->conditional || kind", "if (conditional || kind"),
    Mistake(NAMES, "name in place of one below an If is certain", "    name->uncertain = true;\n", ""),
    Mistake(NAMES, "fields: bits without a name not counted", "            right = code_length(list, &bits);\n            break;\n        case 0x01:",
            "            right = code_length(list, &bits);\n            bits = 0;\n            break;\n        case 0x01:"),
    Mistake(NAMES, "fields: another width not used", "field.flags = (uint8_t)((field.flags & 0xf0) | (access & 0x0f));", ";"),
    Mistake(NAMES, "numbers with 32 bits in version 1 only by its number 0", "tables[0].revision < 2;", "tables[0].revision < 1;"),
    Mistake(NAMES, "_OSI has no argument", "names->list[name].arguments = 1;", ";"),

    # Reading declarations without running them.
    Mistake(READ, "If: what is in it is certain", "read_block(reader, &block, true, depth + 1);", "read_block(reader, &block, conditional, depth + 1);"),
    Mistake(READ, "Scope: of a place below an If is certain", "conditional || reader->names->list[block.scope].conditional,", "conditional,"),
    Mistake(READ, "Device: names beside it, not in it", "    block.scope = place_of(reader, new);\n", ""),
    Mistake(READ, "Method: more than three arguments", "new->arguments = new->flags & 7;", "new->arguments = new->flags & 3;"),
    Mistake(READ, "Processor: one byte too few", "{CODE_PROCESSOR, AML_PROCESSOR, 6}", "{CODE_PROCESSOR, AML_PROCESSOR, 5}"),
    Mistake(READ, "fields without their region left out", "        remark(reader, ACPI_NO_NAME, code, start);\n    if (!code_byte",
            "        remark(reader, ACPI_NO_NAME, code, start);\n    if (!there)\n        return true;\n    if (!code_byte"),
    Mistake(READ, "blocks: nested without a limit", "if (depth >= AML_DEEPEST) {", "if (false) {"),
    Mistake(READ, "constant: 64 bits in version 1", "names->narrow ? UINT32_MAX : UINT64_MAX", "UINT64_MAX"),
    Mistake(READ, "constant: one that can change", "return known == AML_NOT_THERE || counts ? known : AML_HAS_TO_RUN;", "return known;"),
    Mistake(READ, "constant: a name in it that can change", "names->list[name].table == AML_NONE ||\n        !counts_there(names, name))",
            "names->list[name].table == AML_NONE)"),
    Mistake(READ, "constant: method that begins with something else", "&& opcode == CODE_RETURN &&", "&&"),

    # Devices.
    Mistake(ROOTS, "letters of an ID with 4 bits", "(id[i] & 0x1f)", "(id[i] & 0x0f)"),
    Mistake(ROOTS, "ID as text not known", "if (value->type != AML_STRING || value->length != length)", "if (true)"),
    Mistake(ROOTS, "beginning of an ID is enough", " || value->length != length)", ")"),
    Mistake(ROOTS, "second list of IDs not looked at", '"_CID", id)', '"_HID", id)'),
    Mistake(ROOTS, "root of PCI Express not known", '"PNP0A08")', '"PNP0A03")'),
    Mistake(ROOTS, "first bus not read", '"_BBN"', '"_ADR"'),
    Mistake(ROOTS, "last bus is the next number", "get16(body + 3 + 2 * width)", "get16(body + 3 + 3 * width)"),
    Mistake(ROOTS, "memory taken for buses", " && body[0] == BUS", ""),
    Mistake(ROOTS, "resource that is too short", "width && size >= 3 + 5 * width &&", "width &&"),

    # Running: statements and calls.
    Mistake(RUN, "names of a method stay", "    run_forget(run, names);\n", ""),
    Mistake(RUN, "Else never", "has_else ? run_block(run, &other) : FLOW_ON", "FLOW_ON"),
    Mistake(RUN, "Break ends the method", "        if (flow == FLOW_BREAK)\n            return FLOW_ON;\n", "        if (flow == FLOW_BREAK)\n            return flow;\n"),
    Mistake(RUN, "Continue ends the loop", "if (flow == FLOW_RETURN || flow == FLOW_STOP)", "if (flow != FLOW_ON)"),
    Mistake(RUN, "Return goes on", "return FLOW_RETURN;", "return FLOW_ON;"),
    Mistake(RUN, "value of a name is the same object", "run_term(run, code) && run_copy(run, at)", "run_term(run, code)"),
    Mistake(RUN, "field of a buffer: bytes taken for bits", "first : first * 8;", "first : first;"),
    Mistake(RUN, "field of a buffer: over the end", "first + bits > (uint64_t)size_of(run, at) * 8 ||", ""),
    Mistake(RUN, "table ends at the first thing that is wrong", "if (!loading || end == AML_NO_ROOM ||", "if (true || end == AML_NO_ROOM ||"),
    Mistake(RUN, "names of fields without their region left out", "    uint32_t before = run->names->count;\n",
            "    if (like.target == AML_NONE)\n        return stop(run, AML_NO_NAME);\n    uint32_t before = run->names->count;\n"),
    Mistake(RUN, "call: locals of the caller", "    run->slots = new;\n", ""),
    Mistake(RUN, "call: arguments in the other order", "at + i - ARGUMENT)", "at + count - 1 - (i - ARGUMENT))"),
    Mistake(RUN, "call: number of arguments not looked at", "if (method->arguments != count)", "if (false)"),
    Mistake(RUN, "call: places of locals not at a multiple", "while ((top(run) - run->names->room) % SLOTS)", "while (false)"),
    Mistake(RUN, "_OSI: yes to everything", "known ? UINT64_MAX : 0", "UINT64_MAX"),
    Mistake(RUN, "_OSI: beginning of a text is enough", "if (k == length && !known[i][k])", "if (k == length)"),

    # Running: terms.
    Mistake(TERMS, "local outside of a method", "return run->slots + SLOTS <= top(run) || stop(run, AML_WRONG);", "return true;"),
    Mistake(TERMS, "steps not counted", "    if (!spend(run))\n        return false;\n    if (code->at >= code->end)", "    if (code->at >= code->end)"),
    Mistake(TERMS, "depth not taken back", "    run->depth--;\n    return keep_top(run, at);\n", "    return keep_top(run, at);\n"),
    Mistake(TERMS, "Subtract the other way round", "*result = a - b;", "*result = b - a;"),
    Mistake(TERMS, "ShiftLeft by 64", "b < 64 ? a << b : 0", "a << (b & 63)"),
    Mistake(TERMS, "ShiftRight by 64", "b < 64 ? a >> b : 0", "a >> (b & 63)"),
    Mistake(TERMS, "NAnd is And", "~(a & b)", "(a & b)"),
    Mistake(TERMS, "Divide: rest and quotient exchanged", "push_number(run, a % b)", "push_number(run, opcode == 0x85 ? a % b : a / b)",
            "push_number(run, a / b)", "push_number(run, a % b)"),
    Mistake(TERMS, "Divide by 0", "        if (b == 0)\n            return stop(run, AML_WRONG);\n", ""),
    Mistake(TERMS, "FindSetRightBit counts from 0", "__builtin_ctzll(a) + 1", "__builtin_ctzll(a)"),
    Mistake(TERMS, "Decrement adds", "opcode == 0x75 ? 1 : UINT64_MAX", "1"),
    Mistake(TERMS, "LAnd gives 1", "a || b : !a) ? UINT64_MAX : 0", "a || b : !a) ? 1 : 0"),
    Mistake(TERMS, "LGreater is true for the same", "opcode == 0x94 ? order > 0", "opcode == 0x94 ? order >= 0"),
    Mistake(TERMS, "ToString goes on after a 0", "length < most && bytes_of(run, at)[length])", "length < most)"),
    Mistake(TERMS, "ToBCD with 8 digits", "for (uint32_t i = 0; i < 16; i++, number /= 10)", "for (uint32_t i = 0; i < 8; i++, number /= 10)"),
    Mistake(TERMS, "Index: one behind the end", "if (index >= size_of(run, at))", "if (index > size_of(run, at))"),
    Mistake(TERMS, "SizeOf: a reference to itself costs no steps", "if (!spend(run) || !run_follow(run, count))", "if (!run_follow(run, count))"),
    Mistake(TERMS, "ObjectType of a byte in a buffer", "                return push_number(run, 14);", "                return push_number(run, 3);"),
    Mistake(TERMS, "Buffer: more bytes than its size", "size > given ? size : given", "size"),
    Mistake(TERMS, "Package: more elements than its size", "        if (i < size)\n", ""),
    Mistake(TERMS, "Package: with a length that is too large", "if (block.bytes[block.at] == CODE_NAME) {", "if (false) {"),
    Mistake(TERMS, "Package: a number in it does not follow its name", "return push(run, (struct value){.kind = VALUE_SAME, .object = name});",
            "return run_push_name(run, name);"),
    Mistake(TERMS, "Package: with itself inside", "            *element = (struct value){.kind = VALUE_NONE};\n", ""),
    Mistake(TERMS, "CondRefOf: nothing stored", "(there && !run_store(run, at, at + 1))", "false"),
    Mistake(TERMS, "Match: the other way round", "            order = -order;\n", ""),
    Mistake(TERMS, "Match: always from the first element", "uint64_t i = root(run, at + 3)->number;", "uint64_t i = 0;"),
    Mistake(TERMS, "Wait: time never runs out", "* 1000, true);\n        return push_number(run, UINT64_MAX);", "* 1000, true);\n        return push_number(run, 0);"),
    Mistake(TERMS, "Sleep in millionths of a second", "opcode == 0x5b22 ? a * 1000 : a", "a"),

    # Running: storing.
    Mistake(STORE, "a number becomes what is stored", "        if (!run_to_number(run, from, false))\n            return false;\n        break;\n    case VALUE_STRING:",
            "        break;\n    case VALUE_STRING:"),
    Mistake(STORE, "a string becomes what is stored", "        if (!run_to_string(run, from, TEXT_IMPLICIT))\n            return false;\n", ""),
    Mistake(STORE, "a buffer gets another size", "if (size_of(run, name) != 0) {", "if (false) {"),
    Mistake(STORE, "a buffer keeps its last bytes", "bytes_of(run, from)[i] : 0;", "bytes_of(run, from)[i] : values_bytes(run->values, to)[i];"),
    Mistake(STORE, "converted through a reference in an argument", "if (behind.kind == VALUE_NAME && run->names->list[behind.object].kind == AML_VALUE)", "if (false)"),
    Mistake(STORE, "a local is the same object",
            "        if (!run_copy(run, from))\n            return false;\n        *root(run, target.object) = *root(run, from);",
            "        *root(run, target.object) = *root(run, from);"),
    Mistake(STORE, "an element where the package was before", "            object.object = root(run, to)->object; /* it can have moved */\n", ""),
    Mistake(STORE, "element behind the end", "        if (target.number >= values_size(run->values, &object))\n            return stop(run, AML_WRONG);\n", "",
            no_effect="Index looks at the size first, and an object keeps its size"),
    Mistake(MACHINE, "reference to a local: number of the call not compared",
            "there = last < top(run) && root(run, last)->kind == VALUE_CALL &&\n                root(run, last)->number == value->number;", "there = value->object < top(run);"),
    Mistake(MACHINE, "reference to a local: any call will do", " &&\n                root(run, last)->number == value->number", ""),
    Mistake(MACHINE, "reference to a name: number of the call not compared", " && made_by(run, value->object) == value->number", ""),
    Mistake(MACHINE, "references: calls not counted", "++run->values->calls", "run->values->calls"),
    Mistake(MACHINE, "references: a name is of the innermost call", "call->kind == VALUE_CALL && call->object <= name", "call->kind == VALUE_CALL"),
    Mistake(STORE, "stored through a reference that is gone", "is_there(run, &target) && store_in_name", "store_in_name"),
    Mistake(RUN, "names of a call that failed stay", "    run_forget(run, names);\n", "    if (flow != FLOW_STOP)\n        run_forget(run, names);\n"),
    Mistake(RUN, "names below which all stay: not put back", "    run->lasting = lasting;\n", ""),

    # Running: fields.
    Mistake(FIELDS, "accesses with 16 bits as two with 8", "{8, 8, 16, 32, 64, 8}", "{8, 8, 8, 32, 64, 8}"),
    Mistake(FIELDS, "other bits of the register not kept", "if (rule == 0 && !access(", "if (false && !access("),
    Mistake(FIELDS, "other bits not written as ones", "rule == 1 ? UINT64_MAX : 0", "0"),
    Mistake(FIELDS, "register read before all of it is written", "if (mask != ones(width)) {", "if (true) {"),
    Mistake(FIELDS, "index not in bytes", "push_number(run, offset)", "push_number(run, offset * 8 / width)"),
    Mistake(FIELDS, "bank not chosen", "    if (field->kind != AML_BANK_FIELD)\n", ""),
    Mistake(FIELDS, "over the end of the region", "if (offset + width / 8 > region->bits)", "if (false)"),
    Mistake(FIELDS, "registers with a protocol used without it", "region->flags >= AML_SMBUS &&", "false &&"),
    Mistake(FIELDS, "accesses cost no steps", "    if (!spend(run))\n        return false;\n    if (field->kind == AML_INDEX_FIELD) {", "    if (field->kind == AML_INDEX_FIELD) {"),
    Mistake(FIELDS, "64 bits as a number in version 1", "whole = run->mask == UINT64_MAX ? 64 : 32;", "whole = 64;"),
    Mistake(FIELDS, "bits behind the field", "bit + i >= first && bit + i < first + bits && value >> i & 1", "bit + i >= first && value >> i & 1"),
    Mistake(FIELDS, "PCI: device and function exchanged", "(function >> 16 & 31) << 15 |\n                   (function & 7) << 12",
            "(function & 31) << 15 |\n                   (function >> 16 & 7) << 12"),
    Mistake(FIELDS, "PCI: bus behind a bridge not asked for", "            bus = below;\n", "            ;\n"),
    Mistake(FIELDS, "PCI: first bus of the root not used", '!number_below(run, place, "_BBN", &bus)', "false"),

    # Running: conversions.
    Mistake(CONVERT, "string in base 10", "asked ? 10 : 16", "10"),
    Mistake(CONVERT, "string too large for a number", "        if (number > (most - digit) / (uint64_t)base)\n            break;\n", ""),
    Mistake(CONVERT, "number becomes 8 bytes in version 1", "run->mask == UINT64_MAX ? 8 : 4;\n    if (!push_object", "8;\n    if (!push_object"),
    Mistake(CONVERT, "string becomes a buffer without the 0", "size_of(run, at) + 1 :", "size_of(run, at) :"),
    Mistake(CONVERT, "number becomes 16 letters in version 1", "run->mask == UINT64_MAX ? 16 : 8", "16"),
    Mistake(CONVERT, "comparison: beginning of a text is the same", "*order = (a > b) - (a < b);\n    for", "*order = 0;\n    for"),
    Mistake(CONVERT, "resources: another end", "*to = 0x79;", "*to = 0x78;"),
    Mistake(CONVERT, "Mid: over the end", "    count = count < size - first ? count : size - first;\n", ""),
    Mistake(CONVERT, "a copy of a package has the same elements", "*root(run, new + 1);\n            drop_to", "values_element(run->values, root(run, at), i);\n            drop_to"),
    Mistake(MACHINE, "numbers not cut to 32 bits in version 1", ".number = number & run->mask}", ".number = number}"),
    Mistake(MACHINE, "calls nested without a limit", "if (run->depth == AML_DEEPEST_RUN)", "if (false)"),

    # Running: the start.
    Mistake(START, "names in packages stay open", "run.values->roots[name].kind == VALUE_PACKAGE &&\n            !run_resolve(&run, name)", "false"),
    Mistake(START, "device that is not there is started", "if (below && known && status & PRESENT && name != sb)", "if (below && known && name != sb)"),
    Mistake(START, "devices below one that is not there are started", "                below = status & FUNCTIONING;\n", "                ;\n"),
    Mistake(START, "_SB_ started twice", "status & PRESENT && name != sb)", "status & PRESENT)"),
    Mistake(START, "nothing said of the registers of PCI", "    if (has_space(machine, AML_PCI))\n        connect(machine, 0, AML_PCI);\n", ""),
    Mistake(START, "registers said to be gone", "arguments[] = {space, 1};", "arguments[] = {space, 0};"),
    Mistake(START, "embedded controller without a region not told", "if (below && !connect(machine, name, AML_EMBEDDED))", "if (below && !connect(machine, name, AML_EMBEDDED) && false)"),

    # Running: the memory for values.
    Mistake(VALUES, "elements stay where they were", "            move(from, to, &used, &elements[i]);\n", "            ;\n"),
    Mistake(VALUES, "copied once for every reference", "if (old->moved == 0) {", "if (true) {"),
    Mistake(VALUES, "no room left not noticed", "        collect(values);\n    if (whole > values->half - values->used)\n        return false;\n", "        collect(values);\n"),
    Mistake(VALUES, "sizes not rounded up", "((used_size(kind, size) + 7) & ~(uint64_t)7)", "used_size(kind, size)"),
    Mistake(VALUES, "new object not empty", "        base[values->used + i] = 0;\n", "        ;\n"),
    Mistake(VALUES, "copy of an element follows the name", "                elements[i] = values->roots[name];\n", "                ;\n"),
    Mistake(VALUES, "one value more than there is room", "if (values->root_count >= values->root_room)", "if (values->root_count > values->root_room)"),
]


def run(command, limit, output):
    """How it ended, None if it did not come to an end."""
    with open(output, "w") as file:
        process = subprocess.Popen(list(map(str, command)), cwd=ROOT, stdin=subprocess.DEVNULL, stdout=file,
                                   stderr=subprocess.STDOUT, start_new_session=True)
        try:
            return process.wait(limit)
        except subprocess.TimeoutExpired:
            os.killpg(process.pid, signal.SIGKILL)
            process.wait()
            return None


def build(folder, first=None, changed=None):
    """All programs in `folder`. With `first`, only the objects of the file `changed` are new."""
    objects = {}
    for file in sorted((folder / "src").glob("*.c")) + sorted((folder / "tests").glob("*.c")):
        name = f"{file.parent.name}-{file.stem}.o"
        if first and changed.endswith(".c") and f"src/{file.name}" != changed:
            objects[name] = first / name
            continue
        if first and file.parent.name == "tests" and changed.endswith(".c"):
            objects[name] = first / name
            continue
        if file.stem.startswith("fuzz"):
            continue
        objects[name] = folder / name
        done = subprocess.run([*COMPILE, "-c", file, "-o", objects[name]], capture_output=True, text=True)
        if done.returncode:
            sys.exit(f"does not build: {done.stderr[-2000:]}")
    # As an archive: a program gets only the files that it uses.
    library = folder / "library.a"
    parts = [path for name, path in objects.items() if name.startswith("src-")]
    subprocess.run(["ar", "rcs", library, *parts], check=True)
    for program, parts in PROGRAMS.items():
        own = [objects[f"tests-{part}.o"] for part in ["fake", *parts.split()]]
        done = subprocess.run([*COMPILE, *own, library, "-o", folder / program], capture_output=True, text=True)
        if done.returncode:
            sys.exit(f"does not build: {done.stderr[-2000:]}")


def steps(folder):
    """Those of tests/run.sh: name, programs, command, and whether the output is only counts."""
    python = ["python3", "-I"]
    compare = [*python, folder / "tests" / "acpiexec.py"]
    tables = [OUT / "exec", OUT / "qemu"]
    return [
        ("by hand", ["by-hand"], [folder / "by-hand", OUT / "ends.aml"], False),
        ("iasl", ["show"], [*python, folder / "tests" / "expected.py", "qemu", OUT / "qemu", folder / "iasl", folder / "show"], False),
        ("off", ["aml", "play"], [*compare, "off", f"{folder / 'aml'},{folder / 'play'}", *tables, OUT / "asl"], False),
        ("names", ["aml"], [*compare, "names", folder / "aml", *tables, OUT / "asl"], False),
        ("run", ["play"], [*compare, "run", folder / "play", *tables, OUT / "asl" / "run"], False),
        ("roots", ["aml"], ["sh", "-c", '"$0" devices "$1" | grep "^root" | diff "$2" -', folder / "aml",
                   OUT / "asl" / "roots.aml", folder / "tests" / "asl" / "roots.txt"], False),
        ("changed code", ["play"], [folder / "play", "broken", OUT / "ends.aml", OUT / "asl" / "names.aml",
                          OUT / "qemu" / "pc" / "DSDT"], True),
        ("changed tables", ["broken"], [folder / "broken", OUT / "qemu"], True),
    ]


def try_all(folder, first, limits):
    """name of the step -> what it says, for the steps that notice; and the output of all that count."""
    noticed, counts, times = {}, {}, {}
    for name, programs, command, counting in steps(folder):
        if folder != first and all((folder / one).read_bytes() == (first / one).read_bytes() for one in programs):
            continue
        output = folder / (name.replace(" ", "-") + ".txt")
        began = time.monotonic()
        end = run(command, limits.get(name, 300), output)
        times[name] = time.monotonic() - began
        text = output.read_text(errors="replace")
        if end is None:
            noticed[name] = "no end"
        elif end != 0:
            found = re.search(r"AddressSanitizer: ([a-z][\w-]+)|(runtime error)|^(tests/\w+\.c:\d+): ", text, re.M)
            noticed[name] = next(filter(None, found.groups()), "") if found else ""
        elif counting:
            counts[name] = text
    return noticed, counts, times


def try_one(number, mistake, first, right, limits):
    folder = BELOW / str(number)
    for part in "src", "tests":
        shutil.copytree(first / part, folder / part)
    path = folder / mistake.file
    path.write_text(mistake.put_in(path.read_text()))
    build(folder, first, mistake.file)
    noticed, counts, _ = try_all(folder, first, limits)
    others = [name for name, text in counts.items() if text != right[name]]
    shutil.rmtree(folder)
    return noticed, others


def main():
    words = sys.argv[1:]
    if len(words) > 1:
        sys.exit("usage: tests/library_mistakes.py [which|list]")
    for mistake in MISTAKES:
        mistake.put_in((ROOT / mistake.file).read_text())
    if words == ["list"]:
        for number, mistake in enumerate(MISTAKES, 1):
            print(f"{number:3} {mistake.file}: {mistake.name}")
        return
    wanted = words[0] if words else ""
    if re.fullmatch(r"\d+(-\d+)?(,\d+(-\d+)?)*", wanted):
        ranges = [[int(n) for n in part.split("-")] for part in wanted.split(",")]
        chosen = [(n, m) for n, m in enumerate(MISTAKES, 1) if any(r[0] <= n <= r[-1] for r in ranges)]
    else:
        chosen = [(n, m) for n, m in enumerate(MISTAKES, 1) if wanted in f"{m.file}: {m.name}"]
    if not chosen:
        sys.exit("no mistake with this number or text")
    began = time.monotonic()
    shutil.rmtree(BELOW, ignore_errors=True)
    first = BELOW / "0"
    for part in "src", "tests":
        shutil.copytree(ROOT / part, first / part)
    build(first)
    noticed, right, times = try_all(first, first, {})
    if noticed:
        sys.exit(f"without a mistake: {noticed}")
    limits = {name: 20 + 10 * seconds for name, seconds in times.items()}
    print("| number | file | mistake | result | noticed by, or why nothing can |\n|---|---|---|---|---|", flush=True)
    results, by, alone = collections.Counter(), collections.Counter(), collections.Counter()
    with concurrent.futures.ThreadPoolExecutor(AT_ONCE) as pool:
        tried = pool.map(lambda one: try_one(*one, first, right, limits), chosen)
        for (number, mistake), (noticed, others) in zip(chosen, tried):
            by.update(noticed.keys())
            if len(noticed) == 1:
                alone.update(noticed.keys())
            said = [f"{name} ({what})" if what else name for name, what in noticed.items()]
            said += [f"counts of {name}" for name in others]
            if mistake.no_effect:
                result = "NOTICED, BUT SHOULD NOT BE" if noticed else "without effect"
            else:
                result = "noticed" if noticed else "ONLY OTHER COUNTS" if others else "NOT NOTICED"
            results[result] += 1
            print(f"| {number} | {mistake.file} | {mistake.name} | {result} | {', '.join(said) or mistake.no_effect or ''} |", flush=True)
    shutil.rmtree(BELOW)
    print(f"\n{len(chosen)} put in, {(time.monotonic() - began) / 60:.0f} minutes: "
          + ", ".join(f"{count} {result}" for result, count in results.items()))
    print("\n| step | seconds without a mistake | notices | notices alone |\n|---|---|---|---|")
    for name, seconds in times.items():
        print(f"| {name} | {seconds:.1f} | {by[name]} | {alone[name]} |")
    sys.exit(any(result[0].isupper() for result in results))


if __name__ == "__main__":
    main()
