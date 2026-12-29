# SPDX-License-Identifier: GPL-2.0-or-later
# Runs inside the toolchain container: ./dev make -C kernel
# Everything that is built goes to build/kernel/ in the root.
OUT := ../build/kernel
CC := clang
LIBRARY := $(wildcard ../src/*.c)
SOURCES := $(wildcard *.c) $(wildcard *.S)
OBJECTS := $(patsubst %,$(OUT)/%.o,$(SOURCES)) $(patsubst ../src/%,$(OUT)/library/%.o,$(LIBRARY))

FLAGS := --target=x86_64-unknown-none-elf -O2 -g -ffreestanding -mno-red-zone -mgeneral-regs-only \
    -mcmodel=kernel -fno-pic -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables \
    -ffunction-sections -fdata-sections -MMD -MP -I../src
WARNINGS := -std=c23 -Wall -Wextra -Wconversion -Wshadow -Wvla -Werror

$(OUT)/kernel.elf: $(OBJECTS) link.ld
	ld.lld -static --gc-sections --fatal-warnings -z max-page-size=4096 -z noexecstack -T link.ld -o $@ $(OBJECTS)

# The makefile is a dependency because the flags are in it.
$(OUT)/%.c.o: %.c Makefile
	@mkdir -p $(@D)
	$(CC) $(FLAGS) $(WARNINGS) -c -o $@ $<

$(OUT)/%.S.o: %.S Makefile
	@mkdir -p $(@D)
	$(CC) $(FLAGS) -c -o $@ $<

$(OUT)/library/%.c.o: ../src/%.c Makefile
	@mkdir -p $(@D)
	$(CC) $(FLAGS) $(WARNINGS) -c -o $@ $<

-include $(OBJECTS:.o=.d)

.PHONY: clean
clean:
	rm -rf $(OUT)
