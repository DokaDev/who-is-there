# SPDX-License-Identifier: GPL-2.0-or-later
# Compare what the library says about AML with what acpiexec says. In the container:
#   python3 -I tests/acpiexec.py off build/tables/aml build/tables/exec build/tables/qemu build/tables/asl [build/real]
#   python3 -I tests/acpiexec.py names ...
# For QEMU: every DSDT. Then our own, tests/asl/*.asl after iasl. For the collection: the machines with their
# original bytes. The answers of acpiexec are kept in the second folder and used again. A difference in the first
# two is a failure.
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


def acpiexec(files, *arguments):
    """Output and how it ended. The tables are foreign: an empty folder, limits, no way to write."""
    with tempfile.TemporaryDirectory() as folder:
        # -dt: without its own allocation tracking, which takes most of the time on large tables
        command = ["acpiexec", "-dt", *arguments, *(str(file.resolve()) for file in files)]
        try:
            run = subprocess.run(
                command, cwd=folder, capture_output=True, timeout=2 * SECONDS, preexec_fn=limits, stdin=subprocess.DEVNULL
            )
        except subprocess.TimeoutExpired:
            return "", "time"
        return run.stdout.decode(errors="replace"), "" if run.returncode == 0 else f"ended with {run.returncode}"


def machines(qemu, own, real=None):
    for path in sorted(own.glob("*.aml")):
        yield "own", path.stem, [path]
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


def answers(wanted, keep, ending, *arguments):
    """What acpiexec says for each machine, from the folder if it is there already."""
    keep.mkdir(parents=True, exist_ok=True)

    def one(machine):
        kind, name, files = machine
        kept = keep / f"{kind}-{name.replace('/', '-')}.{ending}"
        if not kept.is_file():
            output, end = acpiexec(files, *arguments)
            kept.write_text(output + (f"\nacpiexec: {end}\n" if end else ""))
        return kept.read_text()

    with concurrent.futures.ThreadPoolExecutor(8) as pool:  # mostly waiting: Sleep in the code is a real one
        yield from pool.map(one, wanted)


def ours(program, mode, wanted):
    """What the library says: its lines for each machine, in the same order."""
    for machine in wanted:
        key = ",".join(map(str, machine[2]))
        run = subprocess.run([program, mode, key], check=True, capture_output=True, text=True)
        yield [line.split("\t") for line in run.stdout.splitlines()]


def table(counts, examples, titles):
    print(*titles, "count", "examples", sep="\t")
    for key in sorted(counts):
        print(*key, counts[key], "; ".join(examples[key]), sep="\t")


# --- the value for switching off ---


def off_values(output):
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


def off(program, keep, wanted):
    counts, examples = collections.Counter(), collections.defaultdict(list)
    kept = answers(wanted, keep, "s5", "-b", "evaluate \\_S5")
    for (kind, name, _), output, lines in zip(wanted, kept, ours(program, "off", wanted)):
        right = off_values(output)
        for _, way, got, *_ in lines:
            outcome = "nothing found" if got == "nothing" else "right" if got == right else "wrong value"
            if not right[0].isdigit():
                outcome = "right" if got == "nothing" else "a value, acpiexec has none"
            key = kind, way, outcome
            counts[key] += 1
            if outcome != "right" and len(examples[key]) < 4:
                examples[key].append(f"{name} {got} for {right}")
    table(counts, examples, ("tables", "way", "outcome"))
    # In our own tables are cases that only the names get right.
    return all(outcome == "right" for kind, way, outcome in counts if kind == "qemu" or (kind, way) == ("own", "names"))


# --- the names after loading ---

LINE = re.compile(r"^ *(\d+) +(\S{4}) (\w+) +0x[0-9a-f]+ +([0-9A-Fa-f]{3}) ?(.*)$")


def names_of_acpiexec(output):
    """path -> (kind, what is compared of it). Its list has the depth of each name, the names in order."""
    found, path = {}, []
    for line in output.partition("ACPI Namespace")[2].splitlines():
        match = LINE.match(line)
        if not match:
            continue
        depth, letters, kind, _, rest = match.groups()
        path[int(depth) :] = [letters]
        rest = rest.split(" Notify Object")[0]
        numbers = {word: int(number, 16) for word, number in re.findall(r"(Args|Len|Off|Addr|Elements|=) ([0-9A-Fa-f]+)", rest)}
        inside = re.findall(r"\[(....)\]", rest)
        value = ""
        if kind == "Method":
            value = f"{numbers.get('Args', 0)} {numbers.get('Len', 0)}"
        elif not numbers and kind in ("RegionField", "BankField", "IndexField", "BufferField"):
            value = "nothing behind it"
        elif kind in ("RegionField", "BankField", "IndexField"):
            value = f"{' '.join(inside)} {numbers['Off']} {numbers['Len']}"
        elif kind == "BufferField":
            value = str(numbers["Len"])
        elif kind in ("Alias", "MethodAlias"):
            kind, value = "Alias", rest.partition("Target ")[2][:4]
        elif kind == "Integer":
            kind, value = "Value", f"Integer {numbers['=']:016x}"
        elif kind == "String":
            text = rest.partition('"')[2].rpartition('"')[0].replace("\\\\", "\\")
            kind, value = "Value", "String " + text
        elif kind == "Buffer":
            kind, value = "Value", f"Buffer {numbers['Len']}"
        elif kind == "Package":
            kind, value = "Value", f"Package {numbers['Elements']}"
        found["\\" + ".".join(path)] = kind, value
    for own in ("\\_TI_", "\\_TI_._T97"):  # the program adds them itself
        found.pop(own, None)
    return found


def names(program, keep, wanted):
    counts, examples = collections.Counter(), collections.defaultdict(list)

    def count(kind, name, outcome, detail=""):
        key = kind, outcome
        counts[key] += 1
        if outcome != "the same" and len(examples[key]) < 4 and (not examples[key] or name not in examples[key][-1]):
            examples[key].append(f"{name} {detail}".strip())

    kept = answers(wanted, keep, "names", "-l", "-b", "namespace")
    for (kind, name, _), output, lines in zip(wanted, kept, ours(program, "names", wanted)):
        right = names_of_acpiexec(output)
        got = {}
        for what, *rest in lines:
            if what == "machine":
                if rest[1] != "whole":
                    count(kind, name, "no room")
            elif what == "remark":
                count(kind, name, "remark: " + rest[0], f"{pathlib.Path(rest[1]).name} {rest[2]}")
            else:
                got[what] = rest
        if not right:
            count(kind, name, "acpiexec has no names")
            continue
        for path, (theirs, value) in right.items():
            if path not in got and value == "nothing behind it":
                count(kind, name, "missing, acpiexec has nothing behind it", path)
                continue
            if path not in got:
                count(kind, name, "missing", f"{path} {theirs}")
                continue
            conditional, our_kind, our_value = got[path]
            where = "below an If: " if conditional == "if" else ""
            if our_kind != theirs:
                count(kind, name, where + f"{our_kind} for {theirs}", path)
            elif our_value.startswith("String"):
                text = bytes.fromhex(our_value.partition(" ")[2]).decode("latin-1")
                same = value.startswith("String ") and (text.startswith(value[7:]) or not text.isprintable())
                count(kind, name, where + ("the same" if same else "other value"), f"{path} {text} for {value}")
            elif value == "nothing behind it":
                count(kind, name, where + "found, acpiexec has nothing behind it", path)
            elif our_value == "?":
                count(kind, name, where + "value has to be run: " + value.split(" ")[0], path)
            elif our_value != value:
                count(kind, name, where + "other value", f"{path} {our_value} for {value}")
            else:
                count(kind, name, where + "the same")
        for path in got.keys() - right.keys():
            count(kind, name, "below an If: not there" if got[path][0] == "if" else "too much", path)
    table(counts, examples, ("tables", "outcome"))
    wrong = ("missing", "too much", "no room", "acpiexec has no names", "other value")
    # In our own tables, code outside of methods changes values.
    return not any(outcome.startswith(wrong[:4] if kind == "own" else wrong) for kind, outcome in counts if kind != "real")


def main():
    mode, program, keep, *folders = sys.argv[1:]
    wanted = list(machines(*map(pathlib.Path, folders)))
    if not wanted or not {"off": off, "names": names}[mode](program, pathlib.Path(keep), wanted):
        sys.exit("not the same as acpiexec")


main()
