# Broken tables

The tables of three machines of QEMU are changed on purpose. After each change the library reads the whole machine again, and what it says is compared with what it said before. 225,256 cases, the same in every run ([broken.c](../tests/broken.c)). The machines: pc and q35 with 6 places for CPUs of which 2 are taken, and a MADT with 260 places.

No case led to an access outside of a table or to a loop without an end.

A *value* is what a kernel would use: numbers of CPUs, addresses, registers. Length, version and checksum of a table are left out. A *remark* says that a rule is broken and where.

## With a wrong checksum and with a right one

| checksum | cases | same values, no remark | same values, remark | other values, remark | other values, no remark | share of the last |
|---|---|---|---|---|---|---|
| as it was, so wrong | 112,680 | 4,818 | 30,715 | 77,131 | 16 | 0 % |
| made right again | 107,847 | 15,689 | 17,718 | 57,028 | 17,412 | 16 % |
| none (FACS) | 4,729 | 2,059 | 0 | 1,152 | 1,518 | 32 % |

- Every change of a single byte makes the checksum wrong, so it is noticed in every table that has one and is read. The 16 cases that are not are changes of several bytes whose sum is right by chance.
- Same values and no remark with a wrong checksum: mostly the RSDT of q35. It is not looked at because there is a good XSDT.
- The FACS has no checksum.
- The shares depend on which changes are made. They are not a measure of tables in real machines.

## Without the help of the checksum

What is left if the checksum is made right again after the change. That is a table which the firmware itself has filled with wrong values.

| change, checksum made right | cases | same values, no remark | same values, remark | other values, remark | other values, no remark | share of the last |
|---|---|---|---|---|---|---|
| one byte: each bit turned over, all 0, all 1 | 42,137 | 6,352 | 12,428 | 11,984 | 11,373 | 27 % |
| an address set to a special place | 467 | 103 | 11 | 305 | 48 | 10 % |
| 1 to 8 bytes at random | 51,873 | 9,060 | 4,453 | 33,393 | 4,967 | 10 % |
| every length | 4,850 | 90 | 410 | 4,042 | 308 | 6 % |
| an entry taken out | 321 | 13 | 0 | 0 | 308 | 96 % |
| an entry twice | 321 | 71 | 231 | 19 | 0 | 0 % |
| length of an entry | 2,121 | 0 | 55 | 2,066 | 0 | 0 % |
| type of an entry | 5,757 | 0 | 130 | 5,219 | 408 | 7 % |

| one byte changed, checksum made right | cases | same values, no remark | same values, remark | other values, remark | other values, no remark | share of the last |
|---|---|---|---|---|---|---|
| RSDP | 493 | 153 | 145 | 195 | 0 | 0 % |
| RSDT | 1,039 | 781 | 0 | 254 | 4 | 0 % |
| FADT | 3,297 | 1,563 | 156 | 979 | 599 | 18 % |
| MADT | 32,734 | 933 | 11,648 | 9,808 | 10,345 | 32 % |
| XSDT | 754 | 243 | 75 | 433 | 3 | 0 % |
| SRAT | 2,754 | 2,167 | 296 | 166 | 125 | 5 % |
| MCFG | 550 | 256 | 108 | 76 | 110 | 20 % |
| HPET | 516 | 256 | 0 | 73 | 187 | 36 % |

What goes unnoticed (`make test` writes the counts for every value to `build/tables/broken.txt`):

- Letters at the beginning, if they are still characters that can be printed: the table is gone. Whether a machine has to have it is not known to the library.
- MADT: the numbers of CPUs, their flag "enabled", the numbers and addresses of I/O interrupt controllers, the interrupts in overrides.
- FADT: the ports, the SCI, the flags, the value for the reset. Where a register is there twice, in the old and in the new form, a change of one of them is noticed, if the register is there at all.
- MCFG: the address in steps of 1 MiB, segment and buses. HPET: the address in steps of 1024 bytes.
- SRAT: the numbers of CPUs, their groups and their flag "enabled". FACS: length, flags and version; it has no checksum.
- An entry that is missing. 321 cases, none with a remark. In 308 of them something is missing in what the library says, the other 13 are entries of the RSDT of q35, which is not looked at, or entries of a kind that is not read.
- An entry of type 9 in the MADT, a CPU with a long number, whose type becomes 8 or 16: the length is right for these types too, and the CPU is gone.

So a kernel can rely on a remark as a sign that something is wrong, and not on the absence of one. For the CPUs there is a second way that does not need the table: to start all others and see who reports.

## AML with one byte changed

Commit `143e42b`. Every byte of the code in the 42 DSDTs of QEMU, set to 0, to 0xff, raised by 1, and with its highest bit turned: 1,903,622 cases. The checksum is not looked at, it would show each of them. The start is run, and then the value for switching off is asked for.

| | cases |
|---|---|
| the start comes to its end | 1,901,225 |
| the start ends for lack of room, with 1 MiB and 4,096 names | 2,397 |
| the value for off is the same | 1,893,256 |
| there is no value | 10,072 |
| another value | 294 |
| another value, and nothing else unusual in the start | 252 |

- Every case comes to an end, and none reads or writes outside of a table or of the room: the run was made with the checks of the compiler for that. For them the room is one piece of memory, so 8 bytes behind each value are locked, and so is all that is not in use.
- One wrong byte can stop everything that needs AML to be run. A kernel needs a way without it, at least for the CPUs, PCI and off.

## Random input

A fuzzer that sees which lines were reached ([fuzz.c](../tests/fuzz.c)) ran for a minute at a time, last on commit `143e42b` with 891,465 inputs, and found nothing in the library. Its inputs reached 97 % of the lines. The same for AML that is read, not run: 1,120,884 inputs, nothing.

To see what that is worth, six mistakes were put into copies of the library, one in each. The fuzzer found four of them within 12 s and one within 7 s. One it did not find in 30 s: a list in the MCFG that reads its last entry over the end of the table if the length does not fit. The changes above, which go through every length in turn, find this one at once. The MCFG had only been a small part of one large first input. With an input of its own the fuzzer needs less than 20 s.

The code that runs AML got a longer run, and it found something after a clean minute: 4 bytes in a table are enough for a field of 2^28 bits, and to write it counted as one step. So the limit in steps, which is there against loops without an end, did not hold. Now every access to a register is a step. Since then, with the same checks and locked bytes as above (commit `143e42b`): 8,670,092 inputs in 30 minutes, nothing found.
