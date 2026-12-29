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

# shellcheck disable=SC2086
clang $flags $sanitize -O1 src/*.c tests/fake.c tests/main.c tests/tables.c tests/madt.c \
    tests/fadt.c tests/others.c -o "$out/by-hand"
"$out/by-hand"

# shellcheck disable=SC2086
clang $flags $sanitize -O1 src/*.c tests/fake.c tests/show.c -o "$out/show"
python3 -I tests/expected.py "$out/qemu" "$out/iasl" "$out/show"
