#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Let the fuzzer look for inputs that break the library, 60 seconds or as many as are given: machines full of
# tables, then AML that is read, then AML that is run, or only one of them. In the container, after tests/fetch.sh
# and tests/run.sh:
#   ./dev tests/fuzz.sh [SECONDS] [tables|aml|run]
# What it finds is written to build/tables/found. Its inputs stay in build/tables for the next run.
set -eu
cd "$(dirname "$0")/.."
out=build/tables
seconds=${1:-60}
for what in ${2:-tables aml run}; do
    case $what in
    tables) source=tests/fuzz.c corpus=$out/corpus seeds=$out/seeds ;;
    aml) source=tests/fuzz_aml.c corpus=$out/corpus-aml seeds=$out/seeds-aml ;;
    run) source=tests/fuzz_run.c corpus=$out/corpus-run seeds=$out/seeds-run ;;
    *) echo "usage: tests/fuzz.sh [SECONDS] [tables|aml|run]"; exit 1 ;;
    esac
    mkdir -p "$corpus" "$out/found"
    clang -std=c23 -Wall -Wextra -Wconversion -Wshadow -Wvla -Werror -g -O2 -fsanitize=fuzzer,address,undefined \
        -fno-sanitize-recover=all src/*.c tests/fake.c "$source" -o "$out/fuzz-$what"
    python3 -I tests/seeds.py "$what" "$out" "$seeds"
    "$out/fuzz-$what" -seed=1 -max_len=6000 -max_total_time="$seconds" -timeout=5 -rss_limit_mb=1500 \
        -artifact_prefix="$out/found/" -print_final_stats=1 "$corpus" "$seeds" 2> "$out/fuzz.log" || {
        tail -40 "$out/fuzz.log"
        exit 1
    }
    echo "$what: $(grep -E '^Done' "$out/fuzz.log")"
done
