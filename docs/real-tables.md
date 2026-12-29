# Tables of real machines

From the [collection linuxhw/ACPI](https://github.com/linuxhw/ACPI) (CC-BY-4.0) at commit `d6d30c6`: 785 machines, sent in by users of Linux. 435 notebooks, 275 desktops, 20 servers, the rest other kinds. The tables are not in this repository. [fetch.sh](../tools/real/fetch.sh) gets them, [take-apart.py](../tools/real/take-apart.py) makes one file of each table.

For 662 machines the bytes of all tables are there. For the other 123 the tables that hold data have their bytes, and AML is there as source only.

What cannot be seen in this collection:

- A wrong length of a table: `acpidump`, which such dumps are made with, copies as many bytes as the table says.
- For most machines, which tables the root table names and in which order. 52 have an RSDP.
- Tables with licence data of the machine are left out on purpose.

## Read by the library and by iasl

3,170 tables (MADT, FADT, MCFG, HPET, SRAT), 31,463 lines of values: no difference. One SRAT more is not compared, `iasl` does not get through it: 16 zero bytes lie between two entries (998589835EA1). The library stops at the same place.

## Checksums

Of 19,270 tables that have one, 27 are wrong:

| table | wrong | of |
|---|---|---|
| OEMB | 16 | 27 |
| GSCI | 5 | 7 |
| TAMG | 3 | 3 |
| UEFI | 2 | 610 |
| SSDT | 1 | 8,756 |

None in the tables that say something about CPUs, PCI or switching off, and none in a DSDT.

## CPUs

- 408 of 785 machines have more entries for CPUs in the MADT than CPUs that are enabled. The most entries are 224, on two machines, with 96 and with 40 enabled.
- In none of them is an entry marked as "can be enabled later".
- On 241 the numbers of the enabled CPUs do not go from 0 up without a gap: 221 have a gap between the lowest and the highest, the other 20 only start higher. 24 have no CPU with the number 0. The highest number is 231.
- 9 have only entries of the new form with numbers of 32 bits, 5 have both forms. No CPU is enabled in both.
- 5 machines have two MADTs. The counts here are from the first one.
- 161 entries on 7 machines have a type that the library does not know: 127 on 6 of them, 255 on one.

So a kernel that counts entries is wrong on about half of these machines, and one that takes the numbers from 0 up without a gap on about a third.

## PCI

781 machines have an MCFG, each with one range, all for segment 0. The range covers 256 buses on 381 machines, 64 on 247, 128 on 107, the other 46 between 3 and 252. 8 machines have two MCFGs that differ; the counts are from the first one.

## Registers

- 32 FADTs are shorter than their version has to be.
- 15 FADTs name two different addresses for the FACS. None names two for the DSDT.
- 3 machines have the reset register at 0xcf9 in memory. It is a port. 2 of them say that it can be used for a reset (2BCF481E15A0, E4A738095425). The width of the register is 0 in all three. Whether something is written into ordinary memory there depends on the kernel: two of those that were read do it, three write nothing because of the width ([existing-kernels.md](existing-kernels.md)). The library remarks every register in memory below 1 MiB, and the kernel here refuses it. Tried in QEMU with the port 0xcf9 said to be in memory: nothing is written, and the kernel says why.
- 8 machines have the flag for the reduced form, all with version 5 of the FADT. 7 of them name the register for sleep at port 0x405, one names none. 4 of the 7 name PM1a as well, at port 0x404.

## The value for switching off

For the 662 machines whose AML is there as bytes. Right is what `acpiexec` evaluates for `\_S5` with the DSDT and all SSDTs of a machine.

| way | right | wrong value | nothing found |
|---|---|---|---|
| the first `_S5_` in the DSDT, the bytes behind it as they are | 659 | 0 | 3 |
| every `_S5_` in all tables, only if numbers follow | 662 | 0 | 0 |
| the name `\_S5_`, after all names have been read | 662 | 0 | 0 |
| the name `\_S5`, after the start of the AML has been run, with made-up registers | 662 | 0 | 0 |

- On the 3 machines where the first way finds nothing (2148E87727EE, 428B8D25DDA9, BCEEED753BA5) the name is in an SSDT.
- The letters are there exactly once on every machine, and what follows are numbers of 8 bits or the constant 0. What the first way would get wrong, a number of 16 bits or a name in place of a number, is on none of them.

| for PM1a, PM1b | machines |
|---|---|
| 7, 0 | 379 |
| 5, 0 | 141 |
| 7, 7 | 76 |
| 5, 5 | 58 |
| 2, 2 | 5 |
| 0, 7 | 2 |
| 0, 0 | 1 |

- A fixed value would be wrong on at least 207 of them, the 455 with 7 for PM1a being the largest group.
- 0 is a value like the others. It cannot stand for "not found".
- Only 2 of the 662 have a second register, PM1b, and these are the two with 0, 7 (80DC1538C4FA, AB6EADEE22B9). A kernel that writes only the first one writes 0 there.

## Names in AML, read without running it

The library goes through the DSDT and the SSDTs of a machine and lists every name that is declared outside of methods. What is below an `If` is listed and marked, as the condition is not evaluated. So is a value that code outside of methods can have changed: a store to that name, or an earlier declaration of it below an `If`. The same 662 machines, against the list of names that `acpiexec` has after it has loaded the tables. It does run what is outside of methods, but without the hardware of the machine.

| | names |
|---|---|
| the same kind and value | 2,652,047 |
| marked as changed by code, still the same | 1,076 |
| marked as changed by code, another value | 643 |
| below an `If`, in both lists, the same | 91,456 |
| below an `If`, not in the list of `acpiexec` | 379,272 |
| below an `If`, in both lists, another value or kind | 16 |
| value has to be run | 1,351 |
| another value, not marked | 96 |
| only in the list of `acpiexec` | 136 |
| listed there with nothing behind them, all on AFB9F54446BF | 48 |
| only in the list of the library | 836 |

- The 739 other values, marked or not, have five causes. For 672 code stores something while the tables are loaded. 5 are a name that is declared again as a field: `acpiexec` shows an address in its own memory as the value. With every other use of these names taken out all 677 are the same. 45, all on 8F8267FBEFAB, are fields that are declared twice: `acpiexec` takes the last one, by a [switch](https://github.com/acpica/acpica/blob/R2025_04_04/source/components/dispatcher/dsfield.c#L799-L801) that is only set when `acpiexec` is built, the library takes the first. For 14 the declaration below the `If` counts. 3 are fields that go over the end of their buffer.
- 43 of the stores are in a method that is called while loading. The library cannot see these and does not mark them, nor the 5 names.
- Of the 1,351 all but 27 are `\_REV` and `\_OS_`, which are in no table.
- Of the 136, 130 are in another place in the other list, and so are 130 of the 836. In these 15 machines `acpiexec` had stopped at an error before. 702 more of the 836 are in 5 machines where it gave up a table after a method had failed; the library goes on with the rest of such a table. 4 are where it did not take one.
- The other 6 of the 136 are one name on 6 machines (418B3B8D51D7 and 5 more). It lies inside the length that a package states, behind its last element. The library steps over it.
- 3,080 of these names are fields whose region is not there. They stay in the list, although nothing can be read from them: without them a use of one would find another name with the same letters further up. The library left them out at first. It showed only when code was run: it read another field, without any error.
- 374 names are declared twice, 1,551 times something is named that is nowhere. One block is longer than the one around it (477A3C520BE9).
- A list of names of a fixed size is no good idea for a real machine: the list of `acpiexec` has 344 to 32,640 of them, on half of the machines more than 3,382.

How far does reading go? 121,665 devices are not below an `If`:

| | have it | in the table | has to be run |
|---|---|---|---|
| `_HID`, what the device is | 51,483 | 45,766 | 5,717 |
| `_CID`, what it is compatible with | 11,183 | 10,367 | 816 |
| `_ADR`, its place on the bus above it | 76,431 | 62,819 | 13,612 |
| `_STA`, whether it is there | 41,355 | 8,403 | 32,952 |
| `_CRS`, its addresses and interrupts | 33,132 | 7,050 | 26,082 |
| `_PRT`, which interrupt a PCI slot has | 12,673 | 344 | 12,329 |

- Of the 51,483 devices that say what they are, 22,520 can be read in both, a device without `_STA` being there.
- For 43,323 of the 121,665 something has to be run to know what the device is, by `_HID` or `_ADR`, and whether it is there.
- 960 devices are the beginning of a PCI (PNP0A03 or PNP0A08), all with an id that can be read. But for 912 of them the segment, the first bus or the resources have to be run.
- 68 values of these kinds that can be read are at names that `acpiexec` does not have, on 8 machines, the ones with an error in a table (below). Where both have an answer after the start, it is the same.
- What is in the table can still be changed by code that runs later. On A66DA0DE4D88 the first PCI root says 255 for its last bus, and 63 after its `_INI` has run.

So the names say what may be there. Whether it is, and on most machines where a PCI begins, is known only after something has been run.

## AML, run

Commit `143e42b`. The library loads the tables of a machine, runs what a kernel runs at the start (`_REG`, `_STA`, `_INI`), and then asks each device for `_STA`, `_CRS`, `_HID`, `_CID`, `_UID`, `_ADR`, `_BBN`, `_SEG`, `_PRT` and `_S5_`. `acpiexec` does the same with the same tables. The registers are made up on both sides: memory that begins with 0. So the answers say nothing about these machines, only whether both understand the code in the same way.

662 machines, and the start comes to its end on all of them:

| | the same | not the same |
|---|---|---|
| what a method returns | 102,335 | see below |
| values that are asked for | 166,347 | 84 |
| all names with their values after the start | 617,159 | 376 |

Neither side has a value for 486 more, and the reasons fit. Most of these are 430 methods that return nothing, 24 that use a local before anything was stored in it, and 14 that use a name that is not there.

| Not the same | on machines | why |
|---|---|---|
| 129 `_STA`: the library stops | 12 | 118 need a pin (GPIO), 11 a register behind a serial bus. Not built |
| 303 names too much, 1 other value, 112 answers that only the library has | 4 | a method that a table calls fails, and `acpiexec` gives up the table |
| 33 names too much, 33 missing, 32 answers that only the library has | 4 | an error in a table, after which `acpiexec` puts names into a wrong place |
| 6 answers, 1 name | 3 | `acpiexec` says no to "Windows 2006" in `_OSI`, because of its own tests. With the same list on both sides they are the same |
| 4 `_CRS`, and most answers after them | 4 | a `BreakPoint` in the code stops `acpiexec`. Without that byte they are the same |
| 5 names | 5 | a name that is declared again as a field, as above |
| 24 `_PRT` | 1 | they name a processor, which the comparison does not read |
| 1 `_PRT` | 1 | larger than the room that `acpiexec` has for an answer |

- 6 calls on 6 machines do not end by themselves with registers of 0. Both sides stop them. A kernel needs such a limit too.
- The tables of QEMU, 42: 14,409 answers the same, none different. 48 `_PRT` are too large for `acpiexec`.
- Tables written for it by hand found four mistakes of the library that the 662 machines had not shown, for example in numbers written as text that are too large.
- `_REG` tells the code of a table which registers can be used. If it is told so for those of PCI too, something comes out differently on 34 of the 662: on 28 only values of names, on 6 the `_CRS` of an interrupt line. No `_STA` and no root of a PCI is another one.
- A reference can lead to a local or a name of a call that is over. The library ends the call then. On none of the 662 does it happen.
- Of the machines that have AML as source only, 93 have a DSDT that could be compiled again, 66 of them only by telling `iasl` to go on after errors, and for 53 an SSDT is missing. So this shows whether the library gets through, not whether it is right. All start, and of 24,100 calls 24,049 give a value, 5 nothing, 40 need pins or registers behind a protocol, 6 a name that is not there. This was not compared with `acpiexec`.

How much a kernel has to have ready, by a program that is compiled like one:

| | least | half of the 662 need at most | most |
|---|---|---|---|
| stack | 2,352 bytes | 5,040 | 26,864 |
| room for values, tried in powers of 2, and 16 bytes for each name besides | 8 KiB | 256 KiB | 8,192 KiB |

658 of the 662 get by with 1 MiB of room, and 16 bytes for each name besides, the other 4 need 2 to 8 MiB.
