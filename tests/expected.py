# SPDX-License-Identifier: GPL-2.0-or-later
# Compare what the library says about the tables of QEMU with what iasl reads in them, and the number of CPUs
# with the command line that QEMU's own test gave the machine. Runs in the container:
#   python3 -I tests/expected.py build/tables/qemu build/tables/iasl build/tables/show
import pathlib
import re
import shutil
import subprocess
import sys

DATA = ("APIC", "FACP", "HPET", "MCFG", "SRAT")

# The FADT names two tables. In the played machine of three files they lie here (machine_address in fake.c).
FACS, DSDT = 0x7F010000, 0x7F020000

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
    """Offset, name and value of every field that iasl prints with an offset, in order."""
    for line in path.read_text(errors="replace").splitlines():
        match = FIELD.match(line)
        if match:
            yield int(match[1]), match[2], match[3].split(" [")[0].strip()


def number(text):
    return int(text.split()[0], 16)


def entries(found):
    """The fields split where a new entry begins; the first part is the table itself."""
    parts = [{}]
    for _, name, value in found:
        if name == "Subtable Type":
            parts.append({})
        parts[-1].setdefault(name, value)
    return parts


def header(top):
    letters = int.from_bytes(top["Signature"].strip('"').encode(), "big")
    return "table", [letters, number(top["Revision"]), number(top["Table Length"]), 1]


def madt(parts, _):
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


def fadt(_, found):
    at = {offset: value for offset, _, value in found}

    def value(offset):
        return number(at.get(offset, "0"))

    def register(offset):
        return [value(offset), value(offset + 1), value(offset + 2), value(offset + 3), value(offset + 4)]

    def twice(old, length, new):
        return register(new) if value(new + 4) else [1, value(length) * 8, 0, 0, value(old)]

    yield "fadt.dsdt", [DSDT, 0]
    yield "fadt.facs", [FACS, 0]
    yield "fadt.sci", [value(46)]
    yield "fadt.smi", [value(48), value(52), value(53)]
    yield "fadt.flags", [value(112), value(109)]
    yield "fadt.pm1a_event", twice(56, 88, 148)
    yield "fadt.pm1b_event", twice(60, 88, 160)
    yield "fadt.pm1a_control", twice(64, 89, 172)
    yield "fadt.pm1b_control", twice(68, 89, 184)
    yield "fadt.pm_timer", twice(76, 91, 208)
    yield "fadt.reset", register(116)
    yield "fadt.can", [value(112) >> 10 & 1, value(128), value(112) >> 20 & 1]
    yield "fadt.sleep_control", register(244)
    yield "fadt.sleep_status", register(256)


def named_by_fadt(tables, machine):
    facs, dsdt = ((tables / machine / name).read_bytes() for name in ("FACS", "DSDT"))
    yield "dsdt", [DSDT, dsdt[8], len(dsdt), 1]
    yield "facs", [FACS, len(facs), facs[32], int.from_bytes(facs[20:24], "little")]


def mcfg(_, found):
    ranges = [value for offset, _, value in found if offset >= 44]
    for i in range(0, len(ranges), 5):
        yield "mcfg.range", [number(value) for value in ranges[i : i + 4]]
    yield "mcfg.count", [len(ranges) // 5]


def hpet(_, found):
    at = {offset: number(value) for offset, _, value in found if offset >= 36 and "Structure" not in value}
    yield "hpet.registers", [at[40], at[41], at[42], at[43], at[44]]
    yield "hpet.block", [at[36], at[52], at[53], at[55]]


def srat(parts, _):
    cpus = []
    for entry in parts[1:]:
        kind = number(entry["Subtable Type"])
        if kind == 0:
            domain = number(entry["Proximity Domain Low(8)"])
        elif kind == 2:
            domain = number(entry["Proximity Domain"])
        else:
            continue
        cpus.append([number(entry["Apic ID"]), domain, number(entry["Flags (decoded below)"]) & 1])
    yield from (("srat.cpu", cpu) for cpu in cpus)
    yield "srat.count", [len(cpus)]


READERS = {"APIC": madt, "FACP": fadt, "HPET": hpet, "MCFG": mcfg, "SRAT": srat}


def main():
    tables, work, show = (pathlib.Path(argument) for argument in sys.argv[1:4])
    names = sorted(
        str(path.relative_to(tables)) for path in tables.glob("*/*") if path.name.split(".")[0] in DATA
    )
    shutil.rmtree(work, ignore_errors=True)
    work.mkdir(parents=True)
    copies, machines = {}, {}
    for name in names:
        copies[name] = work / (name.replace("/", "-") + ".dat")
        shutil.copyfile(tables / name, copies[name])
        files = [tables / name]
        if "/FACP" in name:
            files += [files[0].with_name("FACS"), files[0].with_name("DSDT")]
        machines[",".join(map(str, files))] = name
    subprocess.run(
        ["iasl", "-d", *(path.name for path in copies.values())], cwd=work, check=True, capture_output=True
    )

    said = {name: [] for name in names}
    output = subprocess.run([show, *machines], check=True, capture_output=True, text=True).stdout
    for line in output.splitlines():
        machine, rest = line.split(" ", 1)
        said[machines[machine]].append(rest)

    wrong = values = 0
    for name in names:
        machine, table = name.split("/")
        found = list(fields(copies[name].with_suffix(".dsl")))
        parts = entries(found)
        expected = [header(parts[0]), *READERS[table.split(".")[0]](parts, found)]
        if table.startswith("FACP"):
            expected += named_by_fadt(tables, machine)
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
