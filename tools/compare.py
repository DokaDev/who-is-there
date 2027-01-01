#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Starts one of the machines below and compares what the kernel has found with what QEMU says is there.

Runs inside the toolchain container of uefi-elf-loader, see tools/compare.sh. One line for each way: machine,
accelerator, way, how many are there, found, missing, too much. "missing" is there and was not found, "too much"
was found and is not there. A line ends with "UNEXPECTED" and what it is about if the difference is another one
than the list below says. Exit status 1 if there is such a line, or if the kernel did not come to its end.
What the kernel has printed stays in logs/ beside this file.
"""
import argparse
import collections
import re
import sys

from machine import ACCEL, HERE, SUCCESS, TCG_ONLY, Failure, Machine

# CPUs and functions on PCI that the options ask for: known without asking anybody. `different` has the ways
# that are expected not to find exactly what is there: (missing, too much). `order` is for the kernel, to leave
# out a part that takes long and says nothing new, or to do something else. `says` has the complaints that are
# expected: how they begin, and how many there are.
Shape = collections.namedtuple("Shape", "options cpus functions different order says", defaults=[{}, "", {}])

SEARCHES = "every", "bridges", "roots", "rule"
BRIDGES = "ports-bridges", "memory-bridges"
BY_THE_RULE = *BRIDGES, "ports-roots", "memory-roots", "ports-rule", "memory-rule"

# How QEMU calls a device that is not on PCI, and how it is called in AML.
NAMES = {"isa-serial": "PNP0501", "isa-parallel": "PNP0400", "mc146818rtc": "PNP0B00", "ps2-kbd": "PNP0303",
         "ps2-mouse": "PNP0F13", "hpet": "PNP0103", "fw_cfg_io": "QEMU0002", "q35-pcihost": "PNP0A08",
         "i440FX-pcihost": "PNP0A03", "pxb-host": "root", "pxb-pcie-host": "root", "isa-fdc": "PNP0700"}
# These have no name of their own in AML. i8042 is the controller that keyboard and mouse are behind, and the
# interrupt controllers follow from the MADT.
NAMELESS = {"ioapic", "isa-i8259", "isa-pit", "isa-pcspk", "i8257", "i8042", "port92", "vmport", "vmmouse",
            "isa-debug-exit", "cfi.pflash01", "kvmvapic"}

# q35 has 4 functions of its own: host bridge, LPC bridge, SATA, SMBus.
MACHINES = {
    "one": Shape("-smp 1", 1, 4),
    "two": Shape("-smp 2", 2, 4),
    "eight": Shape("-smp 8", 8, 4),
    # 3 cores take 2 bits: the numbers are 0 1 2 4 5 6.
    "gap": Shape("-smp 6,sockets=2,cores=3,threads=1", 6, 4),
    "threads": Shape("-smp 8,sockets=2,cores=2,threads=2", 8, 4),
    # Places for CPUs that are not there: the table lists them.
    "places": Shape("-smp 3,sockets=2,cores=2,threads=2,maxcpus=8", 3, 4, {"table-all": (0, 5)}),
    # One of the places is taken, but not the next one.
    "far-place": Shape("-smp 1,sockets=2,cores=2,threads=2,maxcpus=8 -device CPU,socket-id=1,core-id=1,thread-id=1",
                       2, 4, {"table-all": (0, 6)}),
    # Numbers from 255 on do not fit into the old form of the table and of a call.
    "far-numbers": Shape("-machine q35,kernel-irqchip=split -device intel-iommu,intremap=on,eim=on "
                         "-smp 1,sockets=300,cores=1,threads=1,maxcpus=300 "
                         "-device CPU,socket-id=254,core-id=0,thread-id=0 "
                         "-device CPU,socket-id=255,core-id=0,thread-id=0 "
                         "-device CPU,socket-id=299,core-id=0,thread-id=0", 4, 5, {"table-all": (0, 296)}, "cpus"),
    # The first CPU uses 32 bits for the numbers, the others still 8.
    "mixed": Shape("-smp 6,sockets=2,cores=3,threads=1", 6, 4, {}, "cpus,x2"),
    # Function 0 with more functions, and numbers left out between them. The display has a prefetchable base
    # address with 32 bits.
    "first-bus": Shape("-device virtio-rng-pci,bus=pcie.0,addr=4.0,multifunction=on "
                       "-device virtio-rng-pci,bus=pcie.0,addr=4.3 -device qemu-xhci,bus=pcie.0,addr=4.7 "
                       "-device e1000e,bus=pcie.0 -device pci-serial,bus=pcie.0 -device VGA,bus=pcie.0", 1, 10),
    # A switch behind a root port, an old bus with another one behind it, and a port with nothing.
    "bridges": Shape("-device pcie-root-port,id=a,chassis=1,bus=pcie.0 -device x3130-upstream,id=b,bus=a "
                     "-device xio3130-downstream,id=c,bus=b,chassis=2 -device virtio-rng-pci,bus=c "
                     "-device xio3130-downstream,id=d,bus=b,chassis=3 -device e1000e,bus=d "
                     "-device pcie-pci-bridge,id=e,bus=pcie.0 -device pci-bridge,id=f,bus=e,chassis_nr=4 "
                     "-device pci-serial,bus=f -device e1000,bus=e "
                     "-device pcie-root-port,id=g,chassis=5,bus=pcie.0", 1, 15),
    "second-root": Shape("-device pxb-pcie,id=a,bus_nr=128,bus=pcie.0 "
                         "-device pcie-root-port,id=b,bus=a,chassis=1 -device virtio-net-pci,bus=b", 1, 7,
                         {way: (2, 0) for way in BRIDGES}),
    # Against the rules of PCI, but QEMU allows it.
    "no-function-0": Shape("-device virtio-rng-pci,bus=pcie.0,addr=5.2", 1, 5,
                           {way: (1, 0) for way in BY_THE_RULE}),
    # Everything at once, for tools/kernel_mistakes.py.
    "all": Shape("-smp 4,sockets=2,cores=3,threads=1,maxcpus=6 "
                 "-device pcie-root-port,id=a,chassis=1,bus=pcie.0,addr=3.0,multifunction=on "
                 "-device pcie-root-port,id=b,chassis=2,bus=pcie.0,addr=3.1 -device x3130-upstream,id=c,bus=b "
                 "-device xio3130-downstream,id=d,bus=c,chassis=3 -device virtio-net-pci,bus=d "
                 "-device e1000e,bus=a -device pci-serial,bus=pcie.0 "
                 "-device virtio-rng-pci,bus=pcie.0,addr=5.0,multifunction=on "
                 "-device virtio-rng-pci,bus=pcie.0,addr=5.6 -device pxb-pcie,id=e,bus_nr=128,bus=pcie.0 "
                 "-device pcie-root-port,id=f,bus=e,chassis=4 -device virtio-net-pci,bus=f", 4, 16,
                 {"table-all": (0, 2), **{way: (2, 0) for way in BRIDGES}}),
    # A second serial port and no HPET: neither is on PCI.
    "serial": Shape("-machine q35,hpet=off -serial null", 1, 4),
    # Every CPU that is called alone reports after the limit. It must not be taken for the next one.
    "late": Shape("-smp 4", 4, 4, {"call-each": (3, 0)}, "late,cpus", {"cpu-lost way=each arrived=1 reported=0": 3}),
    # Tables of the CPUs that cannot be right on a machine that runs.
    "no-madt": Shape("-smp 2", 2, 4, {"table-enabled": (2, 0), "table-all": (2, 0), "call-each": (1, 0)},
                     "no-madt,cpus", {"madt-wrong there is none": 1, "cpu-not-listed way=all id=1": 1,
                                      "0 places in the table, 2 in QEMU": 1}),
    "no-enabled": Shape("-smp 2", 2, 4, {"table-enabled": (2, 0)}, "no-enabled,cpus",
                        {"madt-wrong no CPU is enabled": 1}),
    "not-listed": Shape("-smp 2", 2, 4, {"table-enabled": (1, 1), "table-all": (1, 1)}, "not-listed,cpus",
                        {"madt-wrong the CPU that asks is not in it: id=0": 1}),
    # Room for 100 names in AML: the second root and most devices are not among them. Everything else goes on.
    "few-names": Shape("-device pxb-pcie,id=a,bus_nr=128,bus=pcie.0 "
                       "-device pcie-root-port,id=b,bus=a,chassis=1 -device virtio-net-pci,bus=b", 1, 7,
                       {"names": (7, 0), **{way: (2, 0) for way in (*BRIDGES, "ports-roots", "memory-roots")}},
                       "few-names", {"remark AML has more names than the 100 that there is room for": 1}),
    # All 42 DSDTs of q35 and pc that QEMU has for its own tests say 0 for off. That the value matters shows only
    # in off-wrong: with 7 nothing happens.
    "reset": Shape("", 1, 4, {}, "reset"),
    # The same registers with a value that does nothing: then it is the value that resets and switches off.
    "reset-wrong": Shape("", 1, 4, {}, "wrong,reset", {"PANIC reset: nothing happened": 1}),
    "off-wrong": Shape("", 1, 4, {}, "wrong,off", {"PANIC off: nothing happened": 1}),
    # The port of the reset register, said to be in memory, as in some real machines.
    "low-reset": Shape("", 1, 4, {}, "low-reset,reset",
                       {"remark table=FACP": 1, "PANIC reset: the register is in memory below 1 MiB": 1}),
    "off-letters": Shape("", 1, 4, {}, "off,letters"),
    "off-bytes": Shape("", 1, 4, {}, "off,bytes"),
    "off-names": Shape("", 1, 4, {}, "off"),
    "off-run": Shape("", 1, 4, {}, "off,run"),
    "old-off": Shape("-machine pc", 1, 4, {}, "off"),
    # The bit for ACPI is 0, and there is no port to turn it on: then it is on.
    "no-smi": Shape("", 1, 4, {}, "no-smi,off"),
    # An older machine, without registers of PCI in memory. Host bridge, ISA bridge, IDE, power.
    "old": Shape("-machine pc -smp 2", 2, 4),
    "old-second-root": Shape("-machine pc -device pxb,id=a,bus_nr=128,bus=pci.0 -device e1000,bus=a", 1, 7,
                             {way: (2, 0) for way in BRIDGES}),
}

# What AML gives when it is run, on machines from above.
for name in "one", "places", "far-numbers", "all", "serial", "old", "old-second-root", "no-madt":
    MACHINES[f"run-{name}"] = MACHINES[name]._replace(different={}, says={}, order="run")
MACHINES["run-no-madt"] = MACHINES["run-no-madt"]._replace(order="no-madt,run")
# Too little room for the names: nothing can be run, and the kernel goes on.
MACHINES["run-few-names"] = MACHINES["few-names"]._replace(
    different={"names": (7, 0), "run-names": (8, 0), "run-cpus": (1, 0), "run-roots": (2, 0)}, order="few-names,run",
    says={"remark AML has more names than the 100 that there is room for": 1, "run-failed start table=": 1,
          "0 places in AML, 1 in QEMU": 1, "the ways to off differ": 1})

# Room for all names, but not for the values: letters, bytes and names still find the value for off.
MACHINES["run-few-values"] = Shape("", 1, 4, {"run-names": (7, 0), "run-cpus": (1, 0), "run-roots": (1, 0)},
                                   "few-values,run", {"run-failed start table=": 1, "0 places in AML, 1 in QEMU": 1,
                                                      "the ways to off differ": 1})

# With the table tools/own.asl, for what the tables of QEMU do not have. Its root is not there for QEMU, and it has
# buses that the root of QEMU has too. Two methods read memory that the kernel refuses.
MACHINES["run-own"] = Shape("", 1, 4, {"run-roots": (0, 1)}, "own,run",
                            {"run-failed path=\\_SB_.OWN5._CRS": 1, "run-failed path=\\_SB_.OWN6._CRS": 1,
                             "two roots have the same buses": 1})
MACHINES["off-own"] = Shape("", 1, 4, {}, "own,off,run")
# What _STA says there. OWN3.BELO must not be asked.
OWN = {"OWN0": 11, "OWN1": 0, "OWN2": 15, "OWN3": 0, "OWN4": 8, "OWN4.BELO": 15, "OWN5": 15, "OWN6": 15}


def fields(line):
    return dict(word.split("=", 1) for word in line.split() if "=" in word)


def all_functions(devices):
    for device in devices:
        yield device
        yield from all_functions(device.get("pci_bridge", {}).get("devices", []))


def place(device):
    return f"{device['bus']:02x}:{device['slot']:02x}.{device['function']}"


def truth_of_functions(answer):
    return {(place(d), f"{d['id']['vendor']:04x}:{d['id']['device']:04x}", f"{d['class_info']['class']:04x}")
            for bus in answer for d in all_functions(bus["devices"])}


def truth_of_bases(answer):
    """QEMU says -1 for an address that is not in use at the moment."""
    result = {}
    for bus in answer:
        for device in all_functions(bus["devices"]):
            for region in device["regions"]:
                kind = "io" if region["type"] == "io" else \
                    "rom" if region["bar"] == 6 else "memory64" if region.get("mem_type_64") else "memory32"
                result[place(device), region["bar"]] = (kind, region["size"], region["address"])
    return result


class Comparison:
    def __init__(self, name, accel, limit):
        self.limit = limit
        self.accesses = ["ports"] if "-machine pc" in MACHINES[name].options else ["ports", "memory"]
        self.name, self.accel, self.shape, self.failed = name, accel, MACHINES[name], False
        self.said = collections.Counter()

    def line(self, way, there, found, note=""):
        """`found` may have something twice."""
        missing, extra = there - set(found), collections.Counter(found)
        extra.subtract(there)
        extra = +extra
        numbers = len(missing), extra.total()
        text = f"{self.name:20}{self.accel:5}{way:18}{len(there):4}{len(found):6}{numbers[0]:8}{numbers[1]:9}"
        if numbers != self.shape.different.get(way, (0, 0)):
            self.failed = True
            note += f" UNEXPECTED missing {sorted(missing)} too much {sorted(extra)}"
        print(f"{text}  {note}".rstrip(), flush=True)

    def wrong(self, text):
        for beginning in self.shape.says:
            if text.startswith(beginning):
                self.said[beginning] += 1
                return
        self.failed = True
        print(f"{self.name:20}{self.accel:5}UNEXPECTED {text}", flush=True)

    def check_said(self):
        for beginning, times in self.shape.says.items():
            if self.said[beginning] == times:
                print(f"{self.name:20}{self.accel:5}as expected, {times} times: {beginning}", flush=True)
            else:
                self.failed = True
                print(f"{self.name:20}{self.accel:5}UNEXPECTED {self.said[beginning]} instead of {times} times: "
                      f"{beginning}", flush=True)

    def check_ways(self, tried, expected):
        """A way that was left out finds nothing wrong."""
        if set(tried) != set(expected):
            self.wrong(f"tried {sorted(tried)} instead of {sorted(expected)}")

    def compare_cpus(self, lines, answer):
        there = {cpu["apic-id"] for cpu in answer["cpus"]}
        if len(there) != self.shape.cpus:
            self.wrong(f"QEMU has {len(there)} CPUs")
        table, ways = [], collections.defaultdict(list)
        for line in lines:
            if line.startswith("cpu way="):
                cpu = fields(line)
                if cpu["way"] == "table":
                    table.append((int(cpu["id"]), cpu["state"]))
                else:
                    ways[cpu["way"]].append(int(cpu["id"]))
                    number, narrow = int(cpu["id"]), {"leaf1"} if cpu["x2"] == "1" else {"leaf1", "register"}
                    if any(int(v) != (number & 0xff if k in narrow else number)
                           for k, v in cpu.items() if k.startswith("leaf") or k == "register"):
                        self.wrong(f"numbers of one CPU differ: {line}")
        self.line("table-enabled", there, [n for n, state in table if state == "enabled"])
        self.line("table-all", there, [n for n, state in table], f"{len(answer['places'])} places")
        for way in "all", "each":
            took = [int(fields(line)["last_us"]) for line in lines if line.startswith(f"cpus way={way} ")]
            self.line(f"call-{way}", there, ways["self"] + ways[way], f"{max(took, default=0)} us")
        again = [fields(line) for line in lines if line.startswith("cpus way=again ")]
        if len(again) != bool(ways["each"]) or any(call["came"] != call["times"] for call in again):
            self.wrong(f"called again and again: {again}")
        self.compare_topology(lines, answer["cpus"], ways["self"] + ways["all"])
        if len(table) != len(answer["places"]):
            self.wrong(f"{len(table)} places in the table, {len(answer['places'])} in QEMU")

    def compare_topology(self, lines, cpus, numbers):
        """The first CPU says which bits of a number are the thread and which the core."""
        shifts = {}
        for line in lines:
            if line.startswith("cpuid leaf=b "):
                level = fields(line)
                shifts[level["type"]] = int(level["shift"])
        there = {tuple(cpu["props"].get(f"{part}-id", 0) for part in ("socket", "core", "thread")) for cpu in cpus}
        thread, core = shifts.get("1", 0), shifts.get("2", 0)
        self.line("cpuid-place", there, [(n >> core, (n & (1 << core) - 1) >> thread, n & (1 << thread) - 1)
                                         for n in numbers], "socket, core, thread")

    def compare_functions(self, lines, answer):
        there = truth_of_functions(answer)
        if len(there) != self.shape.functions:
            self.wrong(f"QEMU has {len(there)} functions on PCI")
        found, time = collections.defaultdict(list), {}
        for line in lines:
            if line.startswith("pci way="):
                time[fields(line)["way"]] = fields(line)
            elif line.startswith("function way="):
                f = fields(line)
                found[f["way"]].append((f["at"].removeprefix("0000:"), f["id"], f["class"][:4]))
        self.check_ways(time, [f"{access}-{search}" for access in self.accesses for search in SEARCHES])
        for way, said in time.items():
            self.line(way, there, found[way], f"{said['us']} us, {said['asked']} places")

    def compare_run(self, lines, answer):
        """What the methods in AML return: bit 0 of _STA says that a device is there."""
        single = [fields(line) for line in lines if line.startswith("single-registers ")]
        if len(single) != 1 or single[0]["functions"] == "0" or single[0]["wrong"] != "0":
            self.wrong(f"single registers: {single}")
        self.compare_names(lines, answer, "run-names", "device path=")
        read = {fields(line)["path"] for line in lines if line.startswith("named path=")}
        run = {fields(line)["path"]: fields(line) for line in lines if line.startswith("device path=")}
        cpus = {fields(line)["path"] for line in lines if line.startswith("processor path=")}
        said = {path for path, device in run.items() if device["hid"] != "none"}
        gone = sorted(path for path, device in run.items() if not int(device["status"]) & 1)
        print(f"{self.name:20}{self.accel:5}{len(run)} devices, {len(said)} say what they are, of these "
              f"{len(said - read)} only by running; {len(read - set(run) - cpus)} only by reading; "
              f"{len(gone)} are not there by _STA {' '.join(gone)}".rstrip(), flush=True)
        for line in lines:
            if line.startswith(("run asked ", "run end ")):
                print(f"{self.name:20}{self.accel:5}{line}", flush=True)
        start = [fields(line) for line in lines if line.startswith("run start ")]
        if len(start) != 1:
            self.wrong(f"AML was started {len(start)} times")
            return
        processors = [fields(line) for line in lines if line.startswith("processor path=")]
        present = [int(p.get("id", -1)) for p in processors if int(p["status"]) & 1]
        self.line("run-cpus", {cpu["apic-id"] for cpu in answer["cpus"]}, present,
                  f"{len(processors)} places, {start[0]['us']} us for the start")
        if len(processors) != len(answer["places"]):
            self.wrong(f"{len(processors)} places in AML, {len(answer['places'])} in QEMU")
        roots = [fields(line) for line in lines if line.startswith("root way=run ")]
        self.line("run-roots", {(0, bus["bus"]) for bus in answer["pci"]},
                  [(int(root["segment"]), int(root["buses"].split("-")[0])) for root in roots],
                  ", ".join(root["buses"] for root in roots))
        buses = [bus for root in roots for bus in range(int(root["buses"].split("-")[0]),
                                                        int(root["buses"].split("-")[1]) + 1)]
        if len(buses) != len(set(buses)):
            self.wrong("two roots have the same buses")

    def compare_own(self, lines):
        found = {fields(line)["path"].removeprefix("\\_SB_."): int(fields(line)["status"]) for line in lines
                 if line.startswith("device path=\\_SB_.OWN")}
        if found != OWN:
            self.wrong(f"own devices: {found}")
        if not any(line.startswith("root way=run path=\\_SB_.OWN2 segment=0 buses=64-79") for line in lines):
            self.wrong("own root: not with the buses 64 to 79")

    def compare_own_off(self, lines):
        """What _PTS writes to the serial port by itself: hexadecimal, times in ms by the PM timer. It may take
        longer than it should, but not much."""
        said = [re.fullmatch(r" own state=0005 line=005A slept=(....) timer=(....) stalled=(....)", line)
                for line in lines if line.startswith(" own state=")]
        times = [int(time, 16) for match in said if match for time in match.groups()]
        print(f"{self.name:20}{self.accel:5}own: slept, timer, stalled: {times} ms, asked for: 200, 200, 50",
              flush=True)
        if len(times) != 3 or not (198 <= times[0] < 300 and abs(times[1] - times[0]) < 20
                                   and 49 <= times[2] < 150):
            self.wrong(f"own _PTS: {[line for line in lines if line.startswith(' own ')]}")

    def compare_off(self, lines):
        """Nobody outside knows the value, but the ways have to agree on it and on the place."""
        values = {line.split(maxsplit=2)[1]: line.split(maxsplit=2)[2] for line in lines
                  if line.startswith("off way=")}
        if len(values) != 4 or len(set(values.values())) != 1:
            self.wrong(f"the ways to off differ: {values}")

    def compare_names(self, lines, answer, way, beginning):
        """Devices that are not on PCI, by the names in AML. The old name of a root counts as the new one."""
        roots = {"PNP0A03": "root", "PNP0A08": "root"}
        there = collections.Counter(NAMES[device] for device in answer["devices"] if device in NAMES)
        devices = [fields(line) for line in lines if line.startswith(beginning)]
        named = collections.Counter(d["hid"] for d in devices if int(d.get("status", 1)) & 1)
        both = [collections.Counter() for _ in range(2)]
        for counter, result in (there, both[0]), (named, both[1]):
            for name, count in counter.items():
                if name in NAMES.values() or name in roots:
                    result[roots.get(name, name)] += count
        numbered = [[(name, i) for name, count in counter.items() for i in range(count)] for counter in both]
        nameless = sorted({device for device in answer["devices"] if device in NAMELESS})
        self.line(way, set(numbered[0]), numbered[1], f"not named: {', '.join(nameless)}")

    def compare_bases(self, lines, answer):
        there = truth_of_bases(answer)
        ways = collections.defaultdict(list)
        for line in lines:
            if line.startswith("base way="):
                b = fields(line)
                key = b["at"].removeprefix("0000:"), int(b["number"])
                address = int(b["address"], 16)
                if key in there and there[key][2] == -1:
                    address = -1
                ways[b["way"]].append((key, (b["kind"], int(b["size"], 16), address)))
        self.check_ways(ways, self.accesses)
        for way, found in ways.items():
            self.line(f"{way}-bases", set(there.items()), found)

    def run(self):
        cpu = f"{ACCEL[self.accel][0]}-x86_64-cpu"
        options = self.shape.options.replace("CPU,", f"{cpu},").split()
        with Machine(self.accel, self.shape.order, options, self.limit) as machine:
            try:
                machine.run()
            finally:
                log = HERE / "logs" / f"{self.name}-{self.accel}.log"
                log.parent.mkdir(exist_ok=True)
                log.write_text("\n".join(machine.lines) + "\n")
        lines = machine.lines
        for line in lines:
            if line.startswith(("remark ", "madt-wrong", "cpu-", "bases-not-put-back", "cpus no memory", "apic ",
                                "PANIC", "run-failed", " own wrong")) \
                    and not line.startswith("apic address=fee00000 x2="):
                self.wrong(line)
        self.compare(machine, lines)
        self.check_said()

    def compare(self, machine, lines):
        if machine.expected_end() != SUCCESS:
            found = [line for line in lines if line.startswith("off way=")]
            self.line("end", {machine.expected_end()}, [machine.end()], "; ".join(found))
            if "own" in self.shape.order.split(","):
                self.compare_own_off(lines)
            return
        if machine.end() != SUCCESS or len(machine.answers) != 2:
            self.wrong(f"QEMU ended with {machine.end()} after {len(machine.answers)} questions")
            return
        before, after = machine.answers
        order = self.shape.order.split(",")
        if "run" in order:
            self.compare_run(lines, before)
            self.compare_off(lines)
            if "own" in order:
                self.compare_own(lines)
        else:
            self.compare_cpus(lines, before)
        if "run" not in order and "cpus" not in order:
            self.compare_functions(lines, before["pci"])
            self.compare_bases(lines, before["pci"])
        self.compare_names(lines, before, "names", "named path=")
        if before["pci"] != after["pci"]:
            self.wrong("PCI is not as it was before the kernel looked")


def main():
    if sys.argv[1:2] == ["list"]:
        print("\n".join(name for name, shape in MACHINES.items()
                        if sys.argv[2:] == ["tcg"] or not TCG_ONLY & set(shape.order.split(","))))
        return
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("accel", choices=ACCEL)
    parser.add_argument("machine", choices=MACHINES)
    parser.add_argument("--limit", type=int, default=0, help="in seconds")
    arguments = parser.parse_args()
    comparison = Comparison(arguments.machine, arguments.accel, arguments.limit)
    try:
        comparison.run()
    except Failure as failure:
        comparison.wrong(str(failure))
    sys.exit(comparison.failed)


if __name__ == "__main__":
    main()
