#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""How long each way takes, over several starts of the machine.

Runs on the host: tools/measure.py [kvm|tcg] [STARTS] [QEMU OPTIONS]
Without options a machine with 4 CPUs. In each start the kernel takes every way many times and prints the first,
the least, the median, the ninth of ten and the most. Here the median of the first ones, the median of the medians, the
lowest and the highest of them, and the most of all: if the medians are far apart, other things on the server had a
part in it. BOOT_LOCK as in tools/compare.sh.
A kernel goes the way that it has chosen once while it starts, so the first time is what it takes there. It is no cold
start: what came before it in the same start of the machine has filled caches.
call-all and call-each are from the first "start" to the last report, call-one is from INIT to the report of one
CPU, with a wait of 10 ms after INIT and with none.
names is reading all names of AML without running it, and off-names needs them. run-start is all that aml_start runs.
It can be called once only, so there is one time for each start of the machine, and RUNNING times as many starts for
all that runs AML. run-ask is asking all devices for what the order "run" prints, without printing. run-ask and off-run
need run-start before them.
"""
import collections
import fcntl
import os
import pathlib
import statistics
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
RUNNING = 4


def readable(nanoseconds):
    for unit, size in ("s", 1e9), ("ms", 1e6), ("us", 1e3):
        if nanoseconds >= size:
            return f"{nanoseconds / size:.3g} {unit}"
    return f"{nanoseconds} ns"


def start(accel, order, options):
    with open(os.environ.get("BOOT_LOCK", os.devnull), "a") as lock:
        if "BOOT_LOCK" in os.environ:
            fcntl.flock(lock, fcntl.LOCK_EX)
        done = subprocess.run([ROOT / "tools" / "boot.sh", accel, order, *options],
                              env=os.environ | {"BUILD": "no"}, stdin=subprocess.DEVNULL, capture_output=True, text=True)
    if done.returncode:
        sys.exit("\n".join(done.stdout.splitlines()[-5:]) + done.stderr)
    for line in done.stdout.splitlines():
        if line.startswith("run-failed"):  # its time would be that of something else
            sys.exit(line)
        if line.startswith("measure "):
            yield dict(word.split("=", 1) for word in line.split()[1:])


def main():
    words = sys.argv[1:]
    accel = words.pop(0) if words else "kvm"
    starts = int(words.pop(0)) if words else 5
    subprocess.run([ROOT / "tools" / "build.sh"], check=True, stdin=subprocess.DEVNULL)
    results = collections.defaultdict(list)
    for order, times in ("measure", starts), ("measure,run", RUNNING * starts):
        for _ in range(times):
            for result in start(accel, order, words or ["-smp", "4"]):
                results[result["what"]].append(result)
    print(f"{accel}\n\n| way | found | starts | times in a start | first | median | lowest and highest median | most |")
    print("|---|---|---|---|---|---|---|---|")
    for what, each in results.items():
        medians = sorted(int(result["median"]) for result in each)
        first = statistics.median_low(int(result["first"]) for result in each)
        if len({(result["found"], result["times"]) for result in each}) != 1:
            sys.exit(f"{what}: not the same in every start")
        print(f"| {what} | {each[0]['found']} | {len(each)} | {each[0]['times']} | {readable(first)} "
              f"| {readable(statistics.median_low(medians))} | {readable(medians[0])} to {readable(medians[-1])} "
              f"| {readable(max(int(result['most']) for result in each))} |")


if __name__ == "__main__":
    main()
