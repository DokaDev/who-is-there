# who-is-there

Research notes: how a kernel finds out which CPUs and devices a machine has, and what happens if the tables of the firmware are wrong, x86_64.

Started 2026-12-29, not finished.

## Questions

- Which CPUs are there? The firmware lists them in a table, a CPU can say what it knows about itself and its neighbours, and all of them can be called to see who answers. Do the three agree? What about CPUs that are listed but switched off?
- Which devices are there? PCI devices can be asked. Others, a serial port or a power button, are only named by the firmware. What does one way find that the other does not?
- To ask every possible place on PCI, or to follow the bridges: does one of them miss something? What does each take, through ports and through memory?
- How is the machine switched off? The register is in a table, the value for it in a small program of the firmware (AML). Is it enough to look for its name among the bytes, or does the program have to be read, or run?
- How much of AML is needed to find the devices of a real machine?
- What if a table is wrong: its length, its checksum, an address that leads nowhere, an entry of length 0, a table that names itself? What does the kernel then take for true, and does it notice?
- What is wrong in the tables of real machines?

Not looked at: drivers for what is found, devices that come and go while the machine runs, USB, sleep other than off, batteries and temperatures, machines without UEFI.

## Known before the start

- From the notes of [first-light](https://github.com/DokaDev/first-light/blob/main/docs/boot-info.md): the loader hands over the physical address of the first ACPI table (RSDP), 0 if there is none. It may lie in a region that the direct map leaves out, so the kind of the region has to be looked at first. The registers of devices are not mapped, and only one CPU runs.
- From [half-written](https://github.com/DokaDev/half-written): the ports CF8 and CFC are enough to find an NVMe disk on the first bus.
- The sources of QEMU 10.0.13 have the [tables of its own machines](https://github.com/qemu/qemu/tree/v10.0.13/tests/data/acpi/x86/q35) as binary files, among them one with 260 CPUs and one with bridges behind bridges.
- There is a [collection of tables](https://github.com/linuxhw/ACPI) (CC-BY-4.0) of 785 real machines, mostly notebooks and desktops. For 662 of them the bytes of all tables are there, AML too. For the other 123 only the tables that hold data have bytes, and AML is there as source.

What is to be tried and how: [plan.md](docs/plan.md).

## From reading

Nine kernels, read from their source ([existing-kernels.md](docs/existing-kernels.md)):

- A table with a wrong checksum is used all the same by most of them, with a message or without a look at the checksum. Nearly all want the first one, the RSDP, to be right.
- A wrong length of an entry in the MADT: one checks the whole table before it uses anything, one goes back to a single CPU, one switches ACPI off. The others that look at it have already taken entries by then.
- A CPU that is in the table and does not answer: three go on without it after 1 to 10 s, one stops, five wait without limit.
- After INIT three do not wait, one of them only on newer CPUs. One waits 0.3 ms, the others 10 to 20 ms.
- None of those that look for PCI devices asks all 256 buses in the normal case. They start at the host bridges that AML names, at the first bus that the MCFG names, or at fixed places.
- To switch off, five of them write the value first and the bit that starts it in a second write. The reason stands in the two libraries that four of them use: some hardware or firmware does not take both at once.

## From trying

Machines of QEMU with different CPUs and devices, with KVM. What the kernel finds is compared with what QEMU says from outside ([list](tools/compare.py)).

CPUs, 1 to 8 of them, in some machines with gaps between their numbers:

- The entries of the MADT with the flag "enabled": exactly the CPUs that are there.
- All entries of the MADT: too many as soon as the machine has places for CPUs that are not there. With 3 CPUs in 8 places it is 5 too many. In the tables of QEMU, version 3 of the MADT, these entries are neither "enabled" nor "online capable".
- `CPUID` says how many a socket can have, not how many are there, and nothing about other sockets. With 3 CPUs in 8 places it says 4, with 6 CPUs in two sockets 3. With it a number can be taken apart into socket, core and thread, and that is right on all 17 machines.
- To start all others with one message, without any table: exactly the CPUs that are there. The last one had reported 10.3 to 11.4 ms after the first message, 10 ms of it are the wait that belongs to the start.
- To start each number of the table by itself: the same. An empty place does not answer, so each one costs the whole limit in time.
- Numbers from 255 on, tried with 0, 254, 255 and 299 in a machine with 300 places: the same results. The firmware had already switched the interrupt controller of the first CPU to numbers of 32 bits. If only the first CPU is switched and the others are not, they are still reached, tried with 6 CPUs.
- A CPU that answers after the limit answers into the next call, and is taken for another one there. So whoever is missing at the end of a call is stopped again with INIT. Tried without KVM with 3 CPUs that come 50 ms too late: none is counted for another number.
- Counts have to be cleared before INIT, not between INIT and the start. In QEMU without KVM the second start message of a call can stay over for a CPU that already runs, and the next INIT lets it begin at once. With the counts cleared too late this CPU was lost, once in 3 to 20 calls. To call each CPU once or twice had not shown it, to call one a hundred times in a row does.
- A MADT that cannot be right, tried with 2 CPUs and without KVM: none at all, no CPU enabled, the CPU that asks not in it. The kernel notices all three, as it runs on a CPU itself, and the message to all others still finds everybody.

PCI, 4 to 16 functions:

| way | asked | misses |
|---|---|---|
| all buses, all places | 65536 | nothing |
| all buses, functions 1 to 7 only if function 0 says so | 8199 to 8213 | a function without a function 0 |
| from bus 0 along the bridges | 39 to 263 | the same, and all that is behind a second root |
| from every root that AML names, along the bridges | 39 to 263 | a function without a function 0 |

- QEMU allows a device that has a function 2 and no function 0. Only the first way finds it, the others take function 0 for the sign that a device is there.
- For the roots it is enough here to read the names in AML, nothing is run: a device that calls itself PNP0A03 or PNP0A08, and its first bus. On real machines it is not: for 912 of 960 roots something has to be run ([real-tables.md](docs/real-tables.md)).
- Ids, classes, addresses and sizes are the same as QEMU says, and the same through ports and through memory.

Devices that are not on PCI: serial ports, clock, keyboard, mouse, HPET, the firmware interface of QEMU and the roots of PCI are named in AML. Those of them that QEMU has in its own tree of devices are all found, 7 to 9 in each machine, and none too many. AML names more, for example the interrupt links, which have no counterpart in that tree and are not compared. Not named there: interrupt controllers, timer, DMA controller, speaker, keyboard controller and a few that only QEMU has. The interrupt controllers are in the MADT. Whether a named device is really there is the answer of a method, `_STA`. If the list for the names is too small, what was cut off looks as if it were not there: with room for 100 names the first PCI root had 255 for its last bus in place of 127. On 662 real machines reading is enough for 45,766 of the 51,483 devices that say what they are, and for 8,403 of the 41,355 that say whether they are there. To know both, something has to be run for 43,323 of all 121,665 devices.

AML run by the kernel. What it finds is the same as QEMU says, on 7 machines of both kinds with KVM and TCG, and without KVM on one more that has no MADT:

- CPUs: `_STA` of each place says whether one is there, 4 of 300 in the largest machine. This works without the MADT, too.
- Roots of PCI with their buses, from `_CRS`.
- Devices: none more than by reading, and `_STA` takes none away. This says something about the tables of QEMU, not about real ones: there `_STA` has to be run for 32,952 of 41,355 devices.
- What the code of the firmware does to the machine: 11 to 318 reads and 2 to 301 writes in one run of everything, the most with 300 places for CPUs. Memory and PCI are only read. No waiting.
- It takes up to 2,424 bytes of stack and 181 KB of room for values. The AML of the 662 real machines, run by an ordinary program: up to 26,864 bytes of stack, and 1 MiB of room, with 16 bytes for each name besides, is enough for 658 of them.
- With too little room, for names or for values, nothing can be run. The kernel says so and goes on with what can be read.

The tables of QEMU for these machines have no `_PTS`, no waiting, and apart from places for CPUs no device that is not there. For these QEMU gets one more table, written by hand ([own.asl](tools/own.asl)), which writes to the serial port by itself. Without KVM:

- `_PTS` is called with 5 before the machine goes off.
- `Sleep` of 200 ms takes 201 to 202 ms and 50 ms of `Stall` 52 to 54 ms, by a clock that the kernel does not wait with. Six starts.
- What lies below a device that is not there must not be asked, whatever it says about itself. The kernel did ask at first, and nothing in QEMU's tables showed it. If only bit 3 of `_STA` is set, the device is not there, but what is below it can be.
- The buses of a root are known only after `_CRS` has put them together, and are found.
- To read ordinary memory, or memory below 1 MiB, is refused. That call ends, the rest goes on.

If the FADT names no port for turning ACPI on, the reference implementation takes it for on and does not read the bit that says so. The kernel here does the same: 1 of 786 real tables is like that. Tried without KVM, with ACPI turned off before and the port taken out of the table: the machine still switches off.

Reset through the register and the value that the FADT names: works on q35, with KVM and TCG. The FADT of the older machine (pc) says that there is no such register, and the kernel stops there with a message. The event that QEMU sends is not enough to show it: an exception without a handler, a triple fault, ends in the same event.

Off, with the registers of the FADT and the value of `_S5_`, found by any of the four ways: works on both kinds of machine, with KVM and TCG. The value is 0 on all of them. With 7 in its place q35 stays on, tried without KVM, and so it does with 0 for the reset.

The value was looked for in the tables of 662 real machines, too ([real-tables.md](docs/real-tables.md)). To look for the name in all tables gives the value that the reference implementation evaluates on all of them. Only in the DSDT, it is missing on 3. Seven different pairs of values occur, so a kernel cannot carry a fixed one. To read the names, or to run the AML first, finds all 662, too.

If the AML cannot be run, the kernel here has no value in that way and stays on. That is on purpose, so that each way shows by itself what it finds. A kernel for daily use would go on with the names or the bytes then.

Mistakes put into the kernel on purpose ([mistakes.md](docs/mistakes.md)): of 120 the comparison with QEMU notices 97, the other 23 change nothing that could be seen there. Of 228 in the library its tests notice 227, and the last one changes nothing.

Broken tables, 225,256 cases, every one compared with what was read before the change ([broken-tables.md](docs/broken-tables.md)):

- No case led to an access outside of a table or to a loop without an end.
- With the checksum left wrong, other values without a remark came out in 16 of 112,680 cases, all of them changes of several bytes whose sum is right by chance.
- With the checksum made right again it is 17,412 of 107,847. Mostly numbers and addresses that are as good as any other: the table alone cannot show that they are wrong.
- An entry that is missing was not noticed in any of 321 cases.
- AML with one byte changed, 1.9 million cases: every one comes to an end, in 2,397 the start ends early for lack of room, and 294 give another value for off. None touches memory outside of a table or of the room for values.

Tables of 785 real machines ([real-tables.md](docs/real-tables.md)):

- 3,170 data tables, 31,463 lines of values: the same as `iasl` reads.
- 408 machines have more entries for CPUs than CPUs that are enabled, on 241 the numbers do not go from 0 up without a gap. To count entries, or to take the numbers from 0 up, would be wrong there.
- 27 of 19,270 checksums are wrong, none in a table on CPUs, PCI or switching off.
- 3 machines say that their reset register, a port, is in memory. Two of the kernels above write into ordinary memory then, three write nothing.
- AML of 662 of them, run by the library with made-up registers and compared with the reference implementation: 885,841 answers and values are the same. What is not has a cause in the tables, in the reference implementation or in the way of comparing, but for one thing: 129 `_STA` on 12 machines need a pin or a register behind a serial bus, which is not built.

## Measurements

A machine of QEMU with 4 CPUs and 4 functions on PCI, on one AMD CPU with KVM. The first time in a start, median of 10 starts, of 40 for whatever runs AML. All times, also without KVM, and the code each way needs: [times.md](docs/times.md).

| What | Time |
|---|---|
| tables found and read | 10 us |
| all names in AML read, nothing run | 22 us |
| AML started | 0.15 ms |
| all 38 devices asked, by running AML | 0.46 ms |
| value for off, by each of the four ways; two of them need the names or the start of AML before | 1.5 to 6 us |
| 3 CPUs started with one message, after the wait of 10 ms | 0.31 ms |
| the same one after the other, without the waits | 0.94 ms |
| PCI along the bridges, through ports and through memory | 1.1 ms, 0.67 ms |
| PCI, all buses, functions 1 to 7 only if function 0 says so | 0.19 s, 0.12 s |
| PCI, all places | 1.5 s, 0.92 s |

- Most of the time goes into the wait after INIT and into PCI. Tables and AML together take less than 1 ms on this machine, which has 265 names. Half of the 662 real ones have more than 3,300.
- The code for the value for off: 0.3 KB to look for its letters, 10 KB to read the names, 40 KB to run AML.
- The times of PCI say nothing about hardware: without KVM the same search takes 12 us in place of 1.1 ms. Most of it is probably the way out of the virtual machine and back, which was not counted.

## Open

- All of this without a virtual machine. The AML of real machines was run with made-up registers only.
- Some of the mistakes that change nothing here could matter on hardware, like a start without the wait after INIT. That was not tried.
- Pins, registers behind a serial bus and the embedded controller are not built. AML that writes to memory did not occur in the machines here.
- More than one segment of PCI. No machine here has one.
- Whether wrong values could be noticed by comparing the tables with each other. One table alone cannot show them.
- The tables were read by the rules of the reference implementation and of open kernels. The text of ACPI 6.6 was not compared.
- Why the median of a way differs from one start of the machine to the next: 10 to 14 us for the names, 1.2 to 1.6 s for all places of PCI.

## To repeat

Needs podman, for the machine also `/dev/kvm`.

```sh
git submodule update --init
make check                 # library and its tests, build of the kernel
make boot                  # the kernel in QEMU
tools/boot.sh tcg          # the same without KVM
make fuzz                  # random input for the library, three minutes
make compare               # the machines, compared with what QEMU says, some minutes
make mistakes              # mistakes put into the kernel one at a time, without KVM, about 25 minutes
make library-mistakes      # the same for the library and its tests, about 20 minutes
make times                 # how long each way takes, three to four minutes
make sizes                 # how much code each way needs
```

GPL-2.0-or-later.
