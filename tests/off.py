# SPDX-License-Identifier: GPL-2.0-or-later
# Compare the ways to find the value for switching off with what acpiexec evaluates for \_S5. In the container:
#   python3 -I tests/off.py build/tables/off build/tables/exec build/tables/qemu [build/real]
# For QEMU: every DSDT. For the collection: the machines with their original bytes. The answers of acpiexec are
# kept in the second folder and used again. A wrong or missing value in the tables of QEMU is a failure.
import collections
import concurrent.futures
import pathlib
import re
import resource
import subprocess
import sys
import tempfile

SECONDS, BYTES = 60, 2 << 30


def limits():
    resource.setrlimit(resource.RLIMIT_AS, (BYTES, BYTES))
    resource.setrlimit(resource.RLIMIT_CPU, (SECONDS, SECONDS))
    resource.setrlimit(resource.RLIMIT_FSIZE, (0, 0))  # it cannot write a file


def acpiexec(files, commands):
    """Output and how it ended. The tables are foreign: an empty folder, limits, no way to write."""
    with tempfile.TemporaryDirectory() as folder:
        # -dt: without its own allocation tracking, which takes most of the time on large tables
        command = ["acpiexec", "-dt", "-b", commands, *(str(file.resolve()) for file in files)]
        try:
            run = subprocess.run(
                command, cwd=folder, capture_output=True, timeout=2 * SECONDS, preexec_fn=limits, stdin=subprocess.DEVNULL
            )
        except subprocess.TimeoutExpired:
            return "", "time"
        return run.stdout.decode(errors="replace"), "" if run.returncode == 0 else f"ended with {run.returncode}"


def right_values(output):
    """The two values as the reference implementation takes them for sleep, or the reason why there are none."""
    after = output.partition("Evaluating \\_S5")[2]
    if not after:
        return "not evaluated"
    numbers = [int(number, 16) for number in re.findall(r"^  +\[Integer\] = ([0-9A-F]+)$", after, re.M)]
    if "[Package]" not in after or not numbers:
        return "no package: " + " ".join(re.findall(r"AE_\w+", after)[:1])
    if len(numbers) == 1:
        return f"{numbers[0] & 0xFF} {numbers[0] >> 8 & 0xFF}"
    return f"{numbers[0] & 0xFF} {numbers[1] & 0xFF}"


def machines(qemu, real=None):
    for path in sorted(qemu.glob("*/DSDT*")):
        yield "qemu", str(path.relative_to(qemu)), [path]
    if not real:
        return
    for row in (real / "machines.tsv").read_text().splitlines():
        name, _, _, _, origin, _ = row.split("\t")
        if origin != "dump":
            continue
        folder = real / "machines" / name
        rows = [line.split("\t") for line in (folder / "tables.tsv").read_text().splitlines()]
        found = {sign: [folder / row[1] for row in rows if row[2] == sign and row[1] != "-"] for sign in ("DSDT", "SSDT")}
        yield "real", name, found["DSDT"][:1] + found["SSDT"]


def main():
    program, keep, *folders = (pathlib.Path(argument) for argument in sys.argv[1:5])
    keep.mkdir(parents=True, exist_ok=True)
    wanted = list(machines(*folders))

    def truth(machine):
        kind, name, files = machine
        kept = keep / f"{kind}-{name.replace('/', '-')}.s5"
        if not kept.is_file():
            output, end = acpiexec(files, "evaluate \\_S5")
            kept.write_text(output + (f"\nacpiexec: {end}\n" if end else ""))
        return right_values(kept.read_text())

    with concurrent.futures.ThreadPoolExecutor(8) as pool:  # mostly waiting: it really sleeps
        truths = list(pool.map(truth, wanted))

    said = {}
    arguments = {",".join(map(str, files)): (kind, name) for kind, name, files in wanted}
    keys = list(arguments)
    for i in range(0, len(keys), 50):
        output = subprocess.run([program, *keys[i : i + 50]], check=True, capture_output=True, text=True).stdout
        for line in output.splitlines():
            key, way, answer, *place = line.split("\t")
            said[arguments[key], way] = answer
    ways = list(dict.fromkeys(way for _, way in said))
    counts, example = collections.Counter(), {}
    for (kind, name, _), right in zip(wanted, truths):
        for way in ways:
            got = said[(kind, name), way]
            known = right[0].isdigit()
            outcome = "nothing found" if got == "nothing" else "right" if got == right else "wrong value"
            if not known:
                outcome = f"acpiexec: {right}; found {'nothing' if got == 'nothing' else 'a value'}"
            counts[kind, way, outcome] += 1
            detail = f"{got} for {right}" if outcome == "wrong value" else ""
            example.setdefault((kind, way, outcome), []).append(f"{name} {detail}".strip())
    print("tables\tway\toutcome\tmachines\texamples")
    for key in sorted(counts):
        print(*key, counts[key], "" if key[2] == "right" else "; ".join(example[key][:4]), sep="\t")
    if not wanted or any(kind == "qemu" and outcome != "right" for kind, _, outcome in counts):
        sys.exit("not every value of the machines of QEMU was found")


main()
