# Plan

## Parts

- **Library**: reads tables and AML from bytes it is given. It touches no hardware and allocates nothing by itself. The same code runs in the kernel and as an ordinary program.
- **Kernel**: the loader and the machine of [uefi-elf-loader](https://github.com/DokaDev/uefi-elf-loader) as a submodule. It lets the library see the tables, asks the CPUs and PCI, wakes the other CPUs, switches the machine off.
- **Tools**: the same questions put to QEMU from outside, and to the reference implementation of ACPI (`iasl`, `acpiexec`) for the same tables.

## Ways to find the CPUs

| Way | What it needs |
|---|---|
| the table of the firmware (MADT) | the first ACPI table and the way from there |
| CPUID | nothing, but it describes how numbers are given out, not who is there |
| call all others at once and count who reports | the local interrupt controller, code below 1 MiB, a limit in time |
| call each one the table names | the table and the same |

## Ways to find the devices

| Way | What it needs |
|---|---|
| ask each function of each device on each of the 256 buses, through ports | nothing |
| the same through memory | the table MCFG |
| start at bus 0 and follow the bridges | a start for each root. Whether there is more than one is in AML |
| the names in AML | AML, read only |
| the names in AML and what their methods return (`_STA`, `_CRS`) | AML, run |

## Ways to switch off

| Way | What it needs |
|---|---|
| look for the bytes `_S5_` in the tables and take what follows | the table FADT, a guess about the bytes |
| read AML as far as names and constants | FADT, a reader |
| run AML | FADT, all of it |
| reset instead, by the register in FADT | FADT |

In the q35 machine of QEMU 10.0.13 the value for off is [0](https://github.com/qemu/qemu/blob/v10.0.13/hw/i386/acpi-build.c#L1693-L1699), and a write of 0 [switches it off](https://github.com/qemu/qemu/blob/v10.0.13/hw/acpi/core.c#L593-L596). A way that finds nothing and writes 0 would look right there. So the kernel prints the value and where it was found, and writes nothing if there is none. The ways are compared on tables with other values: those of real machines, and those of the microvm machine of QEMU, where it is [5](https://github.com/qemu/qemu/blob/v10.0.13/include/hw/acpi/generic_event_device.h#L87).

## Machines

All in QEMU: 1, 2 and 8 CPUs, with sockets, cores and threads in different numbers, with places for CPUs that are not there; devices directly on the first bus, behind bridges, behind a second root; without the table for PCI through memory.

What is there is known from the command line, and QEMU is asked from outside for the numbers of its CPUs and for its PCI devices. A way is right if it finds exactly these. What it finds too much or too little is counted.

## Broken tables

The tables of QEMU, changed on purpose:

- each byte in turn, each length, each address, each count. Once with the checksum left wrong and once with it made right again, because a single wrong byte is always noticed otherwise.
- cut off at every length
- entries of length 0, tables that name themselves or each other, two of a kind
- random changes from fixed seeds, and a program that looks for new paths through the code by itself

What comes out is sorted: the same as before, noticed, wrong and not noticed. Two things must never happen: a byte outside of the table is read, or there is no end. The library is built for this so that every access outside is reported.

Broken tables are read by an ordinary program. In the machine only a few of them are tried.

## Tables of real machines

- Data tables: checksums, lengths, versions, entries that break the rules, how often.
- AML: which of the ways to switch off finds the value, and is it the one that the reference implementation finds? For how many devices is it enough to read, for how many does a method have to run?

AML of other machines is run in the ordinary program only, with registers that are played. It would write to ports that mean something else in this machine.

The tables themselves are not copied into this repository. The commit of the collection and the list of machines are.

## Measured

In the machine, with KVM: each way to find the CPUs and the devices, reading all tables, running AML. Beside it: size of the code that each way needs.

## Mistakes on purpose

As in the repositories before: single mistakes are put into a copy of the code, one at a time, and it is noted which test notices them.
