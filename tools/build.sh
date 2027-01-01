#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Build the kernel and a disk image with it and the loader of uefi-elf-loader. Runs on the host.
# Leaves uefi-elf-loader/build/hardware-discovery/boot.img, and beside it the programs that start the machine: QEMU is
# in the toolchain container of uefi-elf-loader, which sees only its own folder.
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
loader=$root/uefi-elf-loader
if [ ! -e "$loader/dev" ]; then
    echo "build.sh: uefi-elf-loader/ is empty, fetch it with: git submodule update --init" >&2
    exit 2
fi
"$root/dev" make -s -C kernel -j2
"$root/dev" iasl -ve -p build/kernel/own tools/own.asl >/dev/null
out=$loader/build/hardware-discovery
mkdir -p "$out"
cp "$root/build/kernel/kernel.elf" "$root/build/kernel/own.aml" "$root/tools/machine.py" "$root/tools/compare.py" "$out/"
cd "$loader"
# Put in place whole: a machine may be starting from the one before.
./dev sh -c 'zig build loader && cd build/hardware-discovery &&
    ../../tools/mkimage.sh new.img ../../zig-out/bin/BOOTX64.efi kernel.elf && mv new.img boot.img'
