# SPDX-License-Identifier: GPL-2.0-or-later
# Compare what the library says about tables with what iasl reads in them. Runs in the container:
#   python3 -I tests/expected.py qemu build/tables/qemu build/tables/iasl build/tables/show
#   python3 -I tests/expected.py real build/real/machines build/tables/iasl-real build/tables/show
# qemu: also the number of CPUs with the command line that QEMU's own test gave the machine.
# real: the machines that tools/real/take-apart.py made. Also counts the remarks of the library on all of their
# tables, AML too.
import collections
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

    def add(cpu, everyone):
        """The rule for a CPU that is named more than once, as it is written in src/acpi.h."""
        on = cpu[2] or cpu[3]
        if cpu[0] == everyone:
            return
        for old in cpus:
            if old[0] != cpu[0]:
                continue
            if on and not (old[2] or old[3]):
                old[1:4] = cpu[1:4]
            old[4] |= cpu[4]
            old[5] |= cpu[5]
            return
        cpus.append(cpu)

    for entry in parts[1:]:
        kind = number(entry["Subtable Type"])
        if kind == 0:
            flags = number(entry["Flags (decoded below)"])
            add([number(entry["Local Apic ID"]), number(entry["Processor ID"]), flags & 1, flags >> 1 & 1, 1, 0], 0xFF)
        elif kind == 9:
            flags = number(entry["Flags (decoded below)"])
            add([number(entry["Processor x2Apic ID"]), number(entry["Processor UID"]), flags & 1, flags >> 1 & 1, 0, 1], 0xFFFFFFFF)
        elif kind == 1:
            ioapics.append([number(entry["I/O Apic ID"]), number(entry["Address"]), number(entry["Interrupt"])])
        elif kind == 2:
            overrides.append([number(entry["Source"]), number(entry["Interrupt"]), number(entry["Flags (decoded below)"])])
    yield from (("madt.cpu", cpu) for cpu in cpus)
    yield from (("madt.ioapic", ioapic) for ioapic in ioapics)
    yield from (("madt.override", override) for override in overrides)
    yield "madt.counts", [len(cpus), len(ioapics), len(overrides)]


def fadt(_, found, as_they_are=False):
    at = {offset: value for offset, _, value in found}

    def value(offset):
        return number(at.get(offset, "0"))

    def register(offset):
        if value(offset + 4) == 0:
            return [0] * 5
        return [value(offset), value(offset + 1), value(offset + 2), value(offset + 3), value(offset + 4)]

    def twice(old, length, new):
        return register(new) if value(new + 4) or not value(old) else [1, value(length) * 8, 0, 0, value(old)]

    def addresses(old, new, filled_in):
        if not as_they_are:
            return [filled_in, 0]
        first = value(new) or value(old)
        return [first, value(old) if value(old) != first else 0]

    yield "fadt.dsdt", addresses(40, 140, DSDT)
    yield "fadt.facs", addresses(36, 132, FACS)
    yield "fadt.sci", [value(46)]
    yield "fadt.smi", [value(48), value(52), value(53)]
    yield "fadt.flags", [value(112), value(109)]
    yield "fadt.pm1a_event", twice(56, 88, 148)
    yield "fadt.pm1b_event", twice(60, 88, 160)
    yield "fadt.pm1a_control", twice(64, 89, 172)
    yield "fadt.pm1b_control", twice(68, 89, 184)
    yield "fadt.pm_timer", twice(76, 91, 208)
    yield "fadt.reset", register(116)
    yield "fadt.can", [value(112) >> 10 & 1 if value(120) else 0, value(128), value(112) >> 20 & 1 if value(8) >= 5 else 0]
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
        cpu = [number(entry["Apic ID"]), domain]
        if number(entry["Flags (decoded below)"]) & 1 and cpu[0] not in (old[0] for old in cpus):
            cpus.append(cpu)
    yield from (("srat.cpu", cpu) for cpu in cpus)
    yield "srat.count", [len(cpus)]


READERS = {"APIC": madt, "FACP": fadt, "HPET": hpet, "MCFG": mcfg, "SRAT": srat}


def disassemble(work, copies):
    """iasl on every file, a few at a time: one that it cannot read does not take the others with it."""
    names = [path.name for path in copies]
    for i in range(0, len(names), 50):
        subprocess.run(["iasl", "-d", *names[i : i + 50]], cwd=work, capture_output=True)


def say(show, arguments, *options):
    """What the library says, as lists of lines, without the remarks, and the remarks as pairs."""
    said, remarks = collections.defaultdict(list), collections.defaultdict(list)
    for i in range(0, len(arguments), 500):
        run = subprocess.run([show, *options, *arguments[i : i + 500]], check=True, capture_output=True, text=True)
        for line in run.stdout.splitlines():
            argument, rest = line.split(" ", 1)
            if rest.startswith("remark "):
                _, table, offset, problem = rest.split(" ", 3)
                remarks[argument].append((table, int(offset), problem))
            else:
                said[argument].append(rest)
    return said, remarks


def lines(values):
    return [" ".join([what, *(f"{value:x}" for value in line)]) for what, line in values]


def differences(name, expected, said):
    if said == expected:
        return 0
    print(f"{name}: differs from iasl")
    for line in expected:
        if line not in said:
            print(f"  only iasl:    {line}")
    for line in said:
        if line not in expected:
            print(f"  only library: {line}")
    return 1


def empty(work):
    shutil.rmtree(work, ignore_errors=True)
    work.mkdir(parents=True)


def qemu(tables, work, show):
    names = sorted(
        str(path.relative_to(tables)) for path in tables.glob("*/*") if path.name.split(".")[0] in DATA
    )
    empty(work)
    copies, machines = {}, {}
    for name in names:
        copies[name] = work / (name.replace("/", "-") + ".dat")
        shutil.copyfile(tables / name, copies[name])
        files = [tables / name]
        if "/FACP" in name:
            files += [files[0].with_name("FACS"), files[0].with_name("DSDT")]
        machines[name] = ",".join(map(str, files))
    disassemble(work, copies.values())
    said, remarks = say(show, list(machines.values()))
    wrong = values = 0
    for name in names:
        machine, table = name.split("/")
        found = list(fields(copies[name].with_suffix(".dsl")))
        parts = entries(found)
        expected = [header(parts[0]), *READERS[table.split(".")[0]](parts, found)]
        if table.startswith("FACP"):
            expected += named_by_fadt(tables, machine)
        values += len(expected)
        wrong += differences(name, lines(expected), said[machines[name]])
        for remark in remarks[machines[name]]:
            wrong += 1
            print(f"{name}: a remark: {remark}")
        if name in CPUS:
            cpus = [line.split() for line in said[machines[name]] if line.startswith("madt.cpu ")]
            got = (len(cpus), sum(cpu[3] == "1" for cpu in cpus))
            if got != CPUS[name]:
                wrong += 1
                print(f"{name}: {got} CPUs (places, on), the command line says {CPUS[name]}")
    print(f"expected: {len(names)} tables, {values} lines, {wrong} wrong")
    return 1 if wrong or not names else 0


def real(machines, work, show):
    empty(work)
    copies, tables = {}, []
    for listing in sorted(machines.glob("*/tables.tsv")):
        for row in listing.read_text().splitlines():
            _, file, signature, _, origin, *_ = row.split("\t")
            path = listing.with_name(file)
            # The FACS is not named by a root table and has no checksum. Compiled AML has a new one.
            if origin not in ("dump", "text") or signature in ("FACS", "RSDT", "XSDT") or signature.startswith("RSD"):
                continue
            if not path.is_file():
                continue
            tables.append((path, signature))
            if signature in DATA:
                copies[path] = work / f"{listing.parent.name}-{path.stem}.dat"
                shutil.copyfile(path, copies[path])
    disassemble(work, copies.values())
    said, remarks = say(show, [str(path) for path, _ in tables], "-1")

    wrong = values = unread = 0
    # For each kind of remark the tables and the machines that have it, and how often it is there.
    counts, with_remark, seen = collections.Counter(), collections.defaultdict(list), collections.Counter()
    for path, signature in tables:
        machine = path.parent.name
        seen[signature] += 1
        for table, offset, problem in remarks[str(path)]:
            if signature == "FACP" and table != "FACP":
                continue  # the DSDT and the FACS are not in the played machine
            kind = signature, problem, offset if signature in ("FACP", "HPET") else None
            counts[kind] += 1
            if path not in with_remark[kind]:
                with_remark[kind].append(path)
        if signature not in DATA:
            continue
        try:
            found = list(fields(copies[path].with_suffix(".dsl")))
            parts = entries(found)
            options = {"as_they_are": True} if signature == "FACP" else {}
            expected = lines([header(parts[0]), *READERS[signature](parts, found, **options)])
        except (OSError, KeyError, ValueError, IndexError) as error:
            unread += 1
            print(f"{machine} {path.name}: not compared, iasl gives no {error!r}")
            continue
        # Whether the checksum is right is counted below and not a value here.
        got = [" ".join(line.split()[:4] + ["1"]) if line.startswith("table ") else line for line in said[str(path)]]
        values += len(expected)
        wrong += differences(f"{machine} {path.name}", expected, got)
    print("table\tof\tremark\toffset\ttables\tmachines\tremarks\texample")
    for kind in sorted(counts, key=lambda kind: (kind[0], kind[1], kind[2] or 0)):
        signature, problem, offset = kind
        machines_with = sorted({path.parent.name for path in with_remark[kind]})
        columns = [signature, seen[signature], problem, "-" if offset is None else offset, len(with_remark[kind])]
        print(*columns, len(machines_with), counts[kind], machines_with[0], sep="\t")
    print(f"real: {len(copies)} data tables, {values} lines, {wrong} wrong, {unread} not compared, {len(tables)} tables looked at")
    return 1 if wrong or not tables else 0


def main():
    kind, *arguments = sys.argv[1:5]
    sys.exit({"qemu": qemu, "real": real}[kind](*map(pathlib.Path, arguments)))


main()
