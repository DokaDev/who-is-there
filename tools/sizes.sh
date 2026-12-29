#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# How much code and constants each way needs. Runs inside the toolchain container: ./dev tools/sizes.sh
#
# Only the functions that the kernel calls for a way are linked, with all that these call and nothing else.
# What two ways share is counted in both. Memory that is only reserved, like the list of the names, is not in
# it. In the parts of the kernel are the clock, the mapping of registers, and the panic with its printing
# where they are used.
set -eu
cd "$(dirname "$0")/.."
make -s -C kernel -j2
out=build/kernel/size.elf
trap 'rm -f "$out"' EXIT

size() {
    what=$1
    shift
    for name in "$@"; do
        set -- "$@" "--undefined=$name"
        shift
    done
    ld.lld -static --gc-sections --fatal-warnings -e 0 --image-base=0xffffffff80000000 -o "$out" "$@" \
        $(find build/kernel -name '*.o' ! -name 'main.c.o')
    llvm-size-19 -A "$out" | awk -v what="$what" '
        $1 ~ /^\.text/ { code += $2 }
        $1 ~ /^\.rodata/ { constants += $2 }
        END { printf "| %s | %d | %d |\n", what, code, constants }'
}

echo "| way | code | constants |"
echo "|---|---|---|"
size "tables found" acpi_find_tables acpi_get_table
size "tables found, CPUs in the MADT" acpi_find_tables acpi_get_table acpi_read_madt
size "tables found, memory window of PCI in the MCFG" acpi_find_tables acpi_get_table acpi_read_mcfg
size "tables found, registers in the FADT, DSDT" acpi_find_tables acpi_get_table acpi_read_fadt acpi_find_dsdt
size "off: letters" acpi_off_by_letters
size "off: bytes" acpi_off_by_bytes
size "off: names" aml_read acpi_off_by_names
size "roots of PCI from the names" aml_read aml_read_roots
size "off and roots from the names" aml_read acpi_off_by_names aml_read_roots
size "off: run" aml_start acpi_off_by_running
size "names read and AML run, off, roots, any call" aml_read aml_read_roots aml_start aml_run aml_element aml_find_buses \
    acpi_off_by_running
size "kernel: CPUs called" cpus_prepare cpus_call_all cpus_call_one
size "kernel: search of PCI, all ways of it" pci_search
size "kernel: search of PCI and base addresses" pci_search pci_read_bases
size "kernel: registers for off written" power_off
