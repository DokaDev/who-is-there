# SPDX-License-Identifier: GPL-2.0-or-later
# The first inputs for the fuzzer, out of the tables of QEMU and our own, which tests/run.sh has made:
#   python3 -I tests/seeds.py tables|aml|run build/tables build/tables/seeds
import pathlib
import shutil
import sys

MACHINES = {
    "pc": (3, ["pc/FACP", "pc/APIC.cphp", "pc/HPET", "pc/SRAT.cphp", "pc/FACS", "pc/DSDT"]),
    "q35": (1, ["q35/FACP", "q35/APIC.cphp", "q35/HPET", "q35/SRAT.cphp", "q35/MCFG", "q35/FACS", "q35/DSDT"]),
    "many": (1, ["q35/APIC.type4-count"]),
    "x2apic": (1, ["q35/APIC.xapic"]),
    "domains": (1, ["q35/SRAT.acpihmat-generic-x", "q35/APIC.acpihmat-generic-x"]),
    # Alone, so that a small table gets its share of the changes.
    "mcfg": (1, ["q35/MCFG"]),
    "hpet": (1, ["q35/HPET"]),
    "fadt": (1, ["q35/FACP", "q35/FACS", "q35/DSDT"]),
    "empty": (1, []),
}


def table(path):
    data = path.read_bytes()
    if data[:4] != b"DSDT":
        return data
    # Only the header of the DSDT is looked at, the rest would slow the fuzzer down.
    return data[:4] + (40).to_bytes(4, "little") + data[8:40]


def machines(tables):
    for name, (flags, files) in MACHINES.items():
        found = [table(tables / file) for file in files]
        parts = [bytes([flags, len(found)])]
        parts += [len(data).to_bytes(2, "little") + data for data in found]
        yield name, b"".join(parts)


def aml(tables, own):
    for path in [tables / "q35/DSDT", tables / "pc/DSDT", *sorted(own.glob("*.aml")), own.parent / "ends.aml"]:
        code = path.read_bytes()[36:]
        # In pieces that are short enough. Where a piece begins in the middle of something, it is broken AML.
        for start in range(0, len(code), 3000):
            piece = code[start : start + 3000]
            half = len(piece) // 2 if start else len(piece)
            yield f"{path.stem}-{path.parent.name}-{start}", bytes([2]) + half.to_bytes(2, "little") + piece


def main():
    what, build, out = sys.argv[1], *(pathlib.Path(argument) for argument in sys.argv[2:4])
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    for name, data in machines(build / "qemu") if what == "tables" else aml(build / "qemu", build / "asl"):
        (out / name).write_bytes(data)


main()
