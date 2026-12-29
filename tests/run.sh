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

# Cases made by hand. Of the messages of iasl, four are about what tests/ends.asl and tests/asl/values.asl do
# on purpose: a local without a value, a method that returns nothing, names that are not there.
asl() { iasl -ve -vw 6066 -vw 6080 -vw 6084 -vw 6088 -vw 6148 -p "$2" "$1" > "$2.txt" || { cat "$2.txt"; exit 1; }; }
asl tests/ends.asl "$out/ends"
# shellcheck disable=SC2086
clang $flags $sanitize -O1 src/*.c tests/fake.c tests/main.c tests/tables.c tests/madt.c tests/fadt.c \
    tests/others.c tests/s5.c tests/read.c tests/values.c tests/run.c -o "$out/by-hand"
"$out/by-hand" "$out/ends.aml"

# The tables of QEMU: the same as iasl reads.
# shellcheck disable=SC2086
clang $flags $sanitize -O1 src/*.c tests/fake.c tests/show.c -o "$out/show"
python3 -I tests/expected.py qemu "$out/qemu" "$out/iasl" "$out/show"

# AML: what acpiexec evaluates, for the tables of QEMU and for our own.
mkdir -p "$out/asl/run"
rm -f "$out"/exec/own-*
for file in tests/asl/*.asl; do
    name=$(basename "$file" .asl)
    asl "$file" "$out/asl/$name"
    cp "$out/asl/$name.aml" "$out/asl/run/"
done
# These are only for running: code at the level of a table does what a reader cannot see.
for file in tests/asl/run/*.asl; do
    asl "$file" "$out/asl/run/$(basename "$file" .asl)"
done
# shellcheck disable=SC2086
clang $flags $sanitize -O1 src/*.c tests/fake.c tests/aml.c -o "$out/aml"
# shellcheck disable=SC2086
clang $flags $sanitize -O1 src/*.c tests/fake.c tests/play.c -o "$out/play"
python3 -I tests/acpiexec.py off "$out/aml,$out/play" "$out/exec" "$out/qemu" "$out/asl"
python3 -I tests/acpiexec.py names "$out/aml" "$out/exec" "$out/qemu" "$out/asl"
python3 -I tests/acpiexec.py run "$out/play" "$out/exec" "$out/qemu" "$out/asl/run"
# AML with one byte changed, every byte in turn: running it comes to an end, and what becomes of the value for off.
"$out/play" broken "$out/ends.aml" "$out/asl/names.aml" "$out/qemu/pc/DSDT"
"$out/aml" devices "$out/asl/roots.aml" | grep '^root' | diff tests/asl/roots.txt -

# The same tables, broken. All counts are in build/tables/broken.txt.
# shellcheck disable=SC2086
clang $flags $sanitize -O2 src/*.c tests/fake.c tests/broken.c -o "$out/broken"
"$out/broken" "$out/qemu" > "$out/broken.txt"
grep -E '^(machine|all) ' "$out/broken.txt"
