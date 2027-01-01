#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Build the kernel, start it once in QEMU and print what it says:
#   tools/boot.sh [kvm|tcg] [ORDER] [QEMU OPTIONS]
# ORDER is one word or more with commas between them, "" for none:
#     cpus            only the CPUs
#     pci             only PCI
#     run             only what is found by running AML: devices, CPUs, roots of PCI, the value for off
#     x2              the first CPU calls the others with numbers of 32 bits, also if the firmware did not
#     measure         times instead of finds, see tools/measure.py. With the word "run" as well those of running AML
#     page-fault      ends in the report of a page fault
#     run-over        the stack runs over its end: a double fault
#     off             switches the machine off, with the value of _S5_ from the names in AML. With the word
#                     "letters", "bytes" or "run" as well by that way. It is QEMU that says whether it went off
#     reset           starts the machine again through the register in the FADT. It is QEMU that says whether it
#                     did, and then ends
# Words with something wrong on purpose, with tcg only:
#     triple-fault    starts the machine again by an exception without a handler
#     wrong           with off or reset: a value that does nothing. Has to be before them
#     low-reset       the FADT says that the register for the reset is in memory below 1 MiB
#     no-madt         there is no MADT
#     no-enabled      no CPU in the MADT is enabled
#     not-listed      the first CPU is not in the MADT
#     late            each CPU that is called alone reports after the limit in time
#     few-names       room for 100 names in AML
#     few-values      with run: 80 KiB for the values of AML, 64 of them for the names
#     no-smi          ACPI is off, and the FADT names no port to turn it on
#     own             with run: the table tools/own.asl beside those of QEMU, on q35
# The options give the machine another shape, as in
#   tools/boot.sh kvm "" -smp 4,sockets=2,cores=2,maxcpus=8 -device pcie-root-port,id=a,chassis=1
# Runs on the host. The exit status is 0 only if the kernel reported success, or if the machine was switched off
# or started again as the order says. BOOT_LIMIT changes the limit in time, in seconds. BUILD=no starts what was
# built before.
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
accel=${1:-kvm} order=${2:-}
[ "$#" -lt 2 ] || shift
[ "$#" -lt 1 ] || shift
[ "${BUILD:-yes}" = no ] || "$root/tools/build.sh"
cd "$root/uefi-elf-loader"
# machine.py ends QEMU when its limit is over. The one here is for the case that it does not.
exec ./dev timeout -k 5 "$((${BOOT_LIMIT:-0} + 300))" python3 build/hardware-discovery/machine.py "$accel" "$order" "${BOOT_LIMIT:-0}" "$@"
