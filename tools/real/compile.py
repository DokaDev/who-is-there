#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Compile the AML of real machines again from the source that take-apart.py put aside:

    ./dev python3 -I tools/real/compile.py [HWID...]

Runs in the container. A machine without a dump gets the result as NN-SIGN.bin beside its other tables, and
tables.tsv says "compiled", or "forced" if iasl found errors and was told to go on. For a machine with a dump
the result is only compared with the bytes of the dump: that shows what compiling again changes.
build/real/compiled.tsv has one line for each source: HWID, table, from, what came out, the first error.

The source is foreign text. iasl writes to a name that the source gives and reads files that it names, so the
name is emptied, a source with an include is refused, and iasl works in an empty folder with limits.
"""
import argparse
import collections
import concurrent.futures
import pathlib
import re
import resource
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2] / "build" / "real"
NAME = re.compile(rb'^DefinitionBlock \("[^"]*"', re.M)
STRING = re.compile(rb'"(?:\\.|[^"\\\n])*"')
INCLUDE = re.compile(rb"\bInclude\s*\(|^\s*#", re.M)
ERROR = re.compile(rb"^Error\s+\d+ - *\n?\s*([^\n]*)", re.M)
SECONDS, BYTES = 60, 1 << 30


def limits():
    resource.setrlimit(resource.RLIMIT_AS, (BYTES, BYTES))
    resource.setrlimit(resource.RLIMIT_FSIZE, (BYTES // 16, BYTES // 16))


def run(source, *options):
    """(bytes or None, first error or None). -Pn: no preprocessor. -oa: leave names and numbers as they are
    written, which gives the bytes of the dump more often than the optimizations do."""
    with tempfile.TemporaryDirectory() as folder:
        folder = pathlib.Path(folder)
        (folder / "table.dsl").write_bytes(source)
        try:
            done = subprocess.run(
                ["iasl", "-Pn", "-vs", "-ve", "-oa", *options, "table.dsl"],
                cwd=folder, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                timeout=SECONDS, preexec_fn=limits,
            )
        except subprocess.TimeoutExpired:
            return None, "no end after %d s" % SECONDS
        result = folder / "table.aml"
        error = ERROR.search(done.stdout)
        error = error[1].decode("ascii", "backslashreplace") if error else None
        if done.returncode < 0:
            return None, "signal %d" % -done.returncode
        if done.returncode and not options:
            return None, error or "status %d" % done.returncode
        return (result.read_bytes() if result.exists() and result.stat().st_size >= 36 else None), error


def compile_one(path):
    source = path.read_bytes()
    if INCLUDE.search(STRING.sub(b'""', source)):
        return path, None, "refused", "include"
    source = NAME.sub(b'DefinitionBlock (""', source, count=1)
    data, error = run(source)
    if data is not None:
        return path, data, "compiled", ""
    data, more = run(source, "-f")
    return path, data, "forced" if data is not None else "failed", error or more or ""


def compared(data, length, original=None):
    if original is not None and data[36:] == original[36:]:
        return "same body"
    if len(data) == length:
        return "same length"
    return "shorter" if len(data) < length else "longer"


def table_rows(hwid):
    """Rows of tables.tsv, by the name of the file without its ending."""
    rows = {}
    for line in (ROOT / "machines" / hwid / "tables.tsv").read_text().splitlines():
        row = line.split("\t")
        rows["%02d-%s" % (int(row[0]), re.sub("[^A-Za-z0-9]", "_", row[2]))] = row
    return rows


def main():
    options = argparse.ArgumentParser()
    options.add_argument("hwid", nargs="*", help="only these machines")
    wanted = set(options.parse_args().hwid)
    paths = [path for path in sorted((ROOT / "source").glob("*/*.dsl"))
             if not wanted or path.parent.name in wanted]

    origins = {}
    for line in (ROOT / "machines.tsv").read_text().splitlines():
        row = line.split("\t")
        origins[row[0]] = row[4]

    counts, rows, tables = collections.Counter(), [], {}
    with concurrent.futures.ThreadPoolExecutor(2) as pool:
        for path, data, how, error in pool.map(compile_one, paths):
            hwid = path.parent.name
            place = ROOT / "machines" / hwid / (path.stem + ".bin")
            if data is not None and origins[hwid] == "text":
                row = tables.setdefault(hwid, table_rows(hwid))[path.stem]
                place.write_bytes(data)
                row[1], row[3], row[4] = place.name, str(len(data)), how
                how += ", " + (compared(data, int(row[6])) if row[6] != "-" else "length not known")
            elif data is not None and place.exists():
                original = place.read_bytes()
                how += ", " + compared(data, len(original), original)
            elif data is not None:
                how += ", not in the dump"
            counts[origins[hwid], how] += 1
            rows.append((hwid, path.stem, origins[hwid], how, error))

    for hwid, changed in tables.items():
        text = "".join("%s\n" % "\t".join(row) for row in changed.values())
        (ROOT / "machines" / hwid / "tables.tsv").write_text(text)
    (ROOT / "compiled.tsv").write_text("".join("%s\n" % "\t".join(row) for row in rows))
    for (origin, result), number in sorted(counts.items()):
        print("%-6s%-28s%d" % (origin, result, number))


main()
