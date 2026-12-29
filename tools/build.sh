#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Build the kernel and a disk image with it and the loader of first-light. Runs on the host.
# Leaves first-light/build/who-is-there/boot.img, and beside it the programs that start the machine: QEMU is
# in the toolchain container of first-light, which sees only its own folder.
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
loader=$root/first-light
if [ ! -e "$loader/dev" ]; then
    echo "build.sh: first-light/ is empty, fetch it with: git submodule update --init" >&2
    exit 2
fi
"$root/dev" make -s -C kernel -j2
out=$loader/build/who-is-there
mkdir -p "$out"
cp "$root/build/kernel/kernel.elf" "$root/tools/machine.py" "$root/tools/compare.py" "$out/"
cd "$loader"
./dev sh -c 'zig build loader &&
    tools/mkimage.sh build/who-is-there/boot.img zig-out/bin/BOOTX64.efi build/who-is-there/kernel.elf'
