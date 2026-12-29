# SPDX-License-Identifier: GPL-2.0-or-later
# Compare what the library says about AML with what acpiexec says. In the container:
#   python3 -I tests/acpiexec.py off build/tables/aml,build/tables/play build/tables/exec build/tables/qemu build/tables/asl [build/real]
#   python3 -I tests/acpiexec.py names ...
#   python3 -I tests/acpiexec.py run build/tables/play ...
# For QEMU: every DSDT. Then our own, tests/asl/*.asl after iasl. For the collection: the machines with their
# original bytes. The answers of acpiexec are kept in the second folder and used again. A difference in the first
# two is a failure.
import collections
import concurrent.futures
import gzip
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


def acpiexec(files, *arguments, commands=""):
    """Output and how it ended. The tables are foreign: an empty folder, limits, no way to write."""
    with tempfile.TemporaryDirectory() as folder:
        # -dt: without its own allocation tracking, which takes most of the time on large tables
        command = ["acpiexec", "-dt", *arguments, *(str(file.resolve()) for file in files)]
        try:
            run = subprocess.run(
                command, cwd=folder, capture_output=True, timeout=2 * SECONDS, preexec_fn=limits, input=commands.encode()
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
    said = [ours(one, "off", wanted) for one in program.split(",")]
    for (kind, name, _), output, *all_lines in zip(wanted, kept, *said):
        right = off_values(output)
        for _, way, got, *_ in sum(all_lines, []):
            outcome = "nothing found" if got == "nothing" else "right" if got == right else "wrong value"
            if not right[0].isdigit():
                outcome = "right" if got == "nothing" else "a value, acpiexec has none"
            key = kind, way, outcome
            counts[key] += 1
            if outcome != "right" and len(examples[key]) < 4:
                examples[key].append(f"{name} {got} for {right}")
    table(counts, examples, ("tables", "way", "outcome"))
    # In our own tables are cases that only the names and running get right.
    return all(outcome == "right" for kind, way, outcome in counts if kind == "qemu" or (kind == "own" and way in ("names", "run")))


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
            where = {"if": "below an If: ", "uncertain": "uncertain: ", "-": ""}[conditional]
            if our_kind != theirs:
                count(kind, name, where + f"{our_kind} for {theirs}", path)
            elif our_value.startswith("String"):
                text = bytes.fromhex(our_value.partition(" ")[2]).decode("latin-1")
                same = value.startswith("String ") and (text.startswith(value[7:]) or not text.isprintable())
                count(kind, name, where + ("the same" if same else "other value"), f"{path} {text} for {value}")
            elif value == "nothing behind it" != our_value:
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
    return not any(outcome.startswith(wrong) for kind, outcome in counts if kind != "real")


# --- running it ---

# For the machines of the collection, and for the others every method without arguments.
ITEM = re.compile(r"^ *\[([A-Za-z ]+)\] ?(?:Length ([0-9A-F]+)|Contains (\d+) Elements:)? ?=? ?(.*)$")
DUMP = re.compile(r"^ *[0-9A-F]+: ((?:[0-9A-F]{2} )+)")
STRING = re.compile(r'"(?:[^"\\]|\\.)*"')
PATH = re.compile(r"\\[A-Z0-9_.]*")

# What the library may say if the reference fails with this.
REASONS = {
    "AE_AML_UNINITIALIZED_LOCAL": "nothing was stored there",
    "AE_AML_UNINITIALIZED_ARG": "nothing was stored there",
    "AE_AML_UNINITIALIZED_ELEMENT": "nothing was stored there",
    "AE_NOT_FOUND": "no such name",
    "AE_AML_NO_RETURN_VALUE": "nothing was stored there",
    "AE_AML_OPERAND_TYPE": "wrong code or a value that does not fit",
    "AE_TYPE": "wrong code or a value that does not fit",
    "AE_AML_DIVIDE_BY_ZERO": "wrong code or a value that does not fit",
    "AE_AML_BUFFER_LIMIT": "wrong code or a value that does not fit",
    "AE_AML_PACKAGE_LIMIT": "wrong code or a value that does not fit",
    "AE_AML_STRING_LIMIT": "wrong code or a value that does not fit",
    "AE_AML_REGION_LIMIT": "wrong code or a value that does not fit",
    "AE_AML_LOOP_TIMEOUT": "too many steps",
    "nothing": "done",
}


class Odd(Exception):
    pass


def read_value(lines, at):
    """A value as acpiexec shows it, in the form of play.c, and the line behind it."""
    match = ITEM.match(lines[at]) if at < len(lines) else None
    if not match:
        raise Odd("no value")
    kind, length, count, rest = match.groups()
    at += 1
    if kind == "Integer":
        return f"{int(rest, 16):x}", at
    if kind == "String":
        return rest, at
    if kind == "Buffer":
        dump = DUMP.match(rest) or DUMP.match("0: " + rest)
        text = dump[1] if dump else ""
        while at < len(lines) and DUMP.match(lines[at]):
            text += DUMP.match(lines[at])[1]
            at += 1
        data = text.replace(" ", "").lower()
        if len(data) != 2 * int(length, 16):
            raise Odd("a buffer of another length")
        return "{" + data + "}", at
    if kind == "Package":
        elements = []
        for _ in range(int(count)):
            element, at = read_value(lines, at)
            elements.append(element)
        return "[" + ", ".join(elements) + "]", at
    if kind == "Object Reference":  # of the name it shows only the last part
        name = re.search(r"Name (\S{4})", rest)
        return "@" + (name[1] if name else rest), at
    if kind == "Null Object":
        return "-", at
    raise Odd("an object of the kind " + kind)


def values_of_acpiexec(output):
    """path, value for each question. A value that begins with ! is the reason why there is none."""
    for part in output.split("\n- evaluate ")[1:]:
        lines = part.splitlines()
        failed = re.search(r"^Evaluation of \S+ failed with status (\w+)", part, re.M)
        begins = [i for i, line in enumerate(lines) if line.startswith("Evaluation") and "returned object" in line]
        if failed:
            value = "!" + failed[1]
        elif not begins:
            value = "!nothing" if "No object was returned" in part or "No return" in part else "?no answer"
        else:
            try:
                value, _ = read_value([line for line in lines[begins[0] + 1 :] if not line.startswith("ACPI ")], 0)
            except Odd as odd:
                value = "?" + str(odd)
        yield lines[0].strip(), value


def short_paths(text):
    """A value of play.c with only the last part of each name."""
    out, at = "", 0
    while at < len(text):
        string, path = STRING.match(text, at), PATH.match(text, at)
        if string or path:
            out += string[0] if string else "@" + path[0][-4:]
            at = (string or path).end()
        else:
            out += text[at]
            at += 1
    return out


def same_name(kind, right, got):
    """The list of names has numbers whole, strings up to some length, of the others the size."""
    if kind != "Value":
        return True
    what, _, value = right.partition(" ")
    if what == "Integer":
        return got[:1].isalnum() and int(got, 16) == int(value, 16)
    if what == "String":
        return got[:1] == '"' and got.replace("\\\\", "\\").startswith('"' + value)
    if what == "Buffer":
        return got[:1] == "{" and len(got) // 2 - 1 == int(value)
    plain, depth, elements = STRING.sub("s", got), 0, 0
    for letter in plain:
        depth += (letter == "[") - (letter == "]")
        elements += letter == "," and depth == 1
    return got[:1] == "[" and (elements + 1 if plain != "[]" else 0) == int(value)


def run(program, keep, wanted):
    counts, examples = collections.Counter(), collections.defaultdict(list)
    keep.mkdir(parents=True, exist_ok=True)

    def count(kind, what, outcome, name, detail=""):
        key = kind, what, outcome
        counts[key] += 1
        if outcome != "the same" and len(examples[key]) < 4 and not any(name in example for example in examples[key]):
            examples[key].append(f"{name} {detail}"[:300])

    def one(machine):
        kind, name, files = machine
        mode = "all" if kind == "real" else "every"
        call = [program, mode, ",".join(map(str, files))]
        lines = subprocess.run(call, check=True, capture_output=True, text=True).stdout.splitlines()
        rows = [line.split("\t", 3) for line in lines]
        kept = keep / f"{kind}-{name.replace('/', '-')}.run.gz"
        if not kept.is_file():
            asked = "".join(f"evaluate {row[1]}\n" for row in rows if row[0] == "call")
            output, end = acpiexec(files, "-dr", commands=f"namespace\n{asked}quit\n")
            kept.write_bytes(gzip.compress(f"{output}\nacpiexec: {end}\n".encode()))
        return kind, name, rows, gzip.decompress(kept.read_bytes()).decode(errors="replace")

    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        for kind, name, rows, output in pool.map(one, wanted):
            count(kind, "start", rows[0][2], name)
            calls = [row for row in rows if row[0] == "call"]
            answers = list(values_of_acpiexec(output))
            if len(answers) != len(calls):
                count(kind, "start", "answers missing", name, f"{len(answers)} of {len(calls)}")
            for (_, path, what, got), (asked, right) in zip(calls, answers):
                assert path == asked, (name, path, asked)
                got, reason = short_paths(got), got[1:].split(" (")[0]
                if got == right:
                    outcome = "the same"
                elif got[0] == "!" and right[0] == "!":
                    fits = REASONS.get(right[1:]) == reason
                    outcome = ("both fail" if fits else "both fail, another reason") + f": {right[1:]}, {reason}"
                elif right[0] == "!":
                    outcome = "only acpiexec fails: " + right[1:]
                elif got[0] == "!":
                    outcome = "only the library fails: " + reason
                else:
                    outcome = "not understood: " + right[1:] if right[0] == "?" else "another value"
                count(kind, what, outcome, name, f"{path} {got[:80]} for {right[:80]}")
            right = names_of_acpiexec(output.partition("\n- evaluate ")[0])
            mine = {row[1]: row[2] for row in rows if row[0] == "name"}
            for path, (what, value) in right.items():
                if what != "Value":
                    continue
                got = mine.pop(path, None)
                outcome = "missing" if got is None else "the same" if same_name(what, value, got) else "another value"
                count(kind, "name", outcome, name, f"{path} {(got or '')[:80]} for {value[:80]}")
            for path in mine:
                count(kind, "name", "too much", name, path)
    table(counts, examples, ("tables", "what", "outcome"))
    # Its buffer for an answer is smaller than some _PRT of QEMU.
    fine = ("the same", "done", "both fail: ", "only acpiexec fails: AE_BUFFER_OVERFLOW")
    return all(outcome.startswith(fine) for kind, _, outcome in counts if kind != "real")


def main():
    mode, program, keep, *folders = sys.argv[1:]
    wanted = list(machines(*map(pathlib.Path, folders)))
    if not wanted or not {"off": off, "names": names, "run": run}[mode](program, pathlib.Path(keep), wanted):
        sys.exit("not the same as acpiexec")


main()
