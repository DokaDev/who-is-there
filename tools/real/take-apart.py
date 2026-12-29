#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Take the collection of tables of real machines apart into one folder of binary files for each machine:

    python3 -I tools/real/take-apart.py [HWID...]        from build/real/collection, see fetch.sh

A machine has a text (acpixtract -l, then iasl -d for each table) and most have the dump of acpidump
beside it. The dump has the bytes as they were. Without a dump, tables that hold only data come from the hex
dump in the text, and the source of DSDT and SSDT is put aside for compile.py.

build/real/machines/HWID/NN-SIGN.bin      one table, NN is its place in the dump, from 01
build/real/machines/HWID/tables.tsv       number, file, signature, length, from, address, length in the list
build/real/machines.tsv                   HWID, type, make, model, from, number of tables
build/real/source/HWID/NN-SIGN.dsl        source of AML, from every text
build/real/taken.tsv                      what did not fit, one line each

"from" is dump, text, source (no bytes yet: compile.py makes them), nothing or left-out. MSDM and SLIC are
left out: they carry licence data of the machine and say nothing about its devices.
"""
import argparse
import collections
import pathlib
import re
import shutil
import subprocess
import sys

COMMIT = "d6d30c6ef6f45506567f25a302c64f009d8f5f4e"
LEFT_OUT = {b"MSDM", b"SLIC"}
AML = {b"DSDT", b"SSDT", b"PSDT", b"OSDT"}

# acpidump: "FACP @ 0x0000000000000000", then lines of 16 bytes with their offset.
DUMP_HEAD = re.compile(rb"^(.{4}|RSD PTR ?) @ (0x[0-9A-Fa-f]+)\s*$", re.S)
HEX_LINE = re.compile(rb"^\s+([0-9A-Fa-f]{4,}): ((?:[0-9A-Fa-f]{2} ){1,16})")
# acpixtract -l: " 01)  SSDT  0x00000BE3  0x02 ...", without a number before 2018, and RSDP without a length.
LIST_LINE = re.compile(rb"^ (?:\d+\)|  ?) *(\S{4}) +(?:0x([0-9A-Fa-f]{8})\b|\"[^\"]{6}\"\s*$)")
FAILED = re.compile(rb"^Could not parse ACPI tables, (\w+)", re.M)
RAW_HEAD = re.compile(rb"^Raw Table Data: Length (\d+) ")
BLOCK = re.compile(rb'^DefinitionBlock \("([^"]*)", "([^"]*)", ', re.M)


class Repository:
    """The objects of a git repository, read without a checkout."""

    def __init__(self, path):
        self.path = path
        self.process = subprocess.Popen(
            ["git", "-C", str(path), "cat-file", "--batch"], stdin=subprocess.PIPE, stdout=subprocess.PIPE
        )

    def files(self):
        listing = subprocess.run(
            ["git", "-C", str(self.path), "ls-tree", "-r", "-z", COMMIT], check=True, stdout=subprocess.PIPE
        ).stdout
        for entry in listing.split(b"\0"):
            if entry:
                what, name = entry.split(b"\t", 1)
                yield name.decode("utf-8"), what.split()[2]

    def read(self, name):
        self.process.stdin.write(name + b"\n")
        self.process.stdin.flush()
        size = int(self.process.stdout.readline().split()[2])
        data = self.process.stdout.read(size)
        self.process.stdout.read(1)
        return data


def hex_lines(lines, start):
    """The bytes from the lines at `start` on, and the first line behind them."""
    data = bytearray()
    while start < len(lines):
        found = HEX_LINE.match(lines[start])
        if not found or int(found[1], 16) != len(data):
            break
        data += bytes.fromhex(found[2].decode("ascii"))
        start += 1
    return bytes(data), start


def read_dump(blob):
    """Tables of the output of acpidump: (signature, address, bytes). The second list says what did not fit."""
    lines = blob.split(b"\n")
    tables, odd, at = [], [], 0
    while at < len(lines):
        head = DUMP_HEAD.match(lines[at])
        if head:
            data, at = hex_lines(lines, at + 1)
            tables.append((head[1].strip(), head[2].decode("ascii"), data))
            continue
        if lines[at].strip():
            odd.append("line in the dump: " + lines[at][:90].decode("ascii", "backslashreplace"))
        at += 1
    return tables, odd


def read_text(blob):
    """Tables of a text in the order of its list: (signature, length in the list, bytes or None, source or
    None). iasl was run over files that acpixtract numbers for each signature, so SSDT3 is the third SSDT of
    the list. The sections themselves are sorted by name. Sections that are not listed come last."""
    lines = blob.split(b"\n")
    listed, sections, odd = [], collections.defaultdict(list), []
    heads = [
        at
        for at in range(1, len(lines))
        if len(lines[at]) >= 3
        and lines[at].strip(b"-") == b""
        and len(lines[at - 1]) == len(lines[at])
        and b" " not in lines[at - 1]
    ]
    for line in lines[: heads[0] if heads else len(lines)]:
        found = LIST_LINE.match(line)
        if found:
            listed.append((found[1], int(found[2] or b"0", 16)))
    for at, head in enumerate(heads):
        end = heads[at + 1] - 1 if at + 1 < len(heads) else len(lines)
        sections[lines[head - 1]].append(lines[head + 1 : end])

    def take(title, name, length):
        body = sections[title].pop(0)
        if not sections[title]:
            del sections[title]
        shown = title.decode("ascii", "backslashreplace")
        raw = next((at for at, line in enumerate(body) if RAW_HEAD.match(line)), None)
        if raw is not None:
            data, _ = hex_lines(body, raw + 2)
            if len(data) != int(RAW_HEAD.match(body[raw])[1]):
                odd.append("hex dump cut short: " + shown)
            return name, length, data, None
        source = b"\n".join(body)
        if len(BLOCK.findall(source)) == 1:
            return name, length, None, source
        why = FAILED.search(source)
        odd.append("neither bytes nor source, %s: %s" % (why[1].decode("ascii") if why else "empty", shown))
        return name, length, None, None

    tables, seen = [], collections.Counter()
    total = collections.Counter(name for name, _ in listed)
    for name, length in listed:
        seen[name] += 1
        # The first of two or more is SSDT1 for newer versions of the tools, SSDT for older ones.
        number = b"%d" % seen[name]
        titles = [name + number, name] if total[name] > 1 else [name, name + b"1"]
        title = next((title for title in titles if title in sections), None)
        if title is None:
            odd.append("listed without a section: " + (name + number).decode("ascii", "backslashreplace"))
            tables.append((name, length, None, None))
        else:
            tables.append(take(title, name, length))
    for title in sorted(sections):
        odd.append("section that is not listed: " + title.decode("ascii", "backslashreplace"))
        tables.append(take(title, title[:4], 0))
    return tables, odd


def file_name(number, signature):
    return "%02d-%s" % (number, re.sub(rb"[^A-Za-z0-9]", b"_", signature).decode("ascii"))


def main():
    root = pathlib.Path(__file__).resolve().parents[2] / "build" / "real"
    options = argparse.ArgumentParser()
    options.add_argument("hwid", nargs="*", help="only these machines")
    wanted = set(options.parse_args().hwid)

    repository = Repository(root / "collection")
    texts, dumps = {}, {}
    for name, blob in repository.files():
        if name.count("/") == 4:
            (dumps if name.endswith(".bin") else texts)[name.removesuffix(".bin")] = blob
    for folder in ("machines", "source"):
        shutil.rmtree(root / folder, ignore_errors=True)

    machines, problems, counts = [], [], collections.Counter()
    for name in sorted(texts):
        kind, make, _, model, hwid = name.split("/")
        if not re.fullmatch(r"[0-9A-F]{12}", hwid):
            sys.exit("not a name of a machine: " + ascii(name))
        if wanted and hwid not in wanted:
            continue
        written, odd = read_text(repository.read(texts[name]))
        tables = [("text" if data else "source" if source else "nothing", signature, "-", length or "-", data)
                  for signature, length, data, source in written]
        if name in dumps:
            dumped, more = read_dump(repository.read(dumps[name]))
            odd += more
            # The text was made from this dump. Where both have the bytes they have to be the same.
            if [table[0] for table in dumped] != [table[0] for table in written]:
                odd.append("dump and text list different tables")
            else:
                for (signature, _, data), (_, _, shown, _) in zip(dumped, written):
                    if shown is not None and shown != data[: len(shown)]:
                        odd.append("dump and text differ: " + signature.decode("ascii", "backslashreplace"))
                    counts["bytes in both"] += shown is not None
            tables = [("dump", signature, address, "-", data) for signature, address, data in dumped]

        folder = root / "machines" / hwid
        folder.mkdir(parents=True)
        rows = []
        for number, (origin, signature, address, listed, data) in enumerate(tables, 1):
            if signature in LEFT_OUT:
                origin, data = "left-out", None
            if data:
                (folder / (file_name(number, signature) + ".bin")).write_bytes(data)
            rows.append((number, file_name(number, signature) + ".bin" if data else "-",
                         signature.decode("ascii", "backslashreplace"), len(data or b""), origin, address, listed))
            counts[origin] += 1
        for number, (signature, length, _, source) in enumerate(written, 1):
            if source is not None:
                into = root / "source" / hwid / (file_name(number, signature) + ".dsl")
                into.parent.mkdir(parents=True, exist_ok=True)
                into.write_bytes(source)
                counts["sources"] += 1
        (folder / "tables.tsv").write_text("".join("%s\n" % "\t".join(map(str, row)) for row in rows))
        machines.append((hwid, kind, make, model, "dump" if name in dumps else "text", len(tables)))
        problems += [(hwid, line) for line in odd]

    (root / "machines.tsv").write_text("".join("%s\n" % "\t".join(map(str, row)) for row in machines))
    (root / "taken.tsv").write_text("".join("%s\t%s\n" % row for row in problems))
    origins = collections.Counter(row[4] for row in machines)
    print("machines %d, with a dump %d, only text %d" % (len(machines), origins["dump"], origins["text"]))
    for key, value in sorted(counts.items()):
        print("%-14s %d" % (key, value))
    print("did not fit    %d lines in build/real/taken.tsv" % len(problems))


main()
