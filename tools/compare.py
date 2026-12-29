#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Starts one of the machines below and compares what the kernel has found with what QEMU says is there.

Runs inside the toolchain container of first-light, see tools/compare.sh. One line for each way: machine,
accelerator, way, how many are there, found, missing, too much. "missing" is there and was not found, "too much"
was found and is not there. A line ends with "UNEXPECTED" and what it is about if the difference is another one
than the list below says. Exit status 1 if there is such a line, or if the kernel did not come to its end.
"""
import collections
import sys

from machine import ACCEL, SUCCESS, Failure, Machine

# CPUs and functions on PCI that the options ask for: known without asking anybody. `different` has the ways
# that are expected not to find exactly what is there: (missing, too much).
Shape = collections.namedtuple("Shape", "options cpus functions different", defaults=[{}])

BRIDGES = "ports-bridges", "memory-bridges"
BY_THE_RULE = *BRIDGES, "ports-rule", "memory-rule"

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
    # Function 0 with more functions, and numbers left out between them.
    "first-bus": Shape("-device virtio-rng-pci,bus=pcie.0,addr=4.0,multifunction=on "
                       "-device virtio-rng-pci,bus=pcie.0,addr=4.3 -device qemu-xhci,bus=pcie.0,addr=4.7 "
                       "-device e1000e,bus=pcie.0 -device pci-serial,bus=pcie.0", 1, 9),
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
    # An older machine, without registers of PCI in memory. Host bridge, ISA bridge, IDE, power.
    "old": Shape("-machine pc -smp 2", 2, 4),
    "old-second-root": Shape("-machine pc -device pxb,id=a,bus_nr=128,bus=pci.0 -device e1000,bus=a", 1, 7,
                             {way: (2, 0) for way in BRIDGES}),
}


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
    def __init__(self, name, accel):
        self.name, self.accel, self.shape, self.failed = name, accel, MACHINES[name], False

    def line(self, way, there, found, note=""):
        """`found` may have something twice."""
        missing, extra = there - set(found), collections.Counter(found)
        extra.subtract(there)
        extra = +extra
        numbers = len(missing), extra.total()
        text = f"{self.name:16}{self.accel:5}{way:18}{len(there):4}{len(found):6}{numbers[0]:8}{numbers[1]:9}"
        if numbers != self.shape.different.get(way, (0, 0)):
            self.failed = True
            note += f" UNEXPECTED missing {sorted(missing)} too much {sorted(extra)}"
        print(f"{text}  {note}".rstrip(), flush=True)

    def wrong(self, text):
        self.failed = True
        print(f"{self.name:16}{self.accel:5}UNEXPECTED {text}", flush=True)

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
                    different = {v for k, v in cpu.items() if k.startswith("leaf") or k == "register"}
                    if different != {cpu["id"]}:
                        self.wrong(f"numbers of one CPU differ: {line}")
        self.line("table-enabled", there, [n for n, state in table if state == "enabled"])
        self.line("table-all", there, [n for n, state in table], f"{len(answer['places'])} places")
        for way in "all", "each":
            took = [int(fields(line)["last_us"]) for line in lines if line.startswith(f"cpus way={way} ")]
            self.line(f"call-{way}", there, ways["self"] + ways[way], f"{max(took, default=0)} us")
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
        for way, said in time.items():
            self.line(way, there, found[way], f"{said['us']} us, {said['asked']} places")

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
        for way, found in ways.items():
            self.line(f"{way}-bases", set(there.items()), found)

    def run(self):
        cpu = f"{ACCEL[self.accel][0]}-x86_64-cpu"
        options = self.shape.options.replace("CPU,", f"{cpu},").split()
        with Machine(self.accel, "", options) as machine:
            machine.run()
        lines = machine.lines
        if machine.end() != SUCCESS or len(machine.answers) != 2:
            self.wrong(f"QEMU ended with {machine.end()} after {len(machine.answers)} questions")
            print("\n".join(lines[-20:]))
            return
        before, after = machine.answers
        self.compare_cpus(lines, before)
        self.compare_functions(lines, before["pci"])
        self.compare_bases(lines, before["pci"])
        if before["pci"] != after["pci"]:
            self.wrong("PCI is not as it was before the kernel looked")
        for line in lines:
            if line.startswith(("remark ", "cpu-", "bases-not-put-back", "cpus no memory", "apic ")) and \
                    not line.startswith("apic address=fee00000 x2="):
                self.wrong(line)


def main():
    if sys.argv[1:] == ["list"]:
        print("\n".join(MACHINES))
        return
    accel, name = sys.argv[1:]
    comparison = Comparison(name, accel)
    try:
        comparison.run()
    except Failure as failure:
        comparison.wrong(str(failure))
    sys.exit(comparison.failed)


if __name__ == "__main__":
    main()
