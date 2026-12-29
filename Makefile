# SPDX-License-Identifier: GPL-2.0-or-later
.PHONY: check test kernel boot compare fuzz clean

# Everything except the virtual machine.
check: test kernel

# The first line gets the tables of QEMU, which are not in this repository, and checks their hashes.
test:
	tests/fetch.sh
	./dev tests/run.sh

# Random input for the library, for one minute.
fuzz:
	tests/fetch.sh
	./dev tests/fuzz.sh 60

kernel:
	./dev sh -c 'clang-format --dry-run --Werror kernel/*.c kernel/*.h'
	./dev make -C kernel -j2

# In QEMU with the loader of first-light. Needs /dev/kvm; tools/boot.sh tcg does not.
boot:
	tools/boot.sh kvm

# Machines with different CPUs and devices: what the kernel finds and what QEMU says is there.
compare:
	tools/compare.sh kvm

clean:
	rm -rf build first-light/build/who-is-there
