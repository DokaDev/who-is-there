# SPDX-License-Identifier: GPL-2.0-or-later
# Compare what the library says about the tables of QEMU with what iasl reads in them, and the number of CPUs
# with the command line that QEMU's own test gave the machine. Runs in the container:
#   python3 -I tests/expected.py build/tables/qemu build/tables/iasl build/tables/show
import pathlib
import re
import shutil
import subprocess
import sys

DATA = ("APIC",)

# From tests/qtest/bios-tables-test.c of QEMU 10.0.13: (places for CPUs, CPUs that are on).
CPUS = {
    "pc/APIC": (1, 1),
    "pc/APIC.cphp": (6, 2),
    "q35/APIC": (1, 1),
    "q35/APIC.acpihmat-generic-x": (3, 3),
    "q35/APIC.core-count": (54, 54),
    "q35/APIC.core-count2": (260, 260),
    "q35/APIC.cphp": (6, 2),
    "q35/APIC.thread-count": (54, 15),
    "q35/APIC.thread-count2": (260, 210),
    "q35/APIC.type4-count": (120, 100),
    "q35/APIC.xapic": (288, 1),
}

FIELD = re.compile(r"^\[[0-9A-F]+h (\d+) +[0-9A-F]+h\] +(.+?) : ?(.*)$")


def fields(path):
    """Name and value of every field that iasl prints with an offset, in order."""
    for line in path.read_text(errors="replace").splitlines():
        match = FIELD.match(line)
        if match:
            yield match[2], match[3].split(" [")[0].strip()


def number(text):
    return int(text.split()[0], 16)


def entries(found):
    """The fields split where a new entry begins; the first part is the table itself."""
    parts = [{}]
    for name, value in found:
        if name == "Subtable Type":
            parts.append({})
        parts[-1].setdefault(name, value)
    return parts


def header(top):
    letters = int.from_bytes(top["Signature"].strip('"').encode(), "big")
    return "table", [letters, number(top["Revision"]), number(top["Table Length"]), 1]


def madt(parts):
    top = parts[0]
    yield "madt.local_apic", [number(top["Local Apic Address"])]
    yield "madt.has_8259", [number(top["Flags (decoded below)"]) & 1]
    cpus, ioapics, overrides = [], [], []
    for entry in parts[1:]:
        kind = number(entry["Subtable Type"])
        if kind == 0:
            flags = number(entry["Flags (decoded below)"])
            cpus.append([number(entry["Local Apic ID"]), number(entry["Processor ID"]), flags & 1, flags >> 1 & 1, 1, 0])
        elif kind == 9:
            flags = number(entry["Flags (decoded below)"])
            cpus.append([number(entry["Processor x2Apic ID"]), number(entry["Processor UID"]), flags & 1, flags >> 1 & 1, 0, 1])
        elif kind == 1:
            ioapics.append([number(entry["I/O Apic ID"]), number(entry["Address"]), number(entry["Interrupt"])])
        elif kind == 2:
            overrides.append([number(entry["Source"]), number(entry["Interrupt"]), number(entry["Flags (decoded below)"])])
    yield from (("madt.cpu", cpu) for cpu in cpus)
    yield from (("madt.ioapic", ioapic) for ioapic in ioapics)
    yield from (("madt.override", override) for override in overrides)
    yield "madt.counts", [len(cpus), len(ioapics), len(overrides)]


READERS = {"APIC": madt}


def main():
    tables, work, show = (pathlib.Path(argument) for argument in sys.argv[1:4])
    names = sorted(
        str(path.relative_to(tables))
        for path in tables.glob("*/*")
        if path.name.split(".")[0] in DATA
    )
    shutil.rmtree(work, ignore_errors=True)
    work.mkdir(parents=True)
    copies = {}
    for name in names:
        copies[name] = work / (name.replace("/", "-") + ".dat")
        shutil.copyfile(tables / name, copies[name])
    subprocess.run(["iasl", "-d", *(path.name for path in copies.values())], cwd=work, check=True, capture_output=True)

    said = {name: [] for name in names}
    paths = {str(tables / name): name for name in names}
    output = subprocess.run([show, *paths], check=True, capture_output=True, text=True).stdout
    for line in output.splitlines():
        path, rest = line.split(" ", 1)
        said[paths[path]].append(rest)

    wrong = values = 0
    for name in names:
        parts = entries(fields(copies[name].with_suffix(".dsl")))
        expected = [header(parts[0]), *READERS[name.split("/")[1].split(".")[0]](parts)]
        expected = [" ".join([what, *(f"{value:x}" for value in line)]) for what, line in expected]
        values += len(expected)
        if said[name] != expected:
            wrong += 1
            print(f"{name}: differs from iasl")
            for line in expected:
                if line not in said[name]:
                    print(f"  only iasl:    {line}")
            for line in said[name]:
                if line not in expected:
                    print(f"  only library: {line}")
        if name in CPUS:
            cpus = [line.split() for line in said[name] if line.startswith("madt.cpu ")]
            got = (len(cpus), sum(cpu[3] == "1" for cpu in cpus))
            if got != CPUS[name]:
                wrong += 1
                print(f"{name}: {got} CPUs (places, on), the command line says {CPUS[name]}")
    print(f"expected: {len(names)} tables, {values} lines, {wrong} wrong")
    sys.exit(1 if wrong or not names else 0)


main()
