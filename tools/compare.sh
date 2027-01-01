#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Start the machines of tools/compare.py one after the other and compare what the kernel finds with what QEMU
# says is there:
#   tools/compare.sh [kvm|tcg] [MACHINE...]
# Without names all of them; those with something wrong on purpose are for tcg only. Runs on the host. BUILD=no starts what was built before. If other things start
# virtual machines too, BOOT_LOCK can name a file that is locked during each start.
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
accel=${1:-kvm}
[ "$#" -lt 1 ] || shift
[ "${BUILD:-yes}" = no ] || "$root/tools/build.sh"
cd "$root/uefi-elf-loader"
compare=build/hardware-discovery/compare.py
[ "$#" -gt 0 ] || set -- $(./dev python3 "$compare" list "$accel")
printf '%-20s%-5s%-18s%4s%6s%8s%9s\n' machine "" way there found missing "too much"
failed=""
for name in "$@"; do
    # shellcheck disable=SC2086
    ${BOOT_LOCK:+flock -w 600 "$BOOT_LOCK"} ./dev timeout -k 5 300 python3 "$compare" "$accel" "$name" || failed="$failed $name"
done
[ -z "$failed" ] || { echo "compare.sh: not as expected:$failed" >&2; exit 1; }
