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
- The sources of QEMU 10.0.13 have the [tables of its own machines](https://github.com/qemu/qemu/tree/v10.0.13/tests/data/acpi/x86/q35) as binary files, among them machines with several hundred CPUs and with bridges behind bridges.
- There is a [collection of tables](https://github.com/linuxhw/ACPI) (CC-BY-4.0) of 785 real machines, mostly notebooks and desktops. For 662 of them the bytes of all tables are there, AML too. For the other 123 only the tables that hold data have bytes, and AML is there as source.

What is to be tried and how: [plan.md](docs/plan.md).

## From trying

- PCI in a machine with 10 functions, two of them behind a second root: to follow the bridges from bus 0 asks 71 places and misses these two. To ask all buses, and the functions 1 to 7 only where function 0 says that there are more, asks 8199 places and finds all, as does asking all 65536.

## To repeat

Needs podman, for the machine also `/dev/kvm`.

```sh
git submodule update --init
make check                 # library and its tests, build of the kernel
make boot                  # the kernel in QEMU
tools/boot.sh tcg          # the same without KVM
```

GPL-2.0-or-later.
