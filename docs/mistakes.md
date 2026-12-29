# Mistakes on purpose

A single mistake is put into a copy of the kernel, the machine is started, and the comparison with what QEMU says shows whether anybody would notice. 2026-12-29, commit `6033c74`. All without KVM: some of these kernels have wrong page tables or send INIT to themselves.

`make mistakes`, or `tools/kernel_mistakes.py` with a part of a name to run only some. Each one runs on the machine that has everything, or on the ones that were made for it, until one of them notices.

| Part of the kernel | Mistakes | Noticed | No effect |
|---|---|---|---|
| search on PCI, ports and memory | 24 | 19 | 5 |
| base addresses and sizes | 15 | 8 | 7 |
| calling CPUs, their table, what they report | 22 | 19 | 3 |
| first instructions of a called CPU | 9 | 9 | 0 |
| low memory, registers of devices mapped | 7 | 4 | 3 |
| names in AML | 3 | 2 | 1 |
| off and reset | 8 | 7 | 1 |
| single registers of PCI, for AML | 7 | 6 | 1 |
| what AML may read and write, and waiting | 8 | 8 | 0 |
| running AML, and what is made of the answers | 17 | 15 | 2 |
| all | 120 | 97 | 23 |

- 53 of the 97 are noticed on the machine that has everything, 15 on another one, for example with a CPU that comes late or with a table that is wrong, and 29 on one that runs AML.
- Of these 29, 10 are noticed on the machines with the table written by hand ([own.asl](../tools/own.asl)), and 1 on the one with too little room for values. Whether others would have noticed them was not tried.
- 4 are noticed only because the machine did not come to an end in 40 s: this CPU called too, the number of the called CPU in the wrong byte, that number written after the command, and each CPU of the table called with this one among them.
- One had been in the kernel for real for a while before this commit: the counts are cleared after INIT and not before. No machine noticed, and a CPU was lost now and then. Since then one CPU is called a hundred times in a row.
- Another one showed a weak place beside it: with the value for off taken from the names, nothing had started AML, and the call of `_PTS` followed a null pointer. The call now starts AML by itself or says that it cannot be run.

No effect, and not noticed on the machines that they ran on:

| Mistake | Why nothing changes |
|---|---|
| memory: first bus not taken off | the first bus is 0 on all of these machines |
| search: more functions always | more places are asked, and nobody is there |
| search: last bus left out | nothing is on bus 255 on any of these machines |
| bridges: goes through the buses once only | the firmware gives a bus behind a bridge a higher number than the bus before it |
| bases: old value of the ROM not written back | the firmware has asked the same and left the answer in the register |
| bases: device goes on answering | nobody uses the addresses in between, and QEMU does not mind |
| bases: only one for a bridge | no bridge of QEMU has a second one with 32 bits |
| bases: ROM of a bridge at the place of the others | the bridges of QEMU have no ROM, and what they have at the other place stays 0 |
| bases: size of ports with 32 bits | the devices of QEMU keep all 32 bits of a port |
| bases: ROM is switched on | the device does not answer to memory at that moment |
| bases: host bridge not left alone | the host bridges of QEMU have no base addresses |
| call: first start left out | one is enough for the CPUs of QEMU |
| call: no wait after INIT | the CPUs of QEMU are ready at once |
| each: places that are off left out | nobody comes from there |
| low memory: any kind | the first pages of the map are usable on these machines |
| devices: mapped with caches | QEMU has no caches, and knows by itself what is a device |
| view: kind of the region not looked at | the tables of these machines are all in memory that is mapped |
| names: devices below an If left out | QEMU writes AML for the machine that it is, without an If around a device |
| roots: bus 0 always too | it is the bus of a root on all of these machines |
| off: in one write only | QEMU takes the value and the bit that starts it in one write, too |
| single: memory written with 8 bits instead of 32 | only the lowest byte is changed |
| run: _BBN of a root left out | _CRS names the first bus, too |
| run: off by the names instead | both ways find the same value |

- The reasons follow from how QEMU and these machines are made. Only the two about the ROM were looked at one by one in the machine.
- Some would matter on real hardware: a single start message, no wait after INIT, registers of devices mapped with caches. No machine here can show that.
