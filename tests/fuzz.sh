#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Let the fuzzer look for inputs that break the library, 60 seconds or as many as are given. In the container,
# after tests/fetch.sh outside: ./dev tests/fuzz.sh 60
# What it finds is written to build/tables/found. Its inputs stay in build/tables/corpus for the next run.
set -eu
cd "$(dirname "$0")/.."
out=build/tables
mkdir -p "$out/corpus" "$out/found"
clang -std=c23 -Wall -Wextra -Wconversion -Wshadow -Wvla -Werror -g -O2 -fsanitize=fuzzer,address,undefined \
    -fno-sanitize-recover=all src/*.c tests/fake.c tests/fuzz.c -o "$out/fuzz"
python3 -I tests/seeds.py "$out/qemu" "$out/seeds"
"$out/fuzz" -seed=1 -max_len=6000 -max_total_time="${1:-60}" -timeout=5 -rss_limit_mb=1500 \
    -artifact_prefix="$out/found/" -print_final_stats=1 "$out/corpus" "$out/seeds" 2> "$out/fuzz.log" || {
    tail -40 "$out/fuzz.log"
    exit 1
}
grep -E '^Done|average_exec' "$out/fuzz.log"
