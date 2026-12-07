# Builds ../app.bin, the dessen app. Needs a dessen checkout whose abi/ matches
# the reader's firmware, and a RISC-V GCC (PlatformIO's toolchain-riscv32-esp).
# app/DESSEN_COMMIT records the dessen commit the shipped app.bin was built against.
#   make DESSEN=../../dessen
DESSEN ?= ../../dessen
RISCV ?= $(HOME)/.platformio/packages/toolchain-riscv32-esp/bin/riscv32-esp-elf-
# Code, data and an 8 KB stack; the reader allocates exactly this much.
CFLAGS = -march=rv32im -mabi=ilp32 -Os -ffreestanding -nostdlib -mno-relax \
         -fno-tree-loop-distribute-patterns -Wall -Wextra -Wno-unused-parameter \
         -I$(DESSEN)/sdk -T $(DESSEN)/sdk/app.ld -Wl,--no-warn-rwx-segments -Wl,--defsym=APP_STACK=8192 -Wl,--defsym=APP_MEM=98304

../app.bin: jnc.c $(DESSEN)/sdk/dessen_calls.h
	@mkdir -p build
	$(RISCV)gcc $(CFLAGS) $(DESSEN)/sdk/crt0.S $(DESSEN)/sdk/rt.c jnc.c -o build/jnc.elf
	$(RISCV)objcopy -O binary build/jnc.elf $@
	@$(RISCV)size build/jnc.elf

test: ../app.bin
	./test/run.sh $(DESSEN)

clean:
	rm -rf build ../app.bin

.PHONY: test clean
