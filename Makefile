# SPDX-License-Identifier: GPL-2.0-or-later
.PHONY: check test kernel boot compare mistakes library-mistakes times sizes fuzz clean

# Everything except the virtual machine.
check: test kernel

# The first line gets the tables of QEMU, which are not in this repository, and checks their hashes.
test:
	tests/fetch.sh
	./dev tests/run.sh

# Random input for the library, one minute each with tables, with AML that is read and with AML that is run.
fuzz:
	tests/fetch.sh
	./dev tests/fuzz.sh 60

kernel:
	./dev sh -c 'clang-format --dry-run --Werror kernel/*.c kernel/*.h'
	./dev make -C kernel -j2

# In QEMU with the loader of uefi-elf-loader. Needs /dev/kvm; tools/boot.sh tcg does not.
boot:
	tools/boot.sh kvm

# Machines with different CPUs and devices: what the kernel finds and what QEMU says is there.
compare:
	tools/compare.sh kvm

# Mistakes put into the kernel on purpose, one at a time: does the comparison notice? Never with KVM.
mistakes:
	tools/kernel_mistakes.py

# The same for the library: do its tests notice?
library-mistakes: test
	./dev python3 -I tests/library_mistakes.py

# How long each way takes, over 5 starts, and how much code it needs.
times:
	tools/measure.py kvm

sizes:
	./dev tools/sizes.sh

clean:
	rm -rf build uefi-elf-loader/build/hardware-discovery
