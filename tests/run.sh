#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Build the library as an ordinary program with the sanitizers and run its tests. In the container, after
# tests/fetch.sh outside: ./dev tests/run.sh
set -eu
cd "$(dirname "$0")/.."
out=build/tables
mkdir -p "$out"
flags="-std=c23 -Wall -Wextra -Wconversion -Wshadow -Wvla -Werror -g"
sanitize="-fsanitize=address,undefined -fno-sanitize-recover=all"

clang-format --dry-run --Werror src/*.c src/*.h tests/*.c tests/*.h

# As the kernel uses it: without a standard library.
for file in src/*.c; do
    # shellcheck disable=SC2086
    clang $flags -O2 -ffreestanding -c "$file" -o "$out/$(basename "$file" .c).o"
done

# Cases made by hand.
# shellcheck disable=SC2086
clang $flags $sanitize -O1 src/*.c tests/fake.c tests/main.c tests/tables.c tests/madt.c tests/fadt.c \
    tests/others.c tests/s5.c tests/read.c -o "$out/by-hand"
"$out/by-hand"

# The tables of QEMU: the same as iasl reads.
# shellcheck disable=SC2086
clang $flags $sanitize -O1 src/*.c tests/fake.c tests/show.c -o "$out/show"
python3 -I tests/expected.py qemu "$out/qemu" "$out/iasl" "$out/show"

# AML: what acpiexec evaluates, for the tables of QEMU and for our own.
mkdir -p "$out/asl"
rm -f "$out"/exec/own-*
for file in tests/asl/*.asl; do
    name=$(basename "$file" .asl)
    iasl -ve -vw 6148 -p "$out/asl/$name" "$file" > "$out/asl/$name.txt" || { cat "$out/asl/$name.txt"; exit 1; }
done
# shellcheck disable=SC2086
clang $flags $sanitize -O1 src/*.c tests/fake.c tests/aml.c -o "$out/aml"
for what in off names; do
    python3 -I tests/acpiexec.py "$what" "$out/aml" "$out/exec" "$out/qemu" "$out/asl"
done
"$out/aml" devices "$out/asl/roots.aml" | grep '^root' | diff tests/asl/roots.txt -

# The same tables, broken. All counts are in build/tables/broken.txt.
# shellcheck disable=SC2086
clang $flags $sanitize -O2 src/*.c tests/fake.c tests/broken.c -o "$out/broken"
"$out/broken" "$out/qemu" > "$out/broken.txt"
grep -E '^(machine|all) ' "$out/broken.txt"
