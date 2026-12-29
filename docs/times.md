# Times and code

`make times` and `make sizes`. Commit `9299832`, 2026-12-29. A machine of QEMU 10.0.13 with 4 CPUs and 4 functions on PCI, on one AMD CPU. With KVM 10 starts, without 5; whatever runs AML 4 times as many.

A kernel goes each way once while it starts, so the first time in a start is what it costs there. Then it is done up to 1,000 times more in the same start. *First* is the median of the first times, *median* the median of the medians of all starts. A lowest and a highest median that are far apart show how much the starts differ. The order is the one of the tables below, but for running, which has starts of its own, and for PCI: there all ways through ports come first, then all through memory. What came before has already filled caches, so the first time is no cold start.

The part with KVM was taken twice, since the computer was not quiet when the first one began. Both are alike: the medians differ by 5 % at most, 18 of the 23 first times too. The other five differ by 5 to 24 %, so only the first digit of a first time says something. This is the second one. During it the load of the computer went up once for a moment.

## Tables and AML

| | KVM, first | median | lowest and highest median | without KVM, first | median |
|---|---|---|---|---|---|
| the tables found and read, those on CPUs, PCI and registers | 10 us | 2.5 us | 2.5 us to 2.9 us | 2.6 ms | 22 us |
| all 265 names of AML read, nothing run | 22 us | 10 us | 10 us to 14 us | 3.2 ms | 100 us |
| AML made ready to run, and what has to run at the start; once in each start | 150 us |  | 130 us to 210 us | 6.2 ms |  |
| all 38 devices asked what they are, whether they are there and what they use, by running | 460 us | 370 us | 300 us to 500 us | 4.2 ms | 390 us |
| value for off: letters | 6 us | 3.9 us | 3.9 us to 7.5 us | 310 us | 47 us |
| value for off: bytes | 5.8 us | 3.8 us | 3.8 us to 5.2 us | 430 us | 47 us |
| value for off: names, after they have been read | 2 us | 50 ns | 49 ns to 80 ns | 580 us | 610 ns |
| value for off: run, after AML has been started | 1.5 us | 50 ns | 49 ns to 80 ns | 430 us | 690 ns |

- To start AML takes 6 to 7 times as long as to read all names with KVM, and twice as long without. So this is no property of the way alone.
- The wait of 10 ms after INIT alone is more than 10 times all of this together, with KVM.
- This machine has 265 names. Half of the 662 real ones have more than 3,300, and one has 32,639.

## Calling CPUs

| | KVM, first | median | lowest and highest median | without KVM, first | median |
|---|---|---|---|---|---|
| the CPU asked for its own numbers | 64 us | 52 us | 52 us to 60 us | 160 us | 960 ns |
| one CPU, from INIT to its report, 10 ms of wait after INIT | 10 ms | 10 ms | 10 ms to 10 ms | 12 ms | 10 ms |
| the same without the wait | 390 us | 350 us | 340 us to 410 us | 240 us | 220 us |
| the 3 others with one message, from the start message to the last report | 310 us | 320 us | 310 us to 320 us | 350 us | 250 us |
| the 3 others one after the other, the same without the waits | 940 us | 960 us | 950 us to 990 us | 710 us | 710 us |

- The wait after INIT is nearly all of it. With one message for all it is needed once, one after the other once for each CPU.

## PCI

| | KVM, first | median | lowest and highest median | without KVM, first | median |
|---|---|---|---|---|---|
| ports: from bus 0 along the bridges | 1.1 ms | 1.1 ms | 840 us to 1.3 ms | 400 us | 12 us |
| memory: from bus 0 along the bridges | 670 us | 620 us | 510 us to 790 us | 110 us | 21 us |
| ports: from every root that AML names | 1.1 ms | 1.1 ms | 860 us to 1.4 ms | 43 us | 13 us |
| memory: from every root that AML names | 640 us | 630 us | 520 us to 800 us | 23 us | 22 us |
| ports: all buses, functions 1 to 7 only if function 0 says so | 190 ms | 190 ms | 160 ms to 200 ms | 1.1 ms | 1.2 ms |
| memory: all buses, functions 1 to 7 only if function 0 says so | 120 ms | 110 ms | 93 ms to 120 ms | 3.1 ms | 3 ms |
| ports: all buses, all places | 1.5 s | 1.6 s | 1.2 s to 1.6 s | 11 ms | 9.2 ms |
| memory: all buses, all places | 920 ms | 920 ms | 760 ms to 950 ms | 24 ms | 24 ms |
| ports: addresses and sizes of the 4 functions | 3.5 ms | 3.4 ms | 2.7 ms to 3.7 ms | 2.1 ms | 1 ms |
| memory: addresses and sizes of the 4 functions | 2.3 ms | 1.9 ms | 1.6 ms to 2.1 ms | 1.9 ms | 950 us |

- This says nothing about hardware: without KVM the search along the bridges takes 12 us in place of 1.1 ms. Most of the time with KVM is probably the way out of the virtual machine and back at each access, which was not counted.
- With KVM it takes about 0.6 of the time through memory: through ports two accesses are needed for each value. Without KVM memory is the slower one, 1.7 to 2.6 times in the median of a search.
- With KVM all places take about 1,400 to 1,500 times as long as the way along the bridges, and find the same 4.

## Code

Bytes, only the functions that a way needs, with all that they call. What two ways share is in both.

| | code | constants |
|---|---|---|
| tables found | 2,829 | 20 |
| tables found, CPUs in the MADT | 5,021 | 117 |
| tables found, memory window of PCI in the MCFG | 3,446 | 20 |
| tables found, registers in the FADT, DSDT | 4,798 | 30 |
| off: letters | 280 | 0 |
| off: bytes | 1,086 | 240 |
| off: names | 9,599 | 3,832 |
| roots of PCI from the names | 10,603 | 3,864 |
| off and roots from the names | 10,955 | 3,864 |
| off: run | 39,893 | 6,428 |
| names read and AML run, off, roots, any call | 45,717 | 6,684 |
| kernel: CPUs called | 4,802 | 460 |
| kernel: search of PCI, all ways of it | 962 | 0 |
| kernel: search of PCI and base addresses | 2,105 | 0 |
| kernel: registers for off written | 3,839 | 585 |
