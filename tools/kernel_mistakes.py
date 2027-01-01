#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Puts single mistakes into copies of kernel/, starts them, and sees whether the comparison with QEMU notices.

Runs on the host: tools/kernel_mistakes.py [which]
Which ones: a part of a name, or numbers as in 3,10-20. Without it all of them.
tools/kernel_mistakes.py list: only looks whether each mistake still fits the code, and prints them.
With TCG only, never with KVM: these kernels have wrong page tables, send INIT to themselves and the like.
If other things start virtual machines too, BOOT_LOCK can name a file that is locked during each start.
Each mistake is tried on the machine "all" of tools/compare.py, or on the machines that stand with it, until one
of them notices. The result is a table that grows with each mistake: number, file, mistake, whether it was
noticed, and then the machine and what came out differently there, or the reason why nothing can.
Fails if a mistake without such a reason is not noticed, or if one with a reason is.
"""
import collections
import fcntl
import os
import pathlib
import re
import shutil
import signal
import subprocess
import sys
import time

ROOT = pathlib.Path(__file__).resolve().parent.parent
BELOW = ROOT / "build" / "kernel-mistakes"
THERE = ROOT / "uefi-elf-loader" / "build" / "hardware-discovery-mistakes"  # not where tools/compare.sh works
LIMIT = 40  # for one start, in seconds, the firmware included

PCI, APIC, CPUS, OTHERS = "kernel/pci.c", "kernel/apic.c", "kernel/cpus.c", "kernel/others.S"
PHYSICAL, POWER, REPORT, FIRMWARE = "kernel/physical.c", "kernel/power.c", "kernel/report.c", "kernel/firmware.c"
NAMES, MAIN, RUNNING = "kernel/names.c", "kernel/main.c", "kernel/running.c"


class Mistake:
    """`texts`: as it is, with the mistake, and so on in pairs. Each has to be there exactly once."""

    def __init__(self, file, name, *texts, on=("all",), no_effect=None):
        self.file, self.name, self.on, self.no_effect = file, name, on, no_effect
        self.pairs = list(zip(texts[::2], texts[1::2]))

    def put_in(self, text):
        for right, wrong in self.pairs:
            found = text.count(right)
            if found != 1:
                sys.exit(f"{self.file}: {self.name}: the text is there {found} times: {right!r}")
            text = text.replace(right, wrong)
        return text


MISTAKES = [
    # The two ways to the registers of PCI.
    Mistake(PCI, "ports: address not switched on", "1u << 31 | (uint32_t)place.bus", "(uint32_t)place.bus"),
    Mistake(PCI, "ports: bus one bit too low", "place.bus << 16", "place.bus << 15"),
    Mistake(PCI, "ports: device one bit too high", "place.slot << 11", "place.slot << 12"),
    Mistake(PCI, "ports: function left out", "(uint32_t)place.function << 8 | (offset & 0xfc)", "(offset & 0xfc)"),
    Mistake(PCI, "ports: address not written before writing",
            "    select(place, offset);\n    out32(0xcfc, value);", "    out32(0xcfc, value);"),
    Mistake(PCI, "memory: bus one bit too high", "(place.bus - r->first) << 20", "(place.bus - r->first) << 21"),
    Mistake(PCI, "memory: device one bit too low", "place.slot << 15", "place.slot << 14"),
    Mistake(PCI, "memory: function one bit too high", "place.function << 12", "place.function << 13"),
    Mistake(PCI, "memory: first bus not taken off", "(place.bus - r->first) << 20", "(place.bus) << 20",
            no_effect="the first bus is 0 on all of these machines"),
    Mistake(PCI, "memory: 128 buses mapped", "(last - first + 1) << 20", "(last - first + 1) << 19"),

    # Searching.
    Mistake(PCI, "search: nobody there not noticed",
            "    if ((id & 0xffff) == 0xffff)\n        return false;\n", ""),
    Mistake(PCI, "search: bit for more functions left in the header", "header & 0x7f", "header & 0xff"),
    Mistake(PCI, "search: more functions never", "header & 0x80;", "header & 0;"),
    Mistake(PCI, "search: more functions always", "header & 0x80;", "true;", on=("all", "first-bus"),
            no_effect="more places are asked, and nobody is there"),
    Mistake(PCI, "search: only 31 devices on a bus", "slot < 32", "slot < 31"),
    Mistake(PCI, "search: only 7 functions", "number < 8", "number < 7", on=("all", "first-bus")),
    Mistake(PCI, "search: last bus left out", "for (unsigned bus = 0; bus < 256; bus++) {", "for (unsigned bus = 0; bus < 255; bus++) {",
            no_effect="nothing is on bus 255 on any of these machines"),
    Mistake(PCI, "bridges: goes to the first bus of the bridge", "wanted[function.secondary]", "wanted[function.primary]"),
    Mistake(PCI, "bridges: goes to the last bus behind the bridge only",
            "wanted[function.secondary]", "wanted[function.subordinate]"),
    Mistake(PCI, "bridges: goes through the buses once only", "done[bus] = again = true;", "done[bus] = true;",
            no_effect="the firmware gives a bus behind a bridge a higher number than the bus before it"),
    Mistake(PCI, "class: with the revision", "access->read(place, CLASS) >> 8;", "access->read(place, CLASS);"),

    # Base addresses.
    Mistake(PCI, "bases: old value not written back",
            "            access->write(place, BASE_0 + 4 * i, old[i]);\n", "            ;\n"),
    Mistake(PCI, "bases: old value of the ROM not written back", "        access->write(place, rom_offset, old_rom);\n", "",
            no_effect="the firmware has asked the same and left the answer in the register"),
    Mistake(PCI, "bases: device goes on answering",
            "command & ~(COMMAND_IO | COMMAND_MEMORY)", "command",
            no_effect="nobody uses the addresses in between, and QEMU does not mind"),
    Mistake(PCI, "bases: device not switched on again", "    access->write(place, COMMAND, command);\n", ""),
    Mistake(PCI, "bases: six for a bridge", "function->header == 0 ? 6 : 2", "6"),
    Mistake(PCI, "bases: only one for a bridge", "function->header == 0 ? 6 : 2", "function->header == 0 ? 6 : 1",
            no_effect="no bridge of QEMU has a second one with 32 bits"),
    Mistake(PCI, "bases: ROM of a bridge at the place of the others", "function->header == 0 ? ROM : ROM_OF_BRIDGE", "ROM",
            no_effect="the bridges of QEMU have no ROM, and what they have at the other place stays 0"),
    Mistake(PCI, "bases: upper half of 64 bits not read", "base->address |= (uint64_t)old[i] << 32;", ""),
    Mistake(PCI, "bases: upper half counted as one of its own", "        i++;\n        base->kind = PCI_MEMORY_64;\n        base->address |= (uint64_t)old[i] << 32;",
            "        base->kind = PCI_MEMORY_64;\n        base->address |= (uint64_t)old[i + 1] << 32;"),
    Mistake(PCI, "bases: size of 64 bits without the upper half", "(uint64_t)answer[i + 1] << 32 |", "0 |"),
    Mistake(PCI, "bases: bits for the kind left in the size",
            "base->size = size_from(answer[i] & 0xfffffff0);", "base->size = size_from(answer[i]);", on=("all", "first-bus")),
    Mistake(PCI, "bases: the same with 64 bits", "| (answer[i] & 0xfffffff0);", "| answer[i];"),
    Mistake(PCI, "bases: size of ports with 32 bits", "size_from(answer[i] & 0xfffffffc) & 0xffff",
            "size_from(answer[i] & 0xfffffffc)", no_effect="the devices of QEMU keep all 32 bits of a port"),
    Mistake(PCI, "bases: ROM is switched on", "rom_offset, 0xfffff800);", "rom_offset, 0xffffffff);",
            no_effect="the device does not answer to memory at that moment"),
    Mistake(PCI, "bases: host bridge not left alone",
            "function->class_code >> 8 == CLASS_HOST_BRIDGE", "false && CLASS_HOST_BRIDGE",
            no_effect="the host bridges of QEMU have no base addresses"),

    # Calls to other CPUs.
    Mistake(APIC, "call: this CPU too", "3 << 18", "2 << 18"),
    Mistake(APIC, "call: number not in the upper byte", "write(COMMAND_HIGH, id << 24);", "write(COMMAND_HIGH, id);"),
    Mistake(APIC, "call: number written after the command",
            "    write(COMMAND_HIGH, id << 24);\n    write(COMMAND_LOW, command);",
            "    write(COMMAND_LOW, command);\n    write(COMMAND_HIGH, id << 24);"),
    Mistake(APIC, "call: number of 32 bits in the wrong half",
            "(uint64_t)id << 32 | command", "(uint64_t)command << 32 | id", on=("mixed",)),
    Mistake(APIC, "number: register read as 32 bits", "return read(ID) >> 24;", "return read(ID);"),
    Mistake(CPUS, "call: no INIT", "result.sent = send(all, id, APIC_INIT);", "result.sent = true;"),
    Mistake(CPUS, "call: first start left out",
            "result.sent = result.sent && send(all, id, begin_at_page);\n    clock_wait(200);", "clock_wait(200);",
            no_effect="one is enough for the CPUs of QEMU"),
    Mistake(CPUS, "call: no wait after INIT", "    clock_wait(wait_us);\n", "",
            no_effect="the CPUs of QEMU are ready at once"),
    Mistake(CPUS, "call: page wrong by one", "(uint32_t)(low / PAGE);", "(uint32_t)(low / PAGE + 1);"),
    Mistake(CPUS, "call: reports of the last call stay", "    atomic_store(&reported, 0);\n", ""),
    Mistake(CPUS, "call: tickets of the last call stay", "    atomic_store(&others_tickets, 0);\n", ""),
    Mistake(CPUS, "call: count of arrivals stays", "    atomic_store(&start->arrived, 0);\n", ""),
    Mistake(CPUS, "call: waits for one report only", "count >= expected ||", "count >= 1 ||"),
    Mistake(CPUS, "call: does not wait", "count >= expected ||", "true ||"),
    Mistake(CPUS, "call: a late one is not stopped", "        send(all, id, APIC_INIT);\n        clock_wait(CPUS_AFTER_INIT);\n",
            "", on=("late",)),
    Mistake(CPUS, "call: counts set to 0 after the wait only", "    clock_wait(wait_us);\n",
            "    clock_wait(wait_us);\n    atomic_store(&reported, 0);\n    atomic_store(&others_tickets, 0);\n"
            "    atomic_store(&start->arrived, 0);\n"),
    Mistake(REPORT, "each: also itself", "if (id == cpu_number(&self))\n", "if (id == UINT32_MAX)\n"),
    Mistake(REPORT, "each: places that are off left out", "if (id == cpu_number(&self))",
            "if (id == cpu_number(&self) || !madt->cpus[i].enabled)",
            no_effect="nobody comes from there"),

    Mistake(REPORT, "MADT: missing one not noticed", '        print("madt-wrong there is none\\n");\n', "",
            on=("no-madt",)),
    Mistake(REPORT, "MADT: without an enabled CPU not noticed", "    if (!enabled)\n", "    if (false)\n",
            on=("no-enabled",)),
    Mistake(REPORT, "MADT: without the CPU that asks not noticed", "    if (!is_listed(madt, own))\n",
            "    if (false)\n", on=("not-listed",)),

    # From the first instruction to C.
    Mistake(OTHERS, "start: caches stay off",
            "    mov eax, [ebx + start + start_cr0]\n    mov cr0, eax\n",
            "    mov eax, cr0\n    or eax, 0x80010000\n    mov cr0, eax\n"),
    Mistake(OTHERS, "start: no bit for no execute", "1 << 8 | 1 << 11", "1 << 8"),
    Mistake(OTHERS, "start: control register 4 of a new CPU",
            "mov eax, [ebx + start + start_cr4]", "mov eax, 1 << 5"),
    Mistake(OTHERS, "start: first tables stay", "    mov rax, [rbx + start + start_cr3]\n    mov cr3, rax\n", ""),
    Mistake(OTHERS, "start: all with the same ticket", "    lock xadd [rip + others_tickets], edi\n", "    xor edi, edi\n"),
    Mistake(OTHERS, "start: all with the same stack", "    shl rax, 12\n", "    xor eax, eax\n"),
    Mistake(OTHERS, "start: arrival not counted", "    lock inc dword ptr [start + start_arrived]\n", ""),
    Mistake(CPUS, "start: upper half not in the first tables", "for (int i = 256; i < 512; i++)", "for (int i = 256; i < 511; i++)"),
    Mistake(CPUS, "start: code of 64 bits marked as 32", "gdt[1] = 0x00af9b000000ffff;", "gdt[1] = 0x00cf9b000000ffff;"),
    Mistake(CPUS, "report: before the numbers are written",
            "    reports[ticket] = cpu_read_numbers();\n    states[ticket] = read_state();\n    atomic_fetch_add(&reported, 1);\n",
            "    atomic_fetch_add(&reported, 1);\n    clock_wait(20000);\n    reports[ticket] = cpu_read_numbers();\n"
            "    states[ticket] = read_state();\n"),

    # Memory.
    Mistake(PHYSICAL, "low memory: any kind", "r->kind == REGION_USABLE && start", "start",
            no_effect="the first pages of the map are usable on these machines"),
    Mistake(PHYSICAL, "low memory: page 0 too", "low_taken = PAGE;", "low_taken = 0;"),
    Mistake(PHYSICAL, "low memory: anywhere", "r->base + r->length < limit ?", "r->base + r->length < ~0ull ?",
            "if (r->kind == REGION_USABLE && start < end", "if (r->base >= limit && r->kind == REGION_USABLE && start < end"),
    Mistake(PHYSICAL, "devices: mapped with caches", "PRESENT | WRITABLE | WRITE_THROUGH | UNCACHED | NO_EXECUTE",
            "PRESENT | WRITABLE | NO_EXECUTE",
            no_effect="QEMU has no caches, and knows by itself what is a device"),
    Mistake(PHYSICAL, "devices: all on one address", "        window += step;\n", ""),
    Mistake(PHYSICAL, "devices: large pages wrong by one", "*entry = first | DEVICE | LARGE;",
            "*entry = (first + LARGE_PAGE) | DEVICE | LARGE;"),
    Mistake(PHYSICAL, "view: kind of the region not looked at", "if (!r || !is_mapped(r->kind))", "if (!r)",
            no_effect="the tables of these machines are all in memory that is mapped"),
    Mistake(FIRMWARE, "MCFG not used", "has_mcfg && i < mcfg.count", "false && i < mcfg.count"),

    # Names in AML.
    Mistake(NAMES, "roots: bus always 0", "pci_add_root(root->first_bus);", "pci_add_root(0);"),
    Mistake(NAMES, "names: bytes of the name not turned round", "__builtin_bswap32(number)", "number"),
    Mistake(NAMES, "names: devices below an If left out", "if (list[i].kind != AML_DEVICE ||",
            "if (list[i].kind != AML_DEVICE || list[i].conditional ||",
            no_effect="QEMU writes AML for the machine that it is, without an If around a device"),
    Mistake(MAIN, "names: too little room not said", "    if (!all_names)\n", "    if (false)\n", on=("few-names",)),
    Mistake(PCI, "roots: bus 0 always too", "wanted[0] = search != PCI_ROOTS;", "wanted[0] = true;", on=("all", "old-second-root"),
            no_effect="it is the bus of a root on all of these machines"),

    # Off and reset.
    Mistake(POWER, "off: another kind of sleep", "| (type_a & 7) << 10", "| (~type_a & 7) << 10", on=("off-names",)),
    Mistake(POWER, "off: without the bit that begins it", "write16(a, value_a | SLEEP);", "write16(a, value_a);",
            on=("off-names",)),
    Mistake(POWER, "off: in one write only", "    write16(a, value_a);\n    if", "    if", on=("off-names",),
            no_effect="QEMU takes the value and the bit in one write, too"),
    Mistake(POWER, "reset: 0 written", "write8(&fadt->reset, fadt->reset_value);", "write8(&fadt->reset, 0);",
            on=("reset",)),
    Mistake(POWER, "reset: register below 1 MiB not refused", "r->address < 0x100000", "false", on=("low-reset",)),
    Mistake(POWER, "reset: the same, and the memory map not asked", "r->address < 0x100000", "false",
            "physical_can_be_device(r->address, 2) ?", "true ?", on=("low-reset",)),
    Mistake(POWER, "reset: next port", "        out8((uint16_t)r->address, value);",
            "        out8((uint16_t)(r->address + 1), value);", on=("reset",)),

    Mistake(POWER, "off: the bit for ACPI asked although there is no port to turn it on",
            "    if (fadt->smi_command == 0)\n        return true;\n", "", on=("no-smi",)),

    # Running AML: its registers.
    Mistake(PCI, "single: device one bit too low", "address >> 15 & 31", "address >> 14 & 31", on=("run-all",)),
    Mistake(PCI, "single: bus left out", ".bus = (uint8_t)(address >> 20)", ".bus = 0", on=("run-all",)),
    Mistake(PCI, "single: ports without the lower two bits", "0xcfc + offset % 4", "0xcfc", on=("run-old",)),
    Mistake(PCI, "single: memory without the lower two bits", "(volatile uint8_t *)found + offset % 4",
            "(volatile uint8_t *)found", on=("run-all",)),
    Mistake(PCI, "single: ports always read with 8 bits", "in16(port) : in32(port);", "in8(port) : in8(port);",
            on=("run-old",)),
    Mistake(PCI, "single: memory written with 8 bits instead of 32", '"movl %%eax, %0"', '"movb %%al, %0"',
            on=("run-all",), no_effect="only the lowest byte is changed"),
    Mistake(PCI, "single: nothing written through ports", "        out8(port, (uint8_t)number);", "        ;",
            on=("run-old",)),
    Mistake(RUNNING, "registers: ports not written", "            out32(port, (uint32_t)value);", "            ;",
            on=("run-all",)),
    Mistake(RUNNING, "registers: 8 bits written to a port instead of 32", "out32(port, (uint32_t)value);",
            "out8(port, (uint8_t)value);", on=("run-all", "run-far-numbers")),
    Mistake(RUNNING, "registers: place in the page left out", "return pages[i].mapped + inside;",
            "return pages[i].mapped;", on=("run-all",)),
    Mistake(RUNNING, "registers: 16 bits read from memory instead of 32", ": bits == 32 ? *(volatile uint32_t *)at",
            ": bits == 32 ? *(volatile uint16_t *)at", on=("run-all",)),
    Mistake(RUNNING, "registers: ordinary memory not refused", "|| !physical_can_be_device(page, 4096)", "",
            on=("run-own",)),
    Mistake(RUNNING, "registers: below 1 MiB not refused", "address < 0x100000 || ", "", on=("run-own",)),
    Mistake(RUNNING, "registers: no waiting", "    clock_wait(microseconds);\n", "    (void)microseconds;\n",
            on=("off-own",)),
    Mistake(RUNNING, "registers: the timer runs ten times too slow", "clock_microseconds(read_tsc()) * 10",
            "clock_microseconds(read_tsc())", on=("off-own",)),

    # What is made of it.
    Mistake(RUNNING, "run: begun each time", "    if (started)\n        return usable;\n", "", on=("run-all",)),
    Mistake(RUNNING, "run: a start that ended early is used", "usable = end == AML_DONE;", "usable = true;",
            on=("run-few-values",)),
    Mistake(RUNNING, "run: a device without _STA is not there", '"_STA", 15)', '"_STA", 0)', on=("run-all",)),
    Mistake(RUNNING, "run: CPUs that are a Device left out", 'has_id(&ids, "ACPI0007")', "false",
            on=("run-all", "run-far-numbers")),
    Mistake(RUNNING, "run: CPUs that are a Processor left out", " || kind == AML_PROCESSOR", "",
            on=("run-all",)),
    Mistake(RUNNING, "run: _MAT one byte too far", "mat->bytes[i];", "mat->bytes[i + 1];", on=("run-all",)),
    Mistake(RUNNING, "run: _MAT with 8 bytes at most", "mat->length > sizeof bytes - HEAD", "mat->length > 8",
            on=("run-all", "run-far-numbers")),
    Mistake(RUNNING, "run: _HID left out", 'run_below(device, "_HID", &value)', "false", on=("run-all",)),
    Mistake(RUNNING, "run: _CID left out", '!run_below(device, "_CID", &value)', "true", on=("run-own",)),
    Mistake(RUNNING, "run: only the first _CID of a list", "i < value.number; i++", "i < 1; i++", on=("run-own",)),
    Mistake(RUNNING, "run: a device below one that is not there is asked", "status & (PRESENT | FUNCTIONING);", "true;",
            on=("run-own",)),
    Mistake(RUNNING, "run: a device below one with bit 3 only is not asked", "status & (PRESENT | FUNCTIONING);",
            "status & PRESENT;", on=("run-own",)),
    Mistake(RUNNING, "run: _CRS of a root left out", "if (root && has_resources)", "if (false)", on=("run-all",)),
    Mistake(RUNNING, "run: _BBN of a root left out", '(uint8_t)run_number(device, "_BBN", 0)', "0",
            on=("run-all", "run-old-second-root"), no_effect="_CRS names the first bus, too"),
    Mistake(MAIN, "run: _PTS left out", 'order_has("run") ? running_prepare_off() : nullptr', "nullptr",
            on=("off-own",)),
    Mistake(RUNNING, "run: _PTS with another state", "state = 5;", "state = 4;", on=("off-own",)),
    Mistake(MAIN, "run: off by the names instead", "running_find_off(&off)", "acpi_off_by_names(names_get(), &off)",
            on=("off-run",), no_effect="both ways find the same value"),
]


def build_all(chosen):
    """All copies in one container. The first one has no mistake; the objects of it are used by the others."""
    shutil.rmtree(BELOW, ignore_errors=True)
    first = BELOW / "0"
    for part in "kernel", "src":
        shutil.copytree(ROOT / part, first / part)
    # Without warnings: a mistake often leaves something unused.
    make = ("for d in \"$@\"; do make -s -j2 -C build/kernel-mistakes/$d/kernel WARNINGS='-std=c23 -w' || "
            "{ echo \"number $d\" >&2; exit 1; }; done")

    def build(numbers):
        done = subprocess.run([ROOT / "dev", "sh", "-c", make, "sh", *map(str, numbers)],
                              stdin=subprocess.DEVNULL, capture_output=True, text=True)
        if done.returncode:
            sys.exit(f"does not build: {done.stderr[-2000:]}")

    build([0])
    for number, mistake in chosen:
        shutil.copytree(first, BELOW / str(number))  # keeps the times, so only what differs is built again
        path = BELOW / str(number) / mistake.file
        path.write_text(mistake.put_in(path.read_text()))
    if chosen:
        build([number for number, _ in chosen])


def start(number, machine):
    """What tools/compare.py says that was not expected."""
    shutil.copy(BELOW / str(number) / "build" / "kernel" / "kernel.elf", THERE / "kernel.elf")
    command = ("cd build/hardware-discovery-mistakes && "
               "../../tools/mkimage.sh boot.img ../../zig-out/bin/BOOTX64.efi kernel.elf && "
               "exec timeout -k 5 \"$1\" python3 compare.py --limit \"$2\" tcg \"$3\"")
    with open(os.environ.get("BOOT_LOCK", os.devnull), "a") as lock:
        if "BOOT_LOCK" in os.environ:
            fcntl.flock(lock, fcntl.LOCK_EX)
        done = subprocess.run(["./dev", "sh", "-c", command, "sh", str(LIMIT + 30), str(LIMIT), machine],
                              cwd=ROOT / "uefi-elf-loader", stdin=subprocess.DEVNULL, capture_output=True, text=True)
    time.sleep(1)  # whoever waits for the lock gets it now
    unexpected = [line for line in done.stdout.splitlines() if "UNEXPECTED" in line]
    if not unexpected and done.returncode:
        sys.exit(f"{number}: {done.stderr[-2000:]}")
    said = []
    for line in unexpected:
        words = line.split()
        what = " ".join(words[3:]) if words[2] == "UNEXPECTED" else words[2]
        said.append(what[:100])
    log = THERE / "logs" / f"{machine}-tcg.log"
    return [line for line in log.read_text().splitlines() if line.startswith("PANIC")][:1] + said if said else []


def main():
    words = sys.argv[1:]
    if "kvm" in words:
        sys.exit("never with KVM: a kernel that is wrong on purpose runs with TCG only")
    if len(words) > 1:
        sys.exit("usage: tools/kernel_mistakes.py [which|list]")
    for mistake in MISTAKES:
        mistake.put_in((ROOT / mistake.file).read_text())
    if words == ["list"]:
        for number, mistake in enumerate(MISTAKES, 1):
            print(f"{number:3} {mistake.file}: {mistake.name}")
        return
    wanted = words[0] if words else ""
    if re.fullmatch(r"\d+(-\d+)?(,\d+(-\d+)?)*", wanted):
        ranges = [[int(n) for n in part.split("-")] for part in wanted.split(",")]
        chosen = [(n, m) for n, m in enumerate(MISTAKES, 1) if any(r[0] <= n <= r[-1] for r in ranges)]
    else:
        chosen = [(n, m) for n, m in enumerate(MISTAKES, 1) if wanted in f"{m.file}: {m.name}"]
    if not chosen:
        sys.exit("no mistake with this number or text")
    signal.signal(signal.SIGTERM, lambda *_: sys.exit("stopped"))  # otherwise the copies would stay
    began = time.monotonic()
    subprocess.run([ROOT / "tools" / "build.sh"], check=True, stdin=subprocess.DEVNULL)  # the loader
    build_all(chosen)
    THERE.mkdir(exist_ok=True)
    for name in "machine.py", "compare.py":
        shutil.copy(ROOT / "tools" / name, THERE)
    shutil.copy(BELOW.parent / "kernel" / "own.aml", THERE)
    print("| number | file | mistake | result | what differed, or why nothing can |\n|---|---|---|---|---|", flush=True)
    results = collections.Counter()
    try:
        for machine in dict.fromkeys(machine for _, m in chosen for machine in m.on):
            if said := start(0, machine):
                sys.exit(f"without a mistake, {machine}: {said}")
        for number, mistake in chosen:
            for machine in mistake.on:
                said = start(number, machine)
                if said:
                    break
            what = f"{machine}: {'; '.join(said[:3])}{f' and {len(said) - 3} more' if len(said) > 3 else ''}" \
                if said else ""
            result = ("NOTICED, BUT SHOULD NOT BE" if said else "without effect") if mistake.no_effect else \
                "noticed" if said else "NOT NOTICED"
            results[result] += 1
            print(f"| {number} | {mistake.file} | {mistake.name} | {result} | {what or mistake.no_effect or ''} |",
                  flush=True)
    finally:
        for folder in BELOW, THERE:
            shutil.rmtree(folder, ignore_errors=True)
    print(f"\n{len(chosen)} put in, TCG, {(time.monotonic() - began) / 60:.0f} minutes: "
          + ", ".join(f"{count} {result}" for result, count in results.items()))
    sys.exit(any(result[0].isupper() for result in results))


if __name__ == "__main__":
    main()
