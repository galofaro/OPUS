CC = clang
LD = x86_64-elf-ld
BUILD = build
KERNEL = $(BUILD)/opus.elf
OBJECTS = $(BUILD)/kernel.o $(BUILD)/keyboard.o $(BUILD)/display.o

CFLAGS = --target=x86_64-unknown-none-elf -std=c11 -O2 -Wall -Wextra \
         -ffreestanding -fno-stack-protector -fno-pic -mcmodel=kernel \
         -mno-red-zone -mgeneral-regs-only -fno-asynchronous-unwind-tables
CFLAGS += -Ivendor/limine-12.11.2/include

.PHONY: all inspect
all: $(KERNEL)

$(BUILD):
	mkdir -p "$@"

$(BUILD)/kernel.o: kernel/kernel.c kernel/keyboard.h kernel/display.h vendor/limine-12.11.2/include/limine.h Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o "$@"

$(BUILD)/display.o: kernel/display.c kernel/display.h vendor/limine-12.11.2/include/limine.h Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o "$@"

$(BUILD)/keyboard.o: kernel/keyboard.c kernel/keyboard.h Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o "$@"

$(KERNEL): $(OBJECTS) kernel/linker.ld Makefile
	$(LD) -m elf_x86_64 -static -z max-page-size=0x1000 \
	    -T kernel/linker.ld -o "$@" $(OBJECTS)

inspect: $(KERNEL)
	file "$(KERNEL)"
	x86_64-elf-readelf -h -l -W "$(KERNEL)"
	x86_64-elf-objdump -d "$(KERNEL)"
