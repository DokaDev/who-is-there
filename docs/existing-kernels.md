# Existing kernels: how they find CPUs and PCI devices and how they switch off

What nine kernels for ordinary PCs do with the tables of the firmware, read from their source on 2026-12-29. Nothing here was tried on a machine. "Conclusion:" marks what is not said by a source.

| System | Commit | Date | Read |
|---|---|---|---|
| Linux | [a79543c10b20](https://github.com/torvalds/linux/tree/a79543c10b2022bbe6bc557a4c2f945f3b959e9e) | 2026-12-24 | `arch/x86`, `drivers/acpi`, `drivers/pci`, `lib/fw_table.c` |
| FreeBSD | [b91a84b5506a](https://github.com/freebsd/freebsd-src/tree/b91a84b5506af94195531bb224fcda2ac6256111) | 2026-12-27 | `sys/x86`, `sys/amd64`, `sys/dev/acpica`, `sys/dev/pci` |
| OpenBSD | [fb7ad86858c0](https://github.com/openbsd/src/tree/fb7ad86858c07456662aff94fde8bc37b207f176) | 2026-12-28 | `sys/arch/amd64`, `sys/dev/acpi`, `sys/dev/pci` |
| Zircon (Fuchsia) | [1a792a2d313b](https://fuchsia.googlesource.com/fuchsia/+/1a792a2d313b8f13b247b5bb2229d4d5db89ef9f) | 2026-12-28 | the kernel for x86, its table reader, the board and PCI drivers |
| Redox | kernel [6875d39e34c1](https://gitlab.redox-os.org/redox-os/kernel/-/tree/6875d39e34c18c9be0730c878116767d1e573ba7), base [9397a4ee3621](https://gitlab.redox-os.org/redox-os/base/-/tree/9397a4ee36214db63bc258c5f7da650d6cc118f8) | 2026-12-28 | the kernel for x86; the programs `acpid` and `pcid` |
| Managarm | [02e507e9a587](https://github.com/managarm/managarm/tree/02e507e9a587596f13ea18a248f043ce901ad1fb) | 2026-12-29 | loader, kernel, the program `sif` |
| uACPI, as used by Managarm | [e05715b2e6a3](https://github.com/uACPI/uACPI/tree/e05715b2e6a3ae913aecdb86f4fd2dba30304e45) | - | tables and sleep states |
| SerenityOS | [6a3a84a2a3e2](https://github.com/SerenityOS/serenity/tree/6a3a84a2a3e28f4b0f8f1a78a4b0de9fadeddb01) | 2026-12-27 | `Kernel/Firmware`, `Kernel/Arch/x86_64`, `Kernel/Bus/PCI` |
| seL4 | [8ba0f98b6fd2](https://github.com/seL4/seL4/tree/8ba0f98b6fd20a74b8eae9cf8ce9eee3d91c291d) | 2026-12-24 | `src/plat/pc99`, `src/arch/x86` |
| xv6 for x86 | [eeb7b415dbcb](https://github.com/mit-pdos/xv6-public/tree/eeb7b415dbcb12cc362d0783e41c3d1f44066b17) | 2020-08-10 | all of it |

Left out: Windows and macOS (no source for this part), NetBSD, DragonFly, illumos and Haiku (not read). Suspend, hot plugging, interrupt routing and other processors than x86 were not looked at. Where a cell says "not found", the files above were searched and nothing was there.

## Summary

### Tables

| System | Checksum of the RSDP | XSDT or RSDT | Wrong checksum of another table | AML |
|---|---|---|---|---|
| Linux | must be right when it is searched for in low memory | XSDT from revision 2 on, if its address is not 0 | a warning, the table is used | ACPICA |
| FreeBSD | must be right | the same | the table is used; the kernel's own reader gives a message only with verbose output | ACPICA |
| OpenBSD | must be right | XSDT at revision 2, if its address is not 0 | a message, the table is used | its own |
| Zircon | must be right | XSDT, and the RSDT if the XSDT is not valid | in the kernel the table is passed over, the next one with the same name is taken | ACPICA, outside the kernel |
| Redox | must be right | XSDT from revision 2 on | kernel: not looked at; `acpid`: ends | a library, outside the kernel |
| Managarm | not looked at by uACPI | XSDT from revision 2 on, if its address is not 0 | a warning, the table is used | uACPI, outside the kernel |
| SerenityOS | must be right when it is searched for | XSDT from revision 2 on, if its address is not 0 | XSDT and RSDT: a message; others: not looked at | its own, off unless asked for |
| seL4 | must be right, otherwise no start | only the RSDT, its checksum must be right | not looked at | none |
| xv6 | - (MP table: must be right, otherwise no start) | - | - | none |

### CPUs

| System | Which entries of the MADT | Order of waking | INIT and SIPI | Wait for a CPU, and then |
|---|---|---|---|---|
| Linux | types 0 and 9; enabled, or online capable from FADT 6.3 on; in a virtual machine with an older FADT also those that are not enabled | the first thread of each core, then the others; within these INIT and SIPI go out to one after the other without a wait for the answer | INIT, 0 or 10 ms, de-assert, two SIPIs | 10 s, then without it |
| FreeBSD | types 0 and 9, enabled | one by one | INIT, de-assert, 10 ms, SIPI, 200 µs, SIPI, 200 µs | 5 s, then panic |
| OpenBSD | types 0 and 9, enabled | one by one | INIT, 10 ms, de-assert, 10 ms, SIPI, 200 µs, SIPI, 200 µs | 1 s, then without it |
| Zircon | type 0, enabled | INIT to each, then SIPI to each | INIT, 10 ms, SIPI, 1 ms, second SIPI only if a CPU is missing | 1 s, then without it; INIT to it once more |
| Redox | type 0, enabled | one by one | INIT, SIPI, no pause | no limit |
| Managarm | types 0 and 9, enabled | one by one | INIT, 10 ms, de-assert, 200 µs, SIPI, 200 µs, SIPI, 200 µs | no limit |
| SerenityOS | types 0 and 9, enabled, only their number | all with one message | INIT, 10 ms, SIPI, 200 µs, SIPI, 200 µs | no limit |
| seL4 | types 0 and 9, flags exactly 1 | one by one | INIT, de-assert, SIPI, no pause | no limit |
| xv6 | - (MP table: every processor entry, up to the number it is built for) | one by one | INIT, 200 µs, de-assert, 100 µs, SIPI, 200 µs, SIPI, 200 µs | no limit |

### MADT that is wrong

| System | What is done |
|---|---|
| Linux | an entry of length 0, too short for its type or beyond the end: ACPI is switched off. No entry for a CPU: an error, but ACPI stays on |
| FreeBSD | the walk ends at an entry shorter than 2 bytes. CPUs with a number that is too high are left out |
| OpenBSD | the whole table is checked first. One entry with a wrong length, and the table is not used; one CPU |
| Zircon | an entry with a wrong length: one CPU |
| Redox | an entry with another length than expected is left out, one that goes beyond the end ends the walk |
| Managarm | no CPU, or another number of them than in the loader: panic |
| SerenityOS | not found |
| seL4 | an entry that is too short is left out. No CPU: no start |
| xv6 | - (an MP table that does not fit: panic) |

### PCI

| System | Access | Starts at | Buses | Functions 1 to 7 |
|---|---|---|---|---|
| Linux | memory window if it is reserved in AML or in the memory map of UEFI, otherwise ports | host bridges in AML; without ACPI bus 0 | along bridges; without ACPI also all others up to the last known one | only with function 0 and bit 7, except in some virtual machines |
| FreeBSD | memory window; ports for buses outside of it | host bridges in AML | along bridges | only with function 0 and bit 7 |
| OpenBSD | ports for registers below 100h, memory window above | host bridges in AML, otherwise bus 0 | along bridges | only with function 0 and bit 7, with a list of exceptions |
| Zircon | memory window, otherwise ports | host bridges in AML | along bridges | bit 7 (see below) |
| Redox | memory window, ports for buses outside of it | buses 0 and 80h | along bridges | only with function 0 and bit 7 |
| Managarm | memory window, otherwise ports | host bridges in AML | along bridges, then those without a number | only with function 0 and bit 7 |
| SerenityOS | memory window, otherwise ports | first bus of each entry of the MCFG | along bridges, then buses after the functions of device 0 | only with function 0 and bit 7 |
| seL4, xv6 | none | - | - | - |

None of those with PCI asks all 256 buses in the normal case.

### Size of a base address

| System | Decoding during the question |
|---|---|
| Linux | memory and I/O off, except for devices that are marked |
| FreeBSD | off for the kind that is asked for |
| OpenBSD, Zircon, Managarm | memory and I/O off |
| SerenityOS | left as it is |
| Redox | done by a library, not read |

### Switching off

| System | `_PTS` | Registers | When the machine is still there |
|---|---|---|---|
| Linux | yes | `SLP_TYP`, then the same with `SLP_EN` | waits 10 s, writes once more |
| FreeBSD | yes | through ACPICA, so the same as Linux | a message after 1 s |
| OpenBSD | yes | `SLP_TYP`, then the same with `SLP_EN` | writes again and again without a limit; panic only if the machine reports that it has woken |
| Zircon | yes | through ACPICA, so the same as Linux | not looked up |
| Redox | no | one write to PM1a | ports of virtual machines, then halt |
| Managarm | yes | `SLP_TYP`, then the same with `SLP_EN` | waits 10 s, writes once more |
| SerenityOS | no | one write to PM1a, one to PM1b | with AML halted; without AML ports of virtual machines, then halted |
| seL4, xv6 | - | not found | - |

ACPICA was read in the copy of Linux.

### Restart

The FADT can name a register for it. 3 of the 785 machines in [real-tables.md](real-tables.md) name the port CF9h there as an address in memory, with 0 for the width, and 2 of them set the flag that allows its use. In none of the files read is such an address corrected.

| System | Uses the register | What it does with that one | After that |
|---|---|---|---|
| Linux | [from version 2 on, with the flag](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/drivers/acpi/reboot.c#L44-L71) | a register in memory is written in pieces until its width is reached; with width 0 [nothing is written](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/drivers/acpi/acpica/hwregs.c#L309-L358) | [15 ms](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/drivers/acpi/reboot.c#L73-L81), then [other ways](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/arch/x86/kernel/reboot.c#L605-L667): keyboard controller, the register once more, keyboard controller, EFI, BIOS, port CF9h if it is known to be safe, triple fault |
| FreeBSD | [with the flag, address not 0](https://github.com/freebsd/freebsd-src/blob/b91a84b5506af94195531bb224fcda2ac6256111/sys/contrib/dev/acpica/components/hardware/hwxface.c#L187-L218) | [the same](https://github.com/freebsd/freebsd-src/blob/b91a84b5506af94195531bb224fcda2ac6256111/sys/contrib/dev/acpica/components/hardware/hwregs.c#L489-L535) (ACPICA) | [1 s, message](https://github.com/freebsd/freebsd-src/blob/b91a84b5506af94195531bb224fcda2ac6256111/sys/dev/acpica/acpi.c#L2773-L2781), then [keyboard controller, port CF9h, port 92h, triple fault](https://github.com/freebsd/freebsd-src/blob/b91a84b5506af94195531bb224fcda2ac6256111/sys/x86/x86/cpu_machdep.c#L499-L545) |
| OpenBSD | [from version 2 on, with the flag, address not 0](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/dev/acpi/acpi.c#L2077-L2083) | [width 0 counts as one byte](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/dev/acpi/acpi.c#L2085-L2099), it is [written into memory](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/dev/acpi/acpi.c#L250-L293) | 100 ms, then [keyboard controller, port CF9h, a fault with an empty IDT](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/arch/amd64/amd64/machdep.c#L1913-L1951) |
| Managarm | [with the flag, address not 0](https://github.com/uACPI/uACPI/blob/e05715b2e6a3ae913aecdb86f4fd2dba30304e45/source/sleep.c#L545-L575) | [nothing is written](https://github.com/uACPI/uACPI/blob/e05715b2e6a3ae913aecdb86f4fd2dba30304e45/source/io.c#L799-L833) (uACPI) | [keyboard controller](https://github.com/managarm/managarm/blob/02e507e9a587596f13ea18a248f043ce901ad1fb/sif/src/acpi/pm.rs#L64-L74) |
| SerenityOS | [from version 2 on, with the flag](https://github.com/SerenityOS/serenity/blob/6a3a84a2a3e28f4b0f8f1a78a4b0de9fadeddb01/Kernel/Firmware/ACPI/Parser.cpp#L210-L218) | [width 0 counts as 8 bits](https://github.com/SerenityOS/serenity/blob/6a3a84a2a3e28f4b0f8f1a78a4b0de9fadeddb01/Kernel/Firmware/ACPI/GenericAddress.cpp#L38-L48), one byte is [written into memory](https://github.com/SerenityOS/serenity/blob/6a3a84a2a3e28f4b0f8f1a78a4b0de9fadeddb01/Kernel/Firmware/ACPI/GenericAddress.cpp#L135-L141) | nothing, [the CPUs are halted](https://github.com/SerenityOS/serenity/blob/6a3a84a2a3e28f4b0f8f1a78a4b0de9fadeddb01/Kernel/Firmware/ACPI/Parser.cpp#L243-L250) |
| Zircon, Redox | not found | - | ways of their own, see below |
| seL4, xv6 | not found | - | - |

If the register is a port, the width does not count: [ACPICA](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/drivers/acpi/acpica/hwxface.c#L48-L62) and [uACPI](https://github.com/uACPI/uACPI/blob/e05715b2e6a3ae913aecdb86f4fd2dba30304e45/source/sleep.c#L562-L572) write 8 bits.

### FADT shorter than its version

32 FADTs of the same collection: 24 of version 5 with 244 bytes, 7 of version 6 with 268, one of version 4 with 132 on a machine that has a complete one too.

| System | What is done |
|---|---|
| Linux, FreeBSD, Zircon | ACPICA fills its own copy with 0 and [copies as many bytes as there are](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/drivers/acpi/acpica/tbfadt.c#L366-L373), so what is missing is 0. "Only the length can be trusted": up to 132 bytes [four fields that were reserved are set to 0](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/drivers/acpi/acpica/tbfadt.c#L444-L460). No message was found for a table that is too short. The version stays as it is |
| Managarm | uACPI [copies as many bytes as there are](https://github.com/uACPI/uACPI/blob/e05715b2e6a3ae913aecdb86f4fd2dba30304e45/source/tables.c#L1364-L1386) and [sets the version that fits the length](https://github.com/uACPI/uACPI/blob/e05715b2e6a3ae913aecdb86f4fd2dba30304e45/source/tables.c#L1197-L1231), with a warning: 3 for 244 bytes, 5 for 268, 2 for 132 |
| OpenBSD | the copy is [as long as the table](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/dev/acpi/acpi.c#L1450-L1455), which fields are read is decided by [the version](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/dev/acpi/acpi.c#L1175-L1184). The registers for sleep are read only [from version 5 on with the flag for reduced hardware](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/dev/acpi/acpi.c#L1134-L1140). |
| SerenityOS | the length is asked before [the sleep control register](https://github.com/SerenityOS/serenity/blob/6a3a84a2a3e28f4b0f8f1a78a4b0de9fadeddb01/Kernel/Firmware/ACPI/Parser.cpp#L262-L265) and [the 64-bit addresses of PM1](https://github.com/SerenityOS/serenity/blob/6a3a84a2a3e28f4b0f8f1a78a4b0de9fadeddb01/Kernel/Firmware/ACPI/Parser.cpp#L327-L355) are used. For the reset register the version is asked |
| Redox | `acpid` takes the bytes from 116 to 243 [only if all of them are there](https://gitlab.redox-os.org/redox-os/base/-/blob/9397a4ee36214db63bc258c5f7da650d6cc118f8/drivers/acpid/src/acpi.rs#L735-747). Later fields are not known to it |
| seL4 | reads [only the flags](https://github.com/seL4/seL4/blob/8ba0f98b6fd20a74b8eae9cf8ce9eee3d91c291d/src/plat/pc99/machine/acpi.c#L427-L460) |
| xv6 | does not read the FADT |

### What was broken, and what is done

Only where the source says what was wrong.

| What | Done | Where |
|---|---|---|
| all host bridges have `_BBN` 0 | the number is read from the chipset; the range in `_CRS` wins | [FreeBSD](https://github.com/freebsd/freebsd-src/blob/b91a84b5506af94195531bb224fcda2ac6256111/sys/dev/acpica/acpi_pcib_acpi.c#L353-L358) |
| the same on one board | PCI without ACPI on that board | [Linux](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/arch/x86/kernel/acpi/boot.c#L1477-L1490) |
| XSDT with wrong content on one board | RSDT on that board | [Linux](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/arch/x86/kernel/acpi/boot.c#L1499-L1511) |
| MADT that cannot be read on two models | ACPI off | [Linux](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/arch/x86/kernel/acpi/boot.c#L1316-L1322) |
| MADT with the first CPU not in the first place | the order is remarked; the real first CPU is left out only if the kernel runs on another one, as after a crash | [Linux](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/arch/x86/kernel/cpu/topology.c#L126-L202) |
| MADT at an address that is not aligned | fields are read in a way that does not need it | [Managarm](https://github.com/managarm/managarm/blob/02e507e9a587596f13ea18a248f043ce901ad1fb/kernel/thor/system/acpi/madt.cpp#L25-L26) |
| CPUs do not start in x2APIC mode on some notebooks | x2APIC off for three makers with one model of CPU | [FreeBSD](https://github.com/freebsd/freebsd-src/blob/b91a84b5506af94195531bb224fcda2ac6256111/sys/x86/acpica/madt.c#L165-L187) |
| disabled entries in a virtual machine are places for CPUs added later | counted in virtual machines | [Linux](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/arch/x86/kernel/acpi/boot.c#L172-L176) |
| memory window not reserved in AML | the memory map of UEFI is accepted too | [Linux](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/arch/x86/pci/mmconfig-shared.c#L557-L569) |
| memory window reaches too far or is wrong | cut to the part that is reserved, at least 16 MiB; if there is none, ports | [Linux](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/arch/x86/pci/mmconfig-shared.c#L467-L579) |
| some devices of bus 0 do not answer in the memory window | both ways are compared on bus 0, ports for those | [FreeBSD](https://github.com/freebsd/freebsd-src/blob/b91a84b5506af94195531bb224fcda2ac6256111/sys/amd64/pci/pci_cfgreg.c#L255-L278) |
| on one CPU family the memory window may only be used through eax | only eax | [Linux](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/arch/x86/include/asm/pci_x86.h#L190-L221) |
| a device behind a PCI Express port answers to all 32 numbers | only number 0 is asked; Linux does the same to save time | [OpenBSD](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/dev/pci/pci.c#L829-L846), [Linux](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/drivers/pci/probe.c#L2955-L2975) |
| asking for a device that is not there gives an error on one chip | the same | [Managarm](https://github.com/managarm/managarm/blob/02e507e9a587596f13ea18a248f043ce901ad1fb/sif/src/pci/discover.rs#L889-L897) |
| bridges with numbers that contradict each other | numbers are given out again | [Linux](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/drivers/pci/probe.c#L1426-L1438) |
| list of capabilities that goes in a circle | at most 48 steps | [Managarm](https://github.com/managarm/managarm/blob/02e507e9a587596f13ea18a248f043ce901ad1fb/sif/src/pci/discover.rs#L19-L22) |
| window of a host bridge given as the wrong kind of resource | the other kind is accepted | [OpenBSD](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/arch/amd64/pci/acpipci.c#L311-L320) |
| `address_length` 0 in a window of a host bridge | taken from first and last address | [Zircon](https://fuchsia.googlesource.com/fuchsia/+/1a792a2d313b8f13b247b5bb2229d4d5db89ef9f/src/devices/board/lib/acpi/pci.cc#82) |
| `SLP_TYP` and `SLP_EN` in one write do not work | two writes | [Linux](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/drivers/acpi/acpica/hwsleep.c#L94-L98), [uACPI](https://github.com/uACPI/uACPI/blob/e05715b2e6a3ae913aecdb86f4fd2dba30304e45/source/sleep.c#L83-L86) |
| no switching off from another CPU than the first | done on the first | [FreeBSD](https://github.com/freebsd/freebsd-src/blob/b91a84b5506af94195531bb224fcda2ac6256111/sys/kern/kern_shutdown.c#L474-L485) |
| ending ACPI mode hangs some machines | only done if the user asks for it | [FreeBSD](https://github.com/freebsd/freebsd-src/blob/b91a84b5506af94195531bb224fcda2ac6256111/sys/dev/acpica/acpi.c#L2783-L2786) |
| a restart works only after S5 was prepared | `_PTS` before a restart too | [Linux](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/drivers/acpi/sleep.c#L1134-L1140), [Managarm](https://github.com/managarm/managarm/blob/02e507e9a587596f13ea18a248f043ce901ad1fb/sif/src/acpi/pm.rs#L57-L76) |
| the ACPI timer runs twice as fast on one board | a mark for that board | [FreeBSD](https://github.com/freebsd/freebsd-src/blob/b91a84b5506af94195531bb224fcda2ac6256111/sys/dev/acpica/acpi_quirks#L55-L62) |
| no keyboard controller in the FADT of a virtual machine that has one | up to FADT revision 3 it is assumed | [SerenityOS](https://github.com/SerenityOS/serenity/blob/6a3a84a2a3e28f4b0f8f1a78a4b0de9fadeddb01/Kernel/Firmware/ACPI/Parser.cpp#L120-L122) |

## What the tables show

These are conclusions, not statements of the sources.

- With a wrong checksum there are two ways: to go on with a message (Linux, FreeBSD, OpenBSD, Managarm) or not to use the table (Zircon, `acpid` of Redox). For the RSDP all that check it are strict; in a search the checksum is what tells the right one from others.
- OpenBSD looks through the whole MADT before it uses anything of it, and Zircon goes back to one CPU after any error. The others that look at the length have already taken entries when they find a wrong one. SerenityOS does not look at it, xv6 reads no MADT.
- A CPU that is in the table and does not answer: Linux, OpenBSD and Zircon go on without it, FreeBSD stops, the other five wait without limit.
- Zircon and SerenityOS send INIT to all before the first pause, so the 10 ms are needed once and not for every CPU.
- The memory window is the part that is trusted least. Linux wants a second witness for it, FreeBSD compares it with the ports, OpenBSD uses it only where the ports do not reach.
- Host bridges come from AML in all systems that run AML in the normal case. Redox and SerenityOS do without, and look at fixed places in addition (bus 80h, the functions of device 0).
- A reset register that is a port and is named as memory: ACPICA and uACPI write nothing only because the width is 0 there. With 8 they would write into ordinary memory, as OpenBSD and SerenityOS do. Linux, FreeBSD, OpenBSD and Managarm then go on to other ways, SerenityOS does not restart.
- `_S5_` cannot be read without AML. SerenityOS, where AML is off in the normal case, has the ports of virtual machines in its place.

## Linux

- RSDP: the search in low memory accepts only [a right checksum](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/drivers/acpi/acpica/tbxfroot.c#L63-L85), for the extended part too.
- [XSDT if the revision is above 1 and the address is not 0](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/drivers/acpi/acpica/tbutils.c#L242-L258), otherwise the RSDT. Entries that are 0 are [skipped](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/drivers/acpi/acpica/tbutils.c#L317-L321).
- A wrong checksum gives [a warning](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/drivers/acpi/acpica/utcksum.c#L55-L66); not to use the table is a [setting of ACPICA](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/include/acpi/acconfig.h#L49-L55) that is off. The check at the first look is [off](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/drivers/acpi/tables.c#L41-L45) as well.
- Two addresses in the FADT that differ: a warning, and [the 64-bit one](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/drivers/acpi/acpica/tbfadt.c#L228-L250) is used, for the [registers](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/drivers/acpi/acpica/tbfadt.c#L533-L547) too.
- MADT: [which entries are usable](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/arch/x86/kernel/acpi/boot.c#L152-L177). The number FFFFFFFFh is [left out](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/arch/x86/kernel/acpi/boot.c#L199-L201). Entries of type 9 below 255 are left out [if type 0 has usable ones](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/arch/x86/kernel/acpi/boot.c#L207-L213). Types 0 and 9 are taken [in the order of the table](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/arch/x86/kernel/acpi/boot.c#L1070-L1081).
- An entry of length 0 is [an error](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/lib/fw_table.c#L189-L197), one that is [too short or goes beyond the end](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/include/linux/acpi.h#L214-L216) too, and after such an error [ACPI is switched off](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/arch/x86/kernel/acpi/boot.c#L1316-L1322). [No entry](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/arch/x86/kernel/acpi/boot.c#L1089-L1092) is an error too, but one that leaves ACPI on.
- The first CPU of the table should be [the one the machine started with](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/arch/x86/kernel/cpu/topology.c#L126-L202). If the kernel runs on another one after a crash, the real first one is not woken, since INIT would reset the machine. The CPU that runs may be [registered twice](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/arch/x86/kernel/cpu/topology.c#L221-L230).
- Waking: the pause after INIT is [0 for Intel from the Pentium Pro on, AMD from family 0Fh on and Hygon, 10 ms for others](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/arch/x86/kernel/smpboot.c#L825-L840). [INIT, de-assert](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/arch/x86/kernel/smpboot.c#L843-L866), then [two SIPIs](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/arch/x86/kernel/smpboot.c#L888-L934) with 10 µs in place of 200 and 300 where the first pause is 0. A CPU has [10 seconds](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/kernel/cpu.c#L308-L338) to answer. If it can be done, [all are started first and waited for afterwards](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/kernel/cpu.c#L1830-L1864), the second threads of the cores after the first ones.
- With an entry for the mailbox in the MADT the CPUs are woken [through it](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/arch/x86/kernel/acpi/madt_wakeup.c#L160-L185).
- PCI: three chipsets and one family of CPUs are [asked directly](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/arch/x86/pci/mmconfig-shared.c#L308-L319) where the window is. Otherwise the MCFG is used. A window must be [reserved](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/arch/x86/pci/mmconfig-shared.c#L513-L579) as a resource of the board in AML, or be marked as such in the memory map of UEFI. The older map (E820) counts only for a BIOS from [before 2016](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/arch/x86/pci/mmconfig-shared.c#L525-L540). If one entry is refused, [no window is used](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/arch/x86/pci/mmconfig-shared.c#L581-L593). A window above 4 GiB needs [MCFG revision 1 and a BIOS from 2010 or later](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/arch/x86/pci/mmconfig-shared.c#L595-L611), except from one maker. An MCFG [without entries](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/arch/x86/pci/mmconfig-shared.c#L633-L636) is not used.
- Ports: before 2001 it is [checked](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/arch/x86/pci/direct.c#L185-L221) whether something sensible is on bus 0.
- Without ACPI all buses up to the last known one are [tried](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/arch/x86/pci/legacy.c#L13-L25).
- Bridges in [two passes](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/drivers/pci/probe.c#L1383-L1438): first those with numbers, then those without or with wrong ones. A bus that is reachable [through two bridges](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/drivers/pci/probe.c#L1465-L1471) is entered once.
- [Function 0 is needed](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/drivers/pci/probe.c#L2988-L3020), except under hypervisors that hand on single functions.
- Size: [decoding off](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/drivers/pci/probe.c#L339-L354), [all ones, read, old value](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/drivers/pci/probe.c#L173-L178). If all bits come back as ones the base address [counts as not there](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/drivers/pci/probe.c#L215-L222).
- Models with exceptions for the windows of host bridges: [list](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/arch/x86/pci/acpi.c#L108-L167).
- `_OSI("Linux")` is answered with [no](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/drivers/acpi/osi.c#L139-L165).
- Off: [`_PTS`, all GPEs off, S5](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/drivers/acpi/sleep.c#L1091-L1107). [Two writes, 10 s, and once more](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/drivers/acpi/acpica/hwsleep.c#L94-L152).

## FreeBSD

- RSDP and root: [XSDT from revision 2 on](https://github.com/freebsd/freebsd-src/blob/b91a84b5506af94195531bb224fcda2ac6256111/sys/amd64/acpica/acpi_machdep.c#L189-L215). If the checksum of the extended part is wrong, or the XSDT cannot be used, no table is found; the RSDT is not tried then.
- Checksum: [a message with verbose output](https://github.com/freebsd/freebsd-src/blob/b91a84b5506af94195531bb224fcda2ac6256111/sys/amd64/acpica/acpi_machdep.c#L91-L115), an error only if it is built that way.
- MADT: an entry shorter than its header [ends the walk](https://github.com/freebsd/freebsd-src/blob/b91a84b5506af94195531bb224fcda2ac6256111/sys/dev/acpica/acpi.c#L3365-L3378). Only [enabled](https://github.com/freebsd/freebsd-src/blob/b91a84b5506af94195531bb224fcda2ac6256111/sys/x86/acpica/madt.c#L339-L383) ones count, a number that is too high is left out with a message. Without x2APIC mode [only numbers that fit into 8 bits](https://github.com/freebsd/freebsd-src/blob/b91a84b5506af94195531bb224fcda2ac6256111/sys/x86/acpica/madt.c#L230-L236) are possible. A 64-bit address of the local APIC is [not used](https://github.com/freebsd/freebsd-src/blob/b91a84b5506af94195531bb224fcda2ac6256111/sys/x86/acpica/madt.c#L248-L251).
- Waking: [the sequence](https://github.com/freebsd/freebsd-src/blob/b91a84b5506af94195531bb224fcda2ac6256111/sys/x86/x86/mp_x86.c#L1265-L1323) with 10 ms and two times 200 µs. A SIPI that is not delivered is a panic. [5 seconds](https://github.com/freebsd/freebsd-src/blob/b91a84b5506af94195531bb224fcda2ac6256111/sys/amd64/amd64/mp_machdep.c#L523-L544) for each CPU, [then panic](https://github.com/freebsd/freebsd-src/blob/b91a84b5506af94195531bb224fcda2ac6256111/sys/amd64/amd64/mp_machdep.c#L483-L488).
- PCI: the ports are [taken as working](https://github.com/freebsd/freebsd-src/blob/b91a84b5506af94195531bb224fcda2ac6256111/sys/amd64/pci/pci_cfgreg.c#L65-L70). The window is used [bus by bus](https://github.com/freebsd/freebsd-src/blob/b91a84b5506af94195531bb224fcda2ac6256111/sys/amd64/pci/pci_cfgreg.c#L100-L119), with ports for buses of segment 0 outside of it. On bus 0 [both are compared](https://github.com/freebsd/freebsd-src/blob/b91a84b5506af94195531bb224fcda2ac6256111/sys/amd64/pci/pci_cfgreg.c#L255-L278).
- Host bridges: [`_BBN`, 0 if it is missing](https://github.com/freebsd/freebsd-src/blob/b91a84b5506af94195531bb224fcda2ac6256111/sys/dev/acpica/acpi_pcib_acpi.c#L360-L370). If bus 0 is already taken, the number is [read from the chipset](https://github.com/freebsd/freebsd-src/blob/b91a84b5506af94195531bb224fcda2ac6256111/sys/dev/acpica/acpi_pcib_acpi.c#L372-L393). If `_CRS` has a range that starts elsewhere, [the range wins](https://github.com/freebsd/freebsd-src/blob/b91a84b5506af94195531bb224fcda2ac6256111/sys/dev/acpica/acpi_pcib_acpi.c#L421-L437).
- [Function 0 is needed](https://github.com/freebsd/freebsd-src/blob/b91a84b5506af94195531bb224fcda2ac6256111/sys/dev/pci/pci.c#L4295-L4341), bit 7 decides about the others.
- Size: [one kind of decoding off](https://github.com/freebsd/freebsd-src/blob/b91a84b5506af94195531bb224fcda2ac6256111/sys/dev/pci/pci.c#L3208-L3283). For 64 bits both halves are written before one is read.
- A [list of boards](https://github.com/freebsd/freebsd-src/blob/b91a84b5506af94195531bb224fcda2ac6256111/sys/dev/acpica/acpi_quirks#L1-L175), recognised by the maker and the numbers in the FADT. Most of them have [ACPI switched off](https://github.com/freebsd/freebsd-src/blob/b91a84b5506af94195531bb224fcda2ac6256111/sys/dev/acpica/acpi.c#L435-L441).
- Off: [prepare, S5, 1 s, message](https://github.com/freebsd/freebsd-src/blob/b91a84b5506af94195531bb224fcda2ac6256111/sys/dev/acpica/acpi.c#L2735-L2758). Restart: [reset register of the FADT](https://github.com/freebsd/freebsd-src/blob/b91a84b5506af94195531bb224fcda2ac6256111/sys/dev/acpica/acpi.c#L2773-L2781).

## OpenBSD

- RSDP: [both checksums must be right](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/arch/amd64/amd64/acpi_machdep.c#L218-L234), revision 0 or 2 to 4. The XSDT is used [at revision 2](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/dev/acpi/acpi.c#L1475-L1489), otherwise the RSDT.
- Checksum of other tables: [only a message](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/dev/acpi/acpi.c#L1426-L1441).
- FADT: the 64-bit address of the DSDT is used [from revision 3 on, if it is not 0](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/dev/acpi/acpi.c#L1175-L1184). Then come [all SSDTs](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/dev/acpi/acpi.c#L1193-L1201).
- MADT: [every entry is checked first](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/dev/acpi/acpimadt.c#L80-L146): not shorter than 2, not beyond the end, the right length for its type. Otherwise the table is [skipped](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/dev/acpi/acpimadt.c#L204-L207). [Type 0](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/dev/acpi/acpimadt.c#L242-L280) only enabled, [type 9](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/dev/acpi/acpimadt.c#L299-L335) only enabled and up to 255. A 64-bit address of the local APIC is [not used](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/dev/acpi/acpimadt.c#L235-L240).
- If no table has given a CPU, [one is attached](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/arch/amd64/amd64/mainbus.c#L183-L191).
- Waking: [the sequence](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/arch/amd64/amd64/cpu.c#L1163-L1207), with [another 10 ms inside INIT](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/arch/amd64/amd64/lapic.c#L627-L645). After [1 s](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/arch/amd64/amd64/cpu.c#L951-L975) a message, and it goes on. The CPUs then wait for a second step, again [with a limit of 1 s](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/arch/amd64/amd64/cpu.c#L1007-L1023).
- PCI: [ports for registers below 100h, the window only above](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/arch/amd64/pci/pci_machdep.c#L227-L252), and only for [segment 0](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/arch/amd64/pci/pci_machdep.c#L150-L160). Host bridges [from AML, otherwise bus 0](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/arch/amd64/amd64/mainbus.c#L216-L238); [`_BBN` and `_SEG`](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/arch/amd64/pci/acpipci.c#L144-L148) are 0 if they are missing.
- The windows of host bridges in `_CRS` are used [from ACPI 5 on or in a virtual machine](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/arch/amd64/pci/acpipci.c#L180-L187).
- [Asking](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/dev/pci/pci.c#L818-L884): only device 0 behind a PCI Express port, vendor 0 counts as nothing, a list of devices for which bit 7 is wrong.
- A bridge without a number [gets one if there is a free one](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/dev/pci/ppb.c#L171-L184), otherwise nothing behind it is looked at.
- Size: [decoding off, all ones, back](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/dev/pci/pci.c#L551-L566).
- Off: [`_PTS`, all GPEs off, those for waking on, `_GTS`](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/dev/acpi/acpi.c#L2703-L2728), then [the registers](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/dev/acpi/acpi.c#L2586-L2628). `_S5_` is read [at the start](https://github.com/openbsd/src/blob/fb7ad86858c07456662aff94fde8bc37b207f176/sys/dev/acpi/acpi.c#L2558-L2584) and not when switching off.

## Zircon

- RSDP from the loader or searched for in E0000h to FFFFFh; [both checksums must be right](https://fuchsia.googlesource.com/fuchsia/+/1a792a2d313b8f13b247b5bb2229d4d5db89ef9f/zircon/kernel/lib/acpi_lite/rust/src/acpi_lite.rs#162). [XSDT first, then RSDT](https://fuchsia.googlesource.com/fuchsia/+/1a792a2d313b8f13b247b5bb2229d4d5db89ef9f/zircon/kernel/lib/acpi_lite/rust/src/acpi_lite.rs#327), each with [a right checksum and revision 1](https://fuchsia.googlesource.com/fuchsia/+/1a792a2d313b8f13b247b5bb2229d4d5db89ef9f/zircon/kernel/lib/acpi_lite/rust/src/acpi_lite.rs#258).
- A table with a wrong checksum is [passed over](https://fuchsia.googlesource.com/fuchsia/+/1a792a2d313b8f13b247b5bb2229d4d5db89ef9f/zircon/kernel/lib/acpi_lite/rust/src/acpi_lite.rs#76) and the search goes on.
- MADT: [type 0, enabled](https://fuchsia.googlesource.com/fuchsia/+/1a792a2d313b8f13b247b5bb2229d4d5db89ef9f/zircon/kernel/lib/acpi_lite/rust/src/apic.rs#55). Type 9 was not found in the reader. A length that is too short or goes beyond the end is [an error](https://fuchsia.googlesource.com/fuchsia/+/1a792a2d313b8f13b247b5bb2229d4d5db89ef9f/zircon/kernel/lib/acpi_lite/rust/src/binary_reader.rs#94), and after any error the kernel [starts with one CPU](https://fuchsia.googlesource.com/fuchsia/+/1a792a2d313b8f13b247b5bb2229d4d5db89ef9f/zircon/kernel/arch/x86/src/system_topology.rs#488).
- Waking: [all at once](https://fuchsia.googlesource.com/fuchsia/+/1a792a2d313b8f13b247b5bb2229d4d5db89ef9f/zircon/kernel/arch/x86/src/smp.rs#300). INIT to each, 10 ms, SIPI to each, 1 ms, a second SIPI only if one is missing, up to 1 s. Those that have not come get INIT again. Their memory is not given back, since they could still come.
- PCI is a driver outside the kernel. [`_BBN` and `_SEG`](https://fuchsia.googlesource.com/fuchsia/+/1a792a2d313b8f13b247b5bb2229d4d5db89ef9f/src/devices/board/lib/acpi/pci.cc#275); if the MCFG has an entry for the segment, its first bus wins over `_BBN`, with a warning. An MCFG with a length that does not fit is [not used](https://fuchsia.googlesource.com/fuchsia/+/1a792a2d313b8f13b247b5bb2229d4d5db89ef9f/src/devices/board/lib/acpi/pci.cc#222).
- [Depth first along the bridges](https://fuchsia.googlesource.com/fuchsia/+/1a792a2d313b8f13b247b5bb2229d4d5db89ef9f/src/devices/pci/drivers/pci/bus.cc#334). The kind of header is read before the vendor. Conclusion: a function 0 that is not there reads FFh, bit 7 is set in that, and the other seven are asked too.
- Bridges: the numbers of the firmware are [taken over](https://fuchsia.googlesource.com/fuchsia/+/1a792a2d313b8f13b247b5bb2229d4d5db89ef9f/src/devices/pci/drivers/pci/bridge.cc#57), none are given out. A bridge that names itself or another bus than its own is passed over.
- Size: [decoding off](https://fuchsia.googlesource.com/fuchsia/+/1a792a2d313b8f13b247b5bb2229d4d5db89ef9f/src/devices/pci/drivers/pci/device.cc#371).
- Off: [prepare S5, S5](https://fuchsia.googlesource.com/fuchsia/+/1a792a2d313b8f13b247b5bb2229d4d5db89ef9f/src/devices/board/drivers/x86/power.cc#9) through ACPICA, called [from a hook](https://fuchsia.googlesource.com/fuchsia/+/1a792a2d313b8f13b247b5bb2229d4d5db89ef9f/src/devices/board/drivers/x86/x86.cc#224) that comes last when the drivers are stopped. Restart: [a way for the CPU model, then the keyboard controller](https://fuchsia.googlesource.com/fuchsia/+/1a792a2d313b8f13b247b5bb2229d4d5db89ef9f/zircon/kernel/platform/pc/power.rs#51).

## Redox

- The kernel reads the RSDP [from the loader only](https://gitlab.redox-os.org/redox-os/kernel/-/blob/6875d39e34c18c9be0730c878116767d1e573ba7/src/acpi/rsdp.rs#L19-60) and does without ACPI if a checksum of it is wrong.
- MADT in the kernel: [the walk](https://gitlab.redox-os.org/redox-os/kernel/-/blob/6875d39e34c18c9be0730c878116767d1e573ba7/src/acpi/madt/mod.rs#L171-239) takes an entry only with the expected length and stops at one that goes beyond the end. Type 9 is not known there.
- Waking: [one by one](https://gitlab.redox-os.org/redox-os/kernel/-/blob/6875d39e34c18c9be0730c878116767d1e573ba7/src/acpi/madt/arch/x86.rs#L66-152), INIT and one SIPI.
- `acpid` reads the tables again outside the kernel. There [the checksum must be right](https://gitlab.redox-os.org/redox-os/base/-/blob/9397a4ee36214db63bc258c5f7da650d6cc118f8/drivers/acpid/src/acpi.rs#L132-155), and one table that is wrong [ends the program](https://gitlab.redox-os.org/redox-os/base/-/blob/9397a4ee36214db63bc258c5f7da650d6cc118f8/drivers/acpid/src/acpi.rs#L416-430). The DSDT comes [from the 32-bit field](https://gitlab.redox-os.org/redox-os/base/-/blob/9397a4ee36214db63bc258c5f7da650d6cc118f8/drivers/acpid/src/acpi.rs#L766-800).
- `pcid`: [MCFG, otherwise ports](https://gitlab.redox-os.org/redox-os/base/-/blob/9397a4ee36214db63bc258c5f7da650d6cc118f8/drivers/pcid/src/cfg_access/mod.rs#L244-268), and ports for [buses outside the window](https://gitlab.redox-os.org/redox-os/base/-/blob/9397a4ee36214db63bc258c5f7da650d6cc118f8/drivers/pcid/src/cfg_access/mod.rs#L364-381). It starts at [buses 0 and 80h](https://gitlab.redox-os.org/redox-os/base/-/blob/9397a4ee36214db63bc258c5f7da650d6cc118f8/drivers/pcid/src/main.rs#L282-302); the reason given for 80h is a newer kind of CPU with devices there, as long as AML is not used for host bridges. [Function 0 is needed](https://gitlab.redox-os.org/redox-os/base/-/blob/9397a4ee36214db63bc258c5f7da650d6cc118f8/drivers/pcid/src/main.rs#L315-371).
- Off: the kernel [tells `acpid` and waits 1 s](https://gitlab.redox-os.org/redox-os/kernel/-/blob/6875d39e34c18c9be0730c878116767d1e573ba7/src/arch/x86_shared/stop.rs#L61-93). `acpid` takes [`_S5` from AML and writes PM1a](https://gitlab.redox-os.org/redox-os/base/-/blob/9397a4ee36214db63bc258c5f7da650d6cc118f8/drivers/acpid/src/acpi.rs#L555-645). After that the kernel writes to [the ports of Bochs and QEMU](https://gitlab.redox-os.org/redox-os/kernel/-/blob/6875d39e34c18c9be0730c878116767d1e573ba7/src/arch/x86_shared/stop.rs#L95-121). Restart: [keyboard controller, then a triple fault](https://gitlab.redox-os.org/redox-os/kernel/-/blob/6875d39e34c18c9be0730c878116767d1e573ba7/src/arch/x86_shared/stop.rs#L9-23).

## Managarm

- Tables in the loader, in the kernel and in `sif` through uACPI. A wrong checksum is [a warning](https://github.com/uACPI/uACPI/blob/e05715b2e6a3ae913aecdb86f4fd2dba30304e45/source/tables.c#L419-L442) unless a flag is set; `sif` [sets none](https://github.com/managarm/managarm/blob/02e507e9a587596f13ea18a248f043ce901ad1fb/sif/src/uacpi/init.rs#L12-L17). [XSDT from revision 2 on, if it is not 0](https://github.com/uACPI/uACPI/blob/e05715b2e6a3ae913aecdb86f4fd2dba30304e45/source/tables.c#L190-L198).
- MADT: the loader [counts](https://github.com/managarm/managarm/blob/02e507e9a587596f13ea18a248f043ce901ad1fb/kernel/eir/system/acpi/cpu-count.cpp#L37-L97) the CPUs to reserve memory for them. The kernel [starts them](https://github.com/managarm/managarm/blob/02e507e9a587596f13ea18a248f043ce901ad1fb/kernel/thor/system/acpi/madt.cpp#L123-L170) and stops with a panic if the number is another one.
- Waking: [the sequence](https://github.com/managarm/managarm/blob/02e507e9a587596f13ea18a248f043ce901ad1fb/kernel/thor/arch/x86/cpu.cpp#L939-L1001), one by one.
- PCI in `sif`: [MCFG, otherwise ports](https://github.com/managarm/managarm/blob/02e507e9a587596f13ea18a248f043ce901ad1fb/sif/src/pci/config/mod.rs#L254-L322). Host bridges [from AML](https://github.com/managarm/managarm/blob/02e507e9a587596f13ea18a248f043ce901ad1fb/sif/src/pci/acpi.rs#L76-L102), `_SEG` and `_BBN` [0 if missing](https://github.com/managarm/managarm/blob/02e507e9a587596f13ea18a248f043ce901ad1fb/sif/src/pci/acpi.rs#L368-L402).
- [Function 0 is needed](https://github.com/managarm/managarm/blob/02e507e9a587596f13ea18a248f043ce901ad1fb/sif/src/pci/discover.rs#L841-L867). A function that gives an error is left out, and [its decoding, forwarding and access to memory are switched off](https://github.com/managarm/managarm/blob/02e507e9a587596f13ea18a248f043ce901ad1fb/sif/src/pci/discover.rs#L869-L880).
- Bridges without a number get one [afterwards](https://github.com/managarm/managarm/blob/02e507e9a587596f13ea18a248f043ce901ad1fb/sif/src/pci/discover.rs#L1083-L1163), when all numbers of the firmware are known.
- Size: [decoding off](https://github.com/managarm/managarm/blob/02e507e9a587596f13ea18a248f043ce901ad1fb/sif/src/pci/discover.rs#L232-L261), and devices the kernel itself is using are paused for that time.
- Off: [S5 through uACPI](https://github.com/managarm/managarm/blob/02e507e9a587596f13ea18a248f043ce901ad1fb/sif/src/acpi/pm.rs#L31-L41), with [two writes, 10 s, and once more](https://github.com/uACPI/uACPI/blob/e05715b2e6a3ae913aecdb86f4fd2dba30304e45/source/sleep.c#L83-L118). Restart: [reset register, then keyboard controller](https://github.com/managarm/managarm/blob/02e507e9a587596f13ea18a248f043ce901ad1fb/sif/src/acpi/pm.rs#L57-L76).

## SerenityOS

- RSDP [from the loader](https://github.com/SerenityOS/serenity/blob/6a3a84a2a3e28f4b0f8f1a78a4b0de9fadeddb01/Kernel/Firmware/ACPI/Initialize.cpp#L20-L32), or, if started by Multiboot 1, [searched for](https://github.com/SerenityOS/serenity/blob/6a3a84a2a3e28f4b0f8f1a78a4b0de9fadeddb01/Kernel/Arch/x86_64/Firmware/ACPI.cpp#L41-L95): EBDA, BIOS, and then the memory that is marked for ACPI, because some machines have it there.
- [XSDT from revision 2 on](https://github.com/SerenityOS/serenity/blob/6a3a84a2a3e28f4b0f8f1a78a4b0de9fadeddb01/Kernel/Firmware/ACPI/Parser.cpp#L399-L416).
- MADT: the enabled entries are [counted](https://github.com/SerenityOS/serenity/blob/6a3a84a2a3e28f4b0f8f1a78a4b0de9fadeddb01/Kernel/Arch/x86_64/Interrupts/APIC.cpp#L265-L302), and only if it is [asked for](https://github.com/SerenityOS/serenity/blob/6a3a84a2a3e28f4b0f8f1a78a4b0de9fadeddb01/Kernel/Boot/CommandLine.cpp#L94-L100) on the command line. Waking is [one message to all others](https://github.com/SerenityOS/serenity/blob/6a3a84a2a3e28f4b0f8f1a78a4b0de9fadeddb01/Kernel/Arch/x86_64/Interrupts/APIC.cpp#L381-L427), then it waits for as many as were counted.
- PCI: [the window if there is an MCFG](https://github.com/SerenityOS/serenity/blob/6a3a84a2a3e28f4b0f8f1a78a4b0de9fadeddb01/Kernel/Arch/x86_64/PCI/Initializer.cpp#L26-L76), otherwise ports. [Along bridges](https://github.com/SerenityOS/serenity/blob/6a3a84a2a3e28f4b0f8f1a78a4b0de9fadeddb01/Kernel/Bus/PCI/Controller/HostController.cpp#L139-L221), each bus once. Afterwards functions 1 to 7 of device 0 on bus 0 are taken as further host bridges, each for the bus with its number.
- Size: [all ones, read, old value](https://github.com/SerenityOS/serenity/blob/6a3a84a2a3e28f4b0f8f1a78a4b0de9fadeddb01/Kernel/Bus/PCI/API.cpp#L220-L233).
- AML has to be [asked for](https://github.com/SerenityOS/serenity/blob/6a3a84a2a3e28f4b0f8f1a78a4b0de9fadeddb01/Kernel/Boot/CommandLine.cpp#L202-L214) on the command line. It takes only the DSDT, [from the 32-bit field](https://github.com/SerenityOS/serenity/blob/6a3a84a2a3e28f4b0f8f1a78a4b0de9fadeddb01/Kernel/Firmware/ACPI/Parser.cpp#L184-L208).
- Off with AML: [`_S5_`, PM1a, PM1b](https://github.com/SerenityOS/serenity/blob/6a3a84a2a3e28f4b0f8f1a78a4b0de9fadeddb01/Kernel/Firmware/ACPI/Parser.cpp#L252-L312), or the sleep control register on a hardware-reduced machine. Without: [ports of QEMU and VirtualBox](https://github.com/SerenityOS/serenity/blob/6a3a84a2a3e28f4b0f8f1a78a4b0de9fadeddb01/Kernel/Arch/x86_64/PowerState.cpp#L18-L22). Restart: [reset register](https://github.com/SerenityOS/serenity/blob/6a3a84a2a3e28f4b0f8f1a78a4b0de9fadeddb01/Kernel/Firmware/ACPI/Parser.cpp#L227-L250) if the FADT has one, then the CPUs are halted; [the keyboard controller](https://github.com/SerenityOS/serenity/blob/6a3a84a2a3e28f4b0f8f1a78a4b0de9fadeddb01/Kernel/Tasks/PowerStateSwitchTask.cpp#L116-L127) if it has none or the write was refused.

## seL4

- RSDP from the loader (multiboot 2) or [searched for below 1 MiB](https://github.com/seL4/seL4/blob/8ba0f98b6fd20a74b8eae9cf8ce9eee3d91c291d/src/plat/pc99/machine/acpi.c#L186-L198). [Its checksums and that of the RSDT](https://github.com/seL4/seL4/blob/8ba0f98b6fd20a74b8eae9cf8ce9eee3d91c291d/src/plat/pc99/machine/acpi.c#L257-L285) must be right, otherwise the kernel does not start. The XSDT is not used.
- MADT: [types 0 and 9](https://github.com/seL4/seL4/blob/8ba0f98b6fd20a74b8eae9cf8ce9eee3d91c291d/src/plat/pc99/machine/acpi.c#L334-L418), only with flags of exactly 1, and only as many as the kernel is built for. The first is taken as [the one that runs](https://github.com/seL4/seL4/blob/8ba0f98b6fd20a74b8eae9cf8ce9eee3d91c291d/src/arch/x86/kernel/smp_sys.c#L46-L75); a comment [quotes the rule of ACPI](https://github.com/seL4/seL4/blob/8ba0f98b6fd20a74b8eae9cf8ce9eee3d91c291d/src/plat/pc99/machine/acpi.c#L339-L345) for that. An entry that is too short is [called a mistake of the BIOS](https://github.com/seL4/seL4/blob/8ba0f98b6fd20a74b8eae9cf8ce9eee3d91c291d/src/plat/pc99/machine/acpi.c#L287-L295) and left out. [No CPU](https://github.com/seL4/seL4/blob/8ba0f98b6fd20a74b8eae9cf8ce9eee3d91c291d/src/arch/x86/kernel/boot_sys.c#L433-L438): no start.
- Waking: [INIT](https://github.com/seL4/seL4/blob/8ba0f98b6fd20a74b8eae9cf8ce9eee3d91c291d/src/arch/x86/kernel/xapic.c#L64-L94) and [one SIPI](https://github.com/seL4/seL4/blob/8ba0f98b6fd20a74b8eae9cf8ce9eee3d91c291d/src/arch/x86/kernel/smp_sys.c#L36-L44), one by one.
- PCI, AML and switching off are not in the kernel. Conclusion: they are left to programs.

## xv6

- Not ACPI but the older MP table: [searched for](https://github.com/mit-pdos/xv6-public/blob/eeb7b415dbcb12cc362d0783e41c3d1f44066b17/mp.c#L29-L65) in the EBDA, the last KiB of base memory and the BIOS. [Version and checksum](https://github.com/mit-pdos/xv6-public/blob/eeb7b415dbcb12cc362d0783e41c3d1f44066b17/mp.c#L72-L89) must fit, otherwise panic. Machines without that table are not started. Every processor entry, up to the number it is built for, [is taken](https://github.com/mit-pdos/xv6-public/blob/eeb7b415dbcb12cc362d0783e41c3d1f44066b17/mp.c#L105-L131).
- Waking: [the sequence](https://github.com/mit-pdos/xv6-public/blob/eeb7b415dbcb12cc362d0783e41c3d1f44066b17/lapic.c#L128-L161) with 100 µs in place of 10 ms ("should be 10ms, but too slow in Bochs!"), [one by one](https://github.com/mit-pdos/xv6-public/blob/eeb7b415dbcb12cc362d0783e41c3d1f44066b17/main.c#L63-L95).
- No PCI, no AML, no switching off.
