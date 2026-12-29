# SPDX-License-Identifier: GPL-2.0-or-later
# The first inputs for tests/fuzz.c, out of the tables of QEMU:
#   python3 -I tests/seeds.py build/tables/qemu build/tables/seeds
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


def main():
    tables, out = (pathlib.Path(argument) for argument in sys.argv[1:3])
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    for name, (flags, files) in MACHINES.items():
        found = [table(tables / file) for file in files]
        parts = [bytes([flags, len(found)])]
        parts += [len(data).to_bytes(2, "little") + data for data in found]
        (out / name).write_bytes(b"".join(parts))


main()
