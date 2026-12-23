.DEFAULT_GOAL := all
CC = clang
LD = x86_64-elf-ld
BUILD = build
KERNEL = $(BUILD)/opus.elf
OBJECTS = $(BUILD)/kernel.o $(BUILD)/keyboard.o $(BUILD)/display.o \
	  $(BUILD)/shell.o $(BUILD)/shell_commands.o $(BUILD)/memory.o \
          $(BUILD)/invocation.o $(BUILD)/power.o $(BUILD)/format.o

CFLAGS = --target=x86_64-unknown-none-elf -std=c11 -O2 -Wall -Wextra \
         -ffreestanding -fno-stack-protector -fno-pic -mcmodel=kernel \
         -mno-red-zone -mgeneral-regs-only -fno-asynchronous-unwind-tables
CFLAGS += -Ikernel -Ivendor/limine-12.11.2/include
OBJECTS += $(BUILD)/gdt.o $(BUILD)/gdt_entry.o \
           $(BUILD)/timer_entry.o $(BUILD)/pit.o $(BUILD)/paging.o \
           $(BUILD)/exceptions.o $(BUILD)/exceptions_entry.o $(BUILD)/pic.o
OBJECTS += $(BUILD)/pci.o $(BUILD)/editor.o $(BUILD)/editor_screen.o
$(BUILD)/editor.o $(BUILD)/editor_screen.o: $(BUILD)/%.o: kernel/%.c \
        kernel/editor.h kernel/keyboard.h Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o "$@"
$(BUILD)/editor_screen.o: kernel/display.h kernel/scrin.h kernel/scrin_document.h
$(BUILD)/shell.o: kernel/editor.h
$(BUILD)/keyboard.o: kernel/x86_64/timer.h

# Older direct Make invocations can still select the same capabilities.
OPUS_PCI ?= $(OPUS_TEST_PCI)
OPUS_AHCI_IO ?= $(OPUS_TEST_READ)
OPUS_SCRIN ?= $(OPUS_TEST_SCRIN)
OPUS_SCRIN_GUARD ?= $(OPUS_TEST_SCRIN_GUARD)

# Keep the layout of the AHCI inventory identical in all its readers.
AHCI_USERS = $(BUILD)/ahci.o $(BUILD)/ahci_io.o $(BUILD)/ahci_checks.o \
             $(BUILD)/pci_report.o
ifneq ($(VIGIL_DISK),1)
AHCI_USERS += $(BUILD)/kernel.o
endif
ifeq ($(OPUS_SCRIN),1)
AHCI_USERS += $(BUILD)/shell_commands.o
endif

# These objects share the selected fixture layout and write plan.
SCRIN_SCENARIO = $(BUILD)/ahci_io.o $(BUILD)/pci_report.o \
                 $(BUILD)/scrin_checks.o $(BUILD)/scrin_successor.o \
                 $(BUILD)/scrin_fixtures.o $(BUILD)/scrin_fault.o \
                 $(BUILD)/scrin_plan_check.o

ifeq ($(VIGIL_DISK),1)
ifeq ($(STANDARD_QEMU),1)
ifneq ($(notdir $(BUILD)),qemu)
$(error Keep the QEMU kernel in its own qemu output directory)
endif
override VIGIL_IMAGE := build/storage/f8a/scrin.img
else
override VIGIL_IMAGE := build/storage/f7/vigil.img
ifneq ($(BUILD),build/f7)
$(error Use the isolated build/f7 directory for VIGIL storage)
endif
endif
ifneq ($(OPUS_SCRIN_GUARD)$(SCRIN_PAYLOAD),1)
$(error VIGIL needs independent guarded storage)
endif
$(BUILD)/shell.o $(BUILD)/editor_screen.o $(BUILD)/scrin.o \
$(BUILD)/ahci.o $(BUILD)/ahci_io.o: CFLAGS += -DOPUS_VIGIL_DISK
OBJECTS += $(BUILD)/scrin_document.o $(BUILD)/scrin_alloc.o
$(BUILD)/scrin_document.o $(BUILD)/scrin_alloc.o: $(BUILD)/%.o: kernel/%.c \
        kernel/scrin.h Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o "$@"
$(BUILD)/ahci_io.o $(BUILD)/scrin_document.o $(BUILD)/shell.o: \
    kernel/scrin_document.h
endif
ifeq ($(OPUS_TEST_AHCI_PORTS),1)
ifneq ($(OPUS_TEST_AHCI_REGS),1)
$(error SATA port discovery requires OPUS_TEST_AHCI_REGS=1)
endif
$(AHCI_USERS): CFLAGS += -DOPUS_TEST_AHCI_PORTS
endif
ifeq ($(OPUS_TEST_AHCI_REGS),1)
ifneq ($(OPUS_PCI),1)
$(error AHCI register discovery requires OPUS_PCI=1)
endif
ifneq ($(filter 1 write verify,$(OPUS_AHCI_IO) $(OPUS_SCRIN) \
        $(OPUS_TEST_MISSING) $(F5C)),)
$(error AHCI register discovery cannot include storage I/O)
endif
$(AHCI_USERS): CFLAGS += -DOPUS_TEST_AHCI_REGS
endif
override SCRIN_FAULTS := 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15
ifneq ($(strip $(SCRIN_PAYLOAD)),)
ifneq ($(words $(SCRIN_PAYLOAD)),1)
$(error Select exactly one SCRIN payload mode)
endif
ifneq ($(OPUS_SCRIN_GUARD),1)
$(error SCRIN payload requires the dedicated target checks)
endif
ifeq ($(SCRIN_PAYLOAD),write)
ifneq ($(BUILD),build/f6c-payload-write)
$(error Use the isolated payload write target)
endif
$(SCRIN_SCENARIO): CFLAGS += -DOPUS_TEST_SCRIN_STORE
else ifeq ($(SCRIN_PAYLOAD),verify)
ifneq ($(BUILD),build/f6c-payload-verify)
$(error Use the isolated payload verification target)
endif
else ifneq ($(filter publish empty update delete full fault,$(SCRIN_PAYLOAD)),)
ifeq ($(SCRIN_PAYLOAD),full)
ifneq ($(BUILD),build/f6d-full)
$(error Use the isolated full-disk test)
endif
$(SCRIN_SCENARIO): CFLAGS += -DOPUS_TEST_SCRIN_FULL -DOPUS_TEST_SCRIN_UPDATE
else ifeq ($(SCRIN_PAYLOAD),fault)
ifneq ($(words $(SCRIN_FAULT)),1)
$(error Select a single SCRIN_FAULT from 1 to 15)
endif
ifeq ($(filter $(SCRIN_FAULTS),$(SCRIN_FAULT)),)
$(error Unknown SCRIN_FAULT)
endif
ifneq ($(BUILD),build/f6d-fault-$(SCRIN_FAULT))
$(error Use the isolated fault test)
endif
$(SCRIN_SCENARIO): CFLAGS += -DOPUS_TEST_SCRIN_PUBLISH -DOPUS_TEST_SCRIN_UPDATE
$(SCRIN_SCENARIO) $(BUILD)/scrin.o: CFLAGS += \
          -DOPUS_TEST_SCRIN_FAULT=$(SCRIN_FAULT)
OBJECTS += $(BUILD)/scrin_fault.o
$(BUILD)/pci_report.o: CFLAGS += -Itests
$(BUILD)/pci_report.o: tests/scrin_checks.h tests/scrin_fixtures.h
else
ifneq ($(BUILD),build/f6c-$(SCRIN_PAYLOAD))
$(error Use the isolated publication target)
endif
$(SCRIN_SCENARIO): CFLAGS += -DOPUS_TEST_SCRIN_PUBLISH
endif
OBJECTS += $(BUILD)/scrin_successor.o
else ifneq ($(filter published empty-verify update-verify delete-verify,$(SCRIN_PAYLOAD)),)
ifneq ($(BUILD),build/f6c-$(SCRIN_PAYLOAD))
$(error Use the isolated publication verifier)
endif
$(SCRIN_SCENARIO): CFLAGS += -DOPUS_TEST_SCRIN_PUBLISHED
else
$(error Invalid SCRIN payload mode)
endif
ifneq ($(filter empty empty-verify,$(SCRIN_PAYLOAD)),)
$(SCRIN_SCENARIO): CFLAGS += -DOPUS_TEST_SCRIN_EMPTY
else ifneq ($(filter update update-verify,$(SCRIN_PAYLOAD)),)
$(SCRIN_SCENARIO): CFLAGS += -DOPUS_TEST_SCRIN_UPDATE
else ifneq ($(filter delete delete-verify,$(SCRIN_PAYLOAD)),)
$(SCRIN_SCENARIO): CFLAGS += -DOPUS_TEST_SCRIN_DELETE
endif
$(SCRIN_SCENARIO) $(BUILD)/scrin.o: CFLAGS += -DOPUS_TEST_SCRIN_PAYLOAD
OBJECTS += $(BUILD)/scrin_alloc.o $(BUILD)/scrin_fixtures.o
$(BUILD)/scrin_alloc.o: kernel/scrin_alloc.c kernel/scrin.h Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o "$@"
endif
ifeq ($(OPUS_SCRIN_GUARD),1)
ifneq ($(OPUS_PCI)$(OPUS_AHCI_IO)$(OPUS_SCRIN),111)
$(error SCRIN preflight requires PCI, AHCI I/O and SCRIN)
endif
ifneq ($(strip $(F5C) $(filter 1,$(OPUS_TEST_MISSING) $(OPUS_TEST_SCRIN_PLAN) \
        $(OPUS_TEST_SCRIN_REOPEN) $(OPUS_TEST_SCRIN_BOUNDARY) \
        $(OPUS_TEST_SCRIN_SUCCESSOR))),)
$(error SCRIN preflight cannot share a storage diagnostic)
endif
$(BUILD)/scrin.o $(BUILD)/scrin_checks.o \
$(BUILD)/ahci_io.o $(BUILD)/pci_report.o: CFLAGS += -DOPUS_SCRIN_GUARD
$(BUILD)/scrin.o: kernel/scrin_target.h
endif
ifeq ($(OPUS_PCI), 1)
$(AHCI_USERS): CFLAGS += -DOPUS_PCI
OBJECTS += $(BUILD)/ahci.o
ifneq ($(VIGIL_DISK),1)
OBJECTS += $(BUILD)/pci_report.o
$(BUILD)/kernel.o $(BUILD)/shell.o: CFLAGS += -DOPUS_TEST_PCI_REPORT
$(BUILD)/kernel.o: kernel/x86_64/ahci.h kernel/x86_64/pci.h
$(BUILD)/shell.o: CFLAGS += -Itests/x86_64
$(BUILD)/shell.o: tests/x86_64/pci_report.h kernel/format.h
$(BUILD)/pci_report.o: tests/x86_64/pci_report.c tests/x86_64/pci_report.h \
        tests/x86_64/storage_selection.h kernel/format.h \
        kernel/x86_64/ahci.h kernel/x86_64/pci.h Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o "$@"
endif
ifeq ($(OPUS_AHCI_IO), 1)
$(AHCI_USERS): CFLAGS += -DOPUS_AHCI_IO
OBJECTS += $(BUILD)/ahci_io.o
ifeq ($(OPUS_SCRIN),1)
$(AHCI_USERS) $(BUILD)/shell.o $(BUILD)/diagnostic_commands.o: \
    CFLAGS += -DOPUS_SCRIN
ifneq ($(VIGIL_DISK),1)
OBJECTS += $(BUILD)/scrin_checks.o
$(BUILD)/ahci_io.o: CFLAGS += -Itests
$(BUILD)/ahci_io.o: tests/scrin_checks.h tests/scrin_fixtures.h
$(BUILD)/scrin_checks.o $(BUILD)/scrin_plan_check.o $(BUILD)/scrin_fault.o \
$(BUILD)/scrin_successor.o: tests/scrin_checks.h
$(BUILD)/scrin_%.o: tests/scrin_%.c tests/scrin_fixtures.h \
        kernel/scrin.h Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o "$@"
endif
ifeq ($(OPUS_TEST_SCRIN_PLAN),1)
ifneq ($(filter 1,$(OPUS_TEST_SCRIN_REOPEN) $(OPUS_TEST_SCRIN_BOUNDARY)),)
$(error SCRIN planning needs its own diagnostic)
endif
$(SCRIN_SCENARIO): CFLAGS += -DOPUS_TEST_SCRIN_PLAN
OBJECTS += $(BUILD)/scrin_alloc.o $(BUILD)/scrin_plan_check.o
ifeq ($(OPUS_TEST_SCRIN_SUCCESSOR),1)
$(SCRIN_SCENARIO) $(BUILD)/scrin.o: CFLAGS += -DOPUS_TEST_SCRIN_SUCCESSOR
OBJECTS += $(BUILD)/scrin_successor.o
endif
$(BUILD)/scrin_alloc.o: kernel/scrin_alloc.c kernel/scrin.h Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o "$@"
endif
ifeq ($(OPUS_TEST_SCRIN_REOPEN),1)
$(AHCI_USERS) $(BUILD)/scrin_checks.o: CFLAGS += -DOPUS_TEST_SCRIN_REOPEN
OBJECTS += $(BUILD)/ahci_checks.o
$(BUILD)/ahci.o: CFLAGS += -Itests/x86_64
$(BUILD)/ahci.o: tests/x86_64/ahci_checks.h
$(BUILD)/ahci_checks.o: kernel/memory.h
ifeq ($(OPUS_TEST_SCRIN_BOUNDARY),1)
$(BUILD)/ahci_checks.o $(SCRIN_SCENARIO): CFLAGS += -DOPUS_TEST_SCRIN_BOUNDARY
endif
endif
OBJECTS += $(BUILD)/scrin.o
$(BUILD)/scrin.o: kernel/scrin.c kernel/scrin.h Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o "$@"
$(AHCI_USERS) $(BUILD)/shell.o $(BUILD)/diagnostic_commands.o: kernel/scrin.h
$(BUILD)/shell_commands.o: kernel/x86_64/ahci.h kernel/x86_64/pci.h
endif
ifeq ($(OPUS_TEST_MISSING), 1)
$(BUILD)/pci_report.o: CFLAGS += -DOPUS_TEST_MISSING
endif
ifneq ($(OPUS_SCRIN),1)
$(BUILD)/ahci_io.o: CFLAGS += -Itests/x86_64
$(BUILD)/ahci_io.o: tests/x86_64/ahci_checks.h
OBJECTS += $(BUILD)/ahci_checks.o
endif
$(BUILD)/ahci_checks.o: tests/x86_64/ahci_checks.c tests/x86_64/ahci_checks.h \
        kernel/x86_64/ahci.h kernel/x86_64/pci.h Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o "$@"
ifeq ($(F5C),write)
$(BUILD)/ahci_checks.o $(BUILD)/ahci_io.o $(BUILD)/pci_report.o: \
    CFLAGS += -DOPUS_TEST_WRITE
else ifeq ($(F5C),verify)
$(BUILD)/ahci_checks.o $(BUILD)/pci_report.o: CFLAGS += -DOPUS_TEST_VERIFY
endif
endif
endif
ifeq ($(OPUS_TEST_UNEXPECTED), 1)
$(BUILD)/fault_triggers.o: CFLAGS += -DOPUS_TEST_UNEXPECTED
endif
ifeq ($(OPUS_TEST_UD2), 1)
$(BUILD)/fault_triggers.o: CFLAGS += -DOPUS_TEST_UD2
endif
ifeq ($(OPUS_TEST_DF), 1)
$(BUILD)/fault_triggers.o: CFLAGS += -DOPUS_TEST_DF
endif
ifeq ($(OPUS_TEST_PF), 1)
$(BUILD)/fault_triggers.o $(BUILD)/diagnostic_commands.o: CFLAGS += -DOPUS_TEST_PF
endif
ifeq ($(OPUS_TEST_GP), 1)
$(BUILD)/fault_triggers.o $(BUILD)/diagnostic_commands.o: CFLAGS += -DOPUS_TEST_GP
endif
BOOT_FAULTS = $(filter 1,$(OPUS_TEST_DF) $(OPUS_TEST_UNEXPECTED) $(OPUS_TEST_UD2))
ifneq ($(BOOT_FAULTS),)
$(BUILD)/kernel.o $(BUILD)/fault_triggers.o: CFLAGS += -DOPUS_TEST_BOOT_FAULT
$(BUILD)/kernel.o: CFLAGS += -Itests/x86_64
$(BUILD)/kernel.o: tests/x86_64/fault_triggers.h
endif
ifneq ($(filter 1,$(OPUS_TEST_PF) $(OPUS_TEST_GP)),)
$(BUILD)/diagnostic_commands.o: CFLAGS += -Itests/x86_64
$(BUILD)/diagnostic_commands.o: tests/x86_64/fault_triggers.h
endif
ifneq ($(filter 1,$(BOOT_FAULTS) $(OPUS_TEST_PF) $(OPUS_TEST_GP)),)
OBJECTS += $(BUILD)/fault_triggers.o
$(BUILD)/fault_triggers.o: tests/x86_64/fault_triggers.c \
        tests/x86_64/fault_triggers.h Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o "$@"
endif

ifeq ($(OPUS_TEST_PAGING), 1)
$(BUILD)/paging.o: CFLAGS += -Itests/x86_64
$(BUILD)/paging.o: tests/x86_64/paging_access.h
$(BUILD)/paging.o $(BUILD)/diagnostic_commands.o: \
    CFLAGS += -DOPUS_TEST_PAGING
OBJECTS += $(BUILD)/paging_checks.o
$(BUILD)/diagnostic_commands.o: CFLAGS += -Itests/x86_64
$(BUILD)/diagnostic_commands.o: tests/x86_64/paging_checks.h
$(BUILD)/paging_checks.o: tests/x86_64/paging_checks.c \
        tests/x86_64/paging_checks.h tests/x86_64/paging_access.h kernel/format.h \
        Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o "$@"
endif
ifeq ($(OPUS_TEST_MEMMAP), 1)
$(BUILD)/memory.o $(BUILD)/shell.o $(BUILD)/shell_commands.o \
$(BUILD)/diagnostic_commands.o: CFLAGS += -DOPUS_TEST_MEMMAP
OBJECTS += $(BUILD)/memory_checks.o
$(BUILD)/memory.o $(BUILD)/diagnostic_commands.o: CFLAGS += -Itests
$(BUILD)/memory.o $(BUILD)/diagnostic_commands.o: tests/memory_access.h
$(BUILD)/diagnostic_commands.o: tests/memory_checks.h kernel/memory.h
$(BUILD)/memory_checks.o: tests/memory_checks.c tests/memory_checks.h \
        tests/memory_access.h kernel/memory.h \
        vendor/limine-12.11.2/include/limine.h Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o "$@"
endif

ifneq ($(filter 1,$(OPUS_TEST_MEMMAP) $(OPUS_TEST_PAGING) \
                  $(OPUS_TEST_PF) $(OPUS_TEST_GP)),)
OBJECTS += $(BUILD)/diagnostic_commands.o
$(BUILD)/shell_commands.o: CFLAGS += -DOPUS_DIAGNOSTIC_COMMANDS -Itests/shell
$(BUILD)/shell_commands.o: tests/shell/diagnostic_commands.h
$(BUILD)/diagnostic_commands.o: tests/shell/diagnostic_commands.c \
        tests/shell/diagnostic_commands.h kernel/shell_commands.h \
        kernel/format.h Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o "$@"
endif

.PHONY: all inspect
all: $(KERNEL)

$(BUILD):
	mkdir -p "$@"

$(BUILD)/kernel.o: kernel/kernel.c kernel/shell.h kernel/display.h \
	kernel/memory.h kernel/x86_64/exceptions.h kernel/x86_64/pic.h \
	kernel/x86_64/pit.h kernel/invocation.h \
	vendor/limine-12.11.2/include/limine.h Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o "$@"

$(BUILD)/invocation.o: kernel/invocation.c kernel/invocation.h \
	kernel/display.h kernel/x86_64/timer.h Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o "$@"

$(BUILD)/display.o: kernel/display.c kernel/display.h \
	vendor/limine-12.11.2/include/limine.h Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o "$@"

$(BUILD)/keyboard.o: kernel/keyboard.c kernel/keyboard.h Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o "$@"

$(BUILD)/power.o: kernel/x86_64/power.c kernel/x86_64/power.h \
	kernel/x86_64/pci.h \
	kernel/x86_64/timer.h Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o "$@"

$(BUILD)/shell.o: kernel/shell.c kernel/shell.h kernel/shell_commands.h \
	kernel/display.h kernel/keyboard.h kernel/x86_64/power.h Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o "$@"

$(BUILD)/format.o: kernel/format.c kernel/format.h Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o "$@"

$(BUILD)/shell_commands.o: kernel/format.h
$(BUILD)/shell_commands.o: kernel/shell_commands.c kernel/shell_commands.h \
	kernel/display.h kernel/memory.h kernel/version.h \
	kernel/x86_64/exceptions.h Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o "$@"

$(BUILD)/memory.o: kernel/memory.c kernel/memory.h \
	vendor/limine-12.11.2/include/limine.h Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o "$@"

$(BUILD)/paging.o: kernel/x86_64/paging.c kernel/x86_64/paging.h \
	kernel/memory.h Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o "$@"

$(BUILD)/timer_entry.o: kernel/x86_64/timer_entry.S kernel/x86_64/pic.h Makefile | $(BUILD)
	$(CC) --target=x86_64-unknown-none-elf -c $< -o "$@"

$(BUILD)/pit.o: kernel/x86_64/pit.c kernel/x86_64/pit.h Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o "$@"

$(BUILD)/pci.o: kernel/x86_64/pci.c kernel/x86_64/pci.h Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o "$@"

$(BUILD)/ahci.o: kernel/x86_64/ahci.c kernel/x86_64/ahci.h \
    kernel/x86_64/pci.h kernel/x86_64/paging.h Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o "$@"

$(BUILD)/ahci_io.o: kernel/x86_64/ahci_io.c kernel/x86_64/ahci.h \
    kernel/x86_64/pci.h kernel/memory.h Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o "$@"

$(BUILD)/pic.o: kernel/x86_64/pic.c kernel/x86_64/pic.h \
	kernel/x86_64/exceptions.h kernel/x86_64/paging.h Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o "$@"

$(BUILD)/gdt.o: kernel/x86_64/gdt.c kernel/x86_64/gdt.h Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o "$@"

$(BUILD)/gdt_entry.o: kernel/x86_64/gdt_entry.S kernel/x86_64/gdt.h Makefile | $(BUILD)
	$(CC) --target=x86_64-unknown-none-elf -c $< -o "$@"

$(BUILD)/exceptions.o: kernel/x86_64/exceptions.c kernel/x86_64/exceptions.h \
	kernel/x86_64/gdt.h kernel/display.h Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o "$@"

$(BUILD)/exceptions_entry.o: kernel/x86_64/exceptions_entry.S kernel/x86_64/exceptions.h \
	kernel/x86_64/pic.h Makefile | $(BUILD)
	$(CC) --target=x86_64-unknown-none-elf -c $< -o "$@"

$(KERNEL): $(OBJECTS) kernel/linker.ld Makefile
	$(LD) -m elf_x86_64 -static -z max-page-size=0x1000 \
	    -T kernel/linker.ld -o "$@" $(OBJECTS)

inspect: $(KERNEL)
	file "$(KERNEL)"
	x86_64-elf-readelf -h -l -W "$(KERNEL)"
	x86_64-elf-objdump -d "$(KERNEL)"

# QEMU-only loader: reduce Limine's UEFI firmware reservation from 64 MiB to 8 MiB.
STOCK_EFI = vendor/limine-12.11.2/limine-binary/BOOTX64.EFI
STOCK_EFI_SHA256 = 510bc6703c61dd4b5b0d88c322888e5288feefa56ec88c7a1a13e5d6d841df17
QEMU_64M_EFI_SHA256 = a77fac4c397b42377e8a2dba8178747e81ad821f15a0500f7ce84c4eb58177b4

$(BUILD)/BOOTX64-64M.EFI: $(STOCK_EFI) Makefile | $(BUILD)
	printf '%s  %s\n' "$(STOCK_EFI_SHA256)" "$<" | shasum -a 256 -c -
	cp "$<" "$@.tmp"
	printf '\010' | dd of="$@.tmp" bs=1 seek=$$((0x3588a)) conv=notrunc
	printf '%s  %s\n' "$(QEMU_64M_EFI_SHA256)" "$@.tmp" | shasum -a 256 -c -
	mv "$@.tmp" "$@"

$(BUILD)/opus-64m.img: $(BUILD)/BOOTX64-64M.EFI $(KERNEL) limine.conf Makefile | $(BUILD)
	mformat -C -F -T 131072 -h 16 -s 63 -c 1 -v OPUS -i "$@.tmp" ::
	mmd -i "$@.tmp" ::/EFI
	mmd -i "$@.tmp" ::/EFI/BOOT
	mmd -i "$@.tmp" ::/boot
	mcopy -i "$@.tmp" "$(BUILD)/BOOTX64-64M.EFI" ::/EFI/BOOT/BOOTX64.EFI
	mcopy -i "$@.tmp" "$(KERNEL)" ::/boot/opus.elf
	mcopy -i "$@.tmp" limine.conf ::/limine.conf
	mv "$@.tmp" "$@"

QEMU_FIRMWARE_DIR ?= $(shell brew --prefix qemu)/share/qemu

$(BUILD)/scrin: tools/scrin.c kernel/scrin_target.h Makefile | $(BUILD)
	$(CC) -std=c11 -Wall -Wextra -Wpedantic $< -o "$@"

$(BUILD)/scrin-check: tools/scrin_check.c kernel/scrin.c kernel/scrin.h \
                      Makefile | $(BUILD)
	$(CC) -std=c11 -Wall -Wextra -Wpedantic -Ikernel \
	    tools/scrin_check.c kernel/scrin.c -o "$@"

SCRIN_IMAGE ?= build/storage/f6b/prepared.img
.PHONY: scrin-tools scrin-kernel run-64m-scrin
scrin-tools: $(BUILD)/scrin $(BUILD)/scrin-check

.PHONY: check-scrin
check-scrin: scrin-tools
	"$(BUILD)/scrin" --self-test
	@set -e; dir=$$(mktemp -d "$(BUILD)/scrin-tests.XXXXXX"); \
	echo "SCRIN fixtures in $$dir"; \
	while read -r kind status expected; do \
	    image="$$dir/$$kind.img"; result="$$dir/$$kind.log"; \
	    "$(BUILD)/scrin" --fixture "$$kind" "$$image" >/dev/null; \
	    shasum -a 256 "$$image" > "$$dir/before.sha"; \
	    actual=0; "$(BUILD)/scrin-check" "$$image" > "$$result" || actual=$$?; \
	    shasum -a 256 -c "$$dir/before.sha" >/dev/null; \
	    if [ "$$actual" != "$$status" ] || ! grep -Fxq "$$expected" "$$result"; then \
	        echo "Unexpected $$kind result ($$actual)"; cat "$$result"; exit 1; \
	    fi; \
	    if [ "$$kind" = boundary ]; then \
	        grep -Fxq 'Empty.txt 0 BYTES' "$$result"; \
	    fi; \
	    if [ "$$kind" = prepared ] || [ "$$kind" = boundary ]; then \
	        grep -Fxq 'Welcome.txt 14 BYTES' "$$result"; \
	        grep -Fxq 'WELCOME.TXT ID 1' "$$result"; \
	    fi; \
	    echo "$$kind OK"; \
	done < tools/scrin_cases.txt

scrin-kernel:
	$(MAKE) BUILD="$(BUILD)/f6b" OPUS_PCI=1 OPUS_AHCI_IO=1 \
	    OPUS_SCRIN=1 F5C= "$(BUILD)/f6b/opus-64m.img"

# The IDE device requires a writable backend. Isolate both disks in snapshots.
run-64m-scrin:
	$(MAKE) BUILD="$(BUILD)/f6b" OPUS_PCI=1 OPUS_AHCI_IO=1 \
	    OPUS_SCRIN=1 F5C= boot-64m

# Plan against two different generations without enabling ATA writes.
SCRIN_PLAN_BUILD = $(BUILD)/f6c-plan
SCRIN_PLAN_FLAGS = OPUS_PCI=1 OPUS_AHCI_IO=1 OPUS_SCRIN=1 \
                   OPUS_TEST_SCRIN_PLAN=1 F5C=
.PHONY: scrin-plan-kernel run-64m-scrin-plan
scrin-plan-kernel:
	$(MAKE) -B BUILD="$(SCRIN_PLAN_BUILD)" $(SCRIN_PLAN_FLAGS) \
	    "$(SCRIN_PLAN_BUILD)/opus-64m.img"

run-64m-scrin-plan:
	$(MAKE) -B BUILD="$(SCRIN_PLAN_BUILD)" $(SCRIN_PLAN_FLAGS) \
	    SCRIN_IMAGE="$(BUILD)/storage/f6c/allocation.img" boot-64m

# Stage a successor in RAM over the same read-only allocation fixture.
SCRIN_NEXT_BUILD = $(BUILD)/f6c-successor
SCRIN_NEXT_FLAGS = $(SCRIN_PLAN_FLAGS) OPUS_TEST_SCRIN_SUCCESSOR=1
.PHONY: scrin-successor-kernel run-64m-scrin-successor
scrin-successor-kernel:
	$(MAKE) -B BUILD="$(SCRIN_NEXT_BUILD)" $(SCRIN_NEXT_FLAGS) \
	    "$(SCRIN_NEXT_BUILD)/opus-64m.img"

run-64m-scrin-successor:
	$(MAKE) -B BUILD="$(SCRIN_NEXT_BUILD)" $(SCRIN_NEXT_FLAGS) \
	    SCRIN_IMAGE="$(BUILD)/storage/f6c/allocation.img" boot-64m

# Two independent read-only visits. Keep both drives in snapshots.
SCRIN_REOPEN_BUILD = $(BUILD)/f6c-reopen
SCRIN_REOPEN_FLAGS = OPUS_PCI=1 OPUS_AHCI_IO=1 OPUS_SCRIN=1 \
                     OPUS_TEST_SCRIN_REOPEN=1 F5C=
.PHONY: scrin-reopen-kernel run-64m-scrin-reopen
scrin-reopen-kernel:
	$(MAKE) -B BUILD="$(SCRIN_REOPEN_BUILD)" $(SCRIN_REOPEN_FLAGS) \
	    "$(SCRIN_REOPEN_BUILD)/opus-64m.img"

run-64m-scrin-reopen:
	$(MAKE) -B BUILD="$(SCRIN_REOPEN_BUILD)" $(SCRIN_REOPEN_FLAGS) \
	    SCRIN_IMAGE="$(BUILD)/storage/f6c/working.img" boot-64m

# Use a separate image for the empty and two-block file checks.
SCRIN_BOUNDARY_BUILD = $(BUILD)/f6c-boundary
SCRIN_BOUNDARY_FLAGS = $(SCRIN_REOPEN_FLAGS) OPUS_TEST_SCRIN_BOUNDARY=1
.PHONY: scrin-boundary-kernel run-64m-scrin-boundary
scrin-boundary-kernel:
	$(MAKE) -B BUILD="$(SCRIN_BOUNDARY_BUILD)" $(SCRIN_BOUNDARY_FLAGS) \
	    "$(SCRIN_BOUNDARY_BUILD)/opus-64m.img"

run-64m-scrin-boundary:
	$(MAKE) -B BUILD="$(SCRIN_BOUNDARY_BUILD)" $(SCRIN_BOUNDARY_FLAGS) \
	    SCRIN_IMAGE="$(BUILD)/storage/f6c/boundary.img" boot-64m

# Preflight and payload diagnostics share the dedicated device identity.
SCRIN_GUARD_BUILD = $(BUILD)/f6c-guard
SCRIN_GUARD_FLAGS = OPUS_PCI=1 OPUS_AHCI_IO=1 OPUS_SCRIN=1 \
                    OPUS_SCRIN_GUARD=1
.PHONY: scrin-guard-kernel run-64m-scrin-guard check-scrin-target
scrin-guard-kernel:
	$(MAKE) -B BUILD="$(SCRIN_GUARD_BUILD)" $(SCRIN_GUARD_FLAGS) \
	    "$(SCRIN_GUARD_BUILD)/opus-64m.img"

run-64m-scrin-guard:
	$(MAKE) -B BUILD="$(SCRIN_GUARD_BUILD)" $(SCRIN_GUARD_FLAGS) boot-64m

override SCRIN_RETRY_FILE := build/storage/f6d/retry.img
.PHONY: run-64m-scrin-fault check-scrin-retry
run-64m-scrin-fault:
	$(MAKE) -B BUILD=build/f6d-fault-$(SCRIN_FAULT) $(SCRIN_GUARD_FLAGS) \
	    SCRIN_PAYLOAD=fault boot-64m
	$(MAKE) check-scrin-retry

check-scrin-retry:
	@test -f "$(SCRIN_RETRY_FILE)" && test ! -L "$(SCRIN_RETRY_FILE)"
	printf '%s  %s\n' \
	    fae7dc25ad4d47d5955d931bc205cd7cccc26a3c034ef9f6f251811b29de8aa4 \
	    "$(SCRIN_RETRY_FILE)" | shasum -a 256 -c -

override SCRIN_FULL_FILE := build/storage/f6d/full.img
.PHONY: run-64m-scrin-full check-scrin-full
run-64m-scrin-full:
	$(MAKE) -B BUILD=build/f6d-full $(SCRIN_GUARD_FLAGS) \
	    SCRIN_PAYLOAD=full boot-64m
	$(MAKE) check-scrin-full

check-scrin-full:
	@test -f "$(SCRIN_FULL_FILE)" && test ! -L "$(SCRIN_FULL_FILE)"
	printf '%s  %s\n' \
	    5e888649186214043777ce2d14aa1a90e4799d7db7f0d2524bd470540351f210 \
	    "$(SCRIN_FULL_FILE)" | shasum -a 256 -c -

override SCRIN_RW_FILE := build/storage/f6c/writable.img
.PHONY: run-64m-scrin-payload run-64m-scrin-payload-verify check-scrin-payload
run-64m-scrin-payload:
	$(MAKE) -B BUILD=build/f6c-payload-write $(SCRIN_GUARD_FLAGS) \
	    SCRIN_PAYLOAD=write boot-64m
	$(MAKE) check-scrin-payload

run-64m-scrin-payload-verify:
	$(MAKE) -B BUILD=build/f6c-payload-verify $(SCRIN_GUARD_FLAGS) \
	    SCRIN_PAYLOAD=verify boot-64m

.PHONY: run-64m-scrin-publish run-64m-scrin-published check-scrin-published
run-64m-scrin-publish:
	$(MAKE) -B BUILD=build/f6c-publish $(SCRIN_GUARD_FLAGS) SCRIN_PAYLOAD=publish boot-64m
	$(MAKE) check-scrin-published

run-64m-scrin-published:
	$(MAKE) -B BUILD=build/f6c-published $(SCRIN_GUARD_FLAGS) SCRIN_PAYLOAD=published boot-64m

check-scrin-published: check-scrin-file
	printf '%s  %s\n' \
	    7ee21fe5c1968a3aca2a2ed1702daa92fe99eb05b69cbff3c915ed9b47e92a76 \
	    "$(SCRIN_RW_FILE)" | shasum -a 256 -c -

.PHONY: run-64m-scrin-empty run-64m-scrin-empty-verify check-scrin-empty
run-64m-scrin-empty:
	$(MAKE) -B BUILD=build/f6c-empty $(SCRIN_GUARD_FLAGS) SCRIN_PAYLOAD=empty boot-64m
	$(MAKE) check-scrin-empty

run-64m-scrin-empty-verify:
	$(MAKE) -B BUILD=build/f6c-empty-verify $(SCRIN_GUARD_FLAGS) \
	    SCRIN_PAYLOAD=empty-verify boot-64m

check-scrin-empty: check-scrin-file
	printf '%s  %s\n' \
	    fae7dc25ad4d47d5955d931bc205cd7cccc26a3c034ef9f6f251811b29de8aa4 \
	    "$(SCRIN_RW_FILE)" | shasum -a 256 -c -

.PHONY: run-64m-scrin-update run-64m-scrin-update-verify check-scrin-update
run-64m-scrin-update:
	$(MAKE) -B BUILD=build/f6c-update $(SCRIN_GUARD_FLAGS) \
	    SCRIN_PAYLOAD=update boot-64m
	$(MAKE) check-scrin-update

run-64m-scrin-update-verify:
	$(MAKE) -B BUILD=build/f6c-update-verify $(SCRIN_GUARD_FLAGS) \
	    SCRIN_PAYLOAD=update-verify boot-64m

check-scrin-update: check-scrin-file
	printf '%s  %s\n' \
	    6bc5d570a2130ba3d514af98e5ca2bd72df47878cbb92b8ace64aba03a86954b \
	    "$(SCRIN_RW_FILE)" | shasum -a 256 -c -

.PHONY: run-64m-scrin-delete run-64m-scrin-delete-verify check-scrin-delete
run-64m-scrin-delete:
	$(MAKE) -B BUILD=build/f6c-delete $(SCRIN_GUARD_FLAGS) \
	    SCRIN_PAYLOAD=delete boot-64m
	$(MAKE) check-scrin-delete

run-64m-scrin-delete-verify:
	$(MAKE) -B BUILD=build/f6c-delete-verify $(SCRIN_GUARD_FLAGS) \
	    SCRIN_PAYLOAD=delete-verify boot-64m

check-scrin-delete: check-scrin-file
	printf '%s  %s\n' \
	    8825b69d84d42fe681ba676e50c51f1676625fd5e32ab1742fb2bd5dc8eced0e \
	    "$(SCRIN_RW_FILE)" | shasum -a 256 -c -

.PHONY: check-scrin-file
check-scrin-file:
	@set -e; for item in build build/storage build/storage/f6c "$(SCRIN_RW_FILE)"; do \
	    test ! -L "$$item" || { echo "Refusing symlink $$item"; exit 1; }; \
	done; \
	test -f "$(SCRIN_RW_FILE)" && test -w "$(SCRIN_RW_FILE)" && \
	test "$$(stat -f '%l:%z' "$(SCRIN_RW_FILE)")" = "1:67108864" || \
	    { echo "Expected a dedicated writable 64 MiB regular file"; exit 1; }
check-scrin-target: check-scrin-file
	printf '%s  %s\n' \
	    daf259c26b4d411b3c723a0b118321d62707b32cfbca441616533fdccf32c597 \
	    "$(SCRIN_RW_FILE)" | shasum -a 256 -c -

# Expected full image derived independently from the two host fixtures.
check-scrin-payload: check-scrin-file
	printf '%s  %s\n' \
	    48b3f6a0150ed25310ed5f4fa7ebfc87c056eb1792bba89893b13a93e418d314 \
	    "$(SCRIN_RW_FILE)" | shasum -a 256 -c -

ifeq ($(VIGIL_DISK),1)
boot-64m: | check-vigil-image
override QEMU_STORAGE = -drive "if=none,id=scrin,format=raw,file=$(VIGIL_IMAGE)" \
               -device ide-hd,drive=scrin,bus=ide.1,serial=OPUS-SCRIN-RW
else ifeq ($(SCRIN_PAYLOAD),fault)
boot-64m: | check-scrin-retry
override QEMU_STORAGE = -drive "if=none,id=scrin,format=raw,snapshot=on,file=$(SCRIN_RETRY_FILE)" \
               -device ide-hd,drive=scrin,bus=ide.1,serial=OPUS-SCRIN-RW
else ifeq ($(SCRIN_PAYLOAD),full)
boot-64m: | check-scrin-full
override QEMU_STORAGE = -drive "if=none,id=scrin,format=raw,snapshot=on,file=$(SCRIN_FULL_FILE)" \
               -device ide-hd,drive=scrin,bus=ide.1,serial=OPUS-SCRIN-RW
else ifeq ($(OPUS_SCRIN_GUARD),1)
ifneq ($(filter published empty,$(SCRIN_PAYLOAD)),)
boot-64m: | check-scrin-published
else ifneq ($(filter publish verify,$(SCRIN_PAYLOAD)),)
boot-64m: | check-scrin-payload
else ifneq ($(filter empty-verify update,$(SCRIN_PAYLOAD)),)
boot-64m: | check-scrin-empty
else ifneq ($(filter update-verify delete,$(SCRIN_PAYLOAD)),)
boot-64m: | check-scrin-update
else ifeq ($(SCRIN_PAYLOAD),delete-verify)
boot-64m: | check-scrin-delete
else
boot-64m: | check-scrin-target
endif
ifneq ($(filter verify published empty-verify update-verify delete-verify,$(SCRIN_PAYLOAD)),)
override QEMU_STORAGE = -drive "if=none,id=scrin,format=raw,snapshot=on,file=$(SCRIN_RW_FILE)" \
               -device ide-hd,drive=scrin,bus=ide.1,serial=OPUS-SCRIN-RW
else
override QEMU_STORAGE = -drive "if=none,id=scrin,format=raw,file=$(SCRIN_RW_FILE)" \
               -device ide-hd,drive=scrin,bus=ide.1,serial=OPUS-SCRIN-RW
endif
else ifeq ($(OPUS_SCRIN),1)
QEMU_STORAGE = -drive "if=none,id=scrin,format=raw,snapshot=on,file=$(SCRIN_IMAGE)" \
               -device ide-hd,drive=scrin,bus=ide.1,serial=OPUS-SCRIN
endif

STORAGE_IMAGE = build/storage/opus-data.img
ifneq ($(filter write verify,$(F5C)),)
override STORAGE_IMAGE = build/storage/f5c/opus-data.img
endif
STORAGE_DRIVE = -drive "if=none,id=opusdata,format=raw,file=$(STORAGE_IMAGE)" \
                -device ide-hd,drive=opusdata,bus=ide.1,serial=OPUS-DATA

.PHONY: check-format
check-format: | $(BUILD)
	$(CC) -std=c11 -Wall -Wextra -Wpedantic -Ikernel tests/host/format_check.c \
	    kernel/format.c -o "$(BUILD)/format-check"
	"$(BUILD)/format-check"

.PHONY: check-vigil
check-vigil: $(BUILD)/scrin
	$(CC) -std=c11 -Wall -Wextra -Wpedantic -Ikernel tools/editor_check.c \
	    kernel/editor.c -o "$(BUILD)/editor-check"
	"$(BUILD)/editor-check"
	$(CC) -std=c11 -Wall -Wextra -Wpedantic -Ikernel -DOPUS_VIGIL_DISK \
	    -DOPUS_SCRIN_GUARD tools/document_check.c kernel/scrin.c \
	    kernel/scrin_alloc.c kernel/scrin_document.c -o "$(BUILD)/document-check"
	@set -e; dir=$$(mktemp -d "$(BUILD)/vigil-tests.XXXXXX"); \
	"$<" --fixture writable "$$dir/writable.img" >/dev/null; \
	"$<" --fixture full "$$dir/full.img" >/dev/null; \
	"$<" --fixture read-only-root "$$dir/root.img" >/dev/null; \
	"$(BUILD)/document-check" "$$dir/writable.img" "$$dir/full.img" "$$dir/root.img"

# The ordinary QEMU kernel has guarded document storage. Plain make
# continues to build the disk-free hardware kernel in $(BUILD).
QEMU_BUILD_FLAGS = BUILD="$(BUILD)/qemu" $(SCRIN_GUARD_FLAGS) \
                   VIGIL_DISK=1 STANDARD_QEMU=1
.PHONY: qemu-kernel run-64m run-64m-no-disk
qemu-kernel:
	$(MAKE) $(QEMU_BUILD_FLAGS) "$(BUILD)/qemu/opus-64m.img"

run-64m:
	$(MAKE) $(QEMU_BUILD_FLAGS) boot-64m

run-64m-no-disk: boot-64m

.PHONY: vigil-kernel run-64m-vigil check-vigil-image
vigil-kernel:
	$(MAKE) -B BUILD=build/f7 $(SCRIN_GUARD_FLAGS) VIGIL_DISK=1 build/f7/opus-64m.img

run-64m-vigil:
	$(MAKE) -B BUILD=build/f7 $(SCRIN_GUARD_FLAGS) VIGIL_DISK=1 boot-64m

check-vigil-image: $(BUILD)/scrin
	mkdir -p "$(dir $(VIGIL_IMAGE))"
	test -e "$(VIGIL_IMAGE)" || "$<" --fixture writable "$(VIGIL_IMAGE)"
	test -f "$(VIGIL_IMAGE)" && test ! -L "$(VIGIL_IMAGE)" && \
	    test "$$(wc -c < "$(VIGIL_IMAGE)")" -eq 67108864

.PHONY: run-64m-storage
run-64m-storage: QEMU_STORAGE = $(STORAGE_DRIVE)
run-64m-storage: boot-64m

.PHONY: run-64m-pci
run-64m-pci:
	$(MAKE) BUILD="$(BUILD)/pci" OPUS_PCI=1 run-64m-storage

# Rebuild in isolation so an older storage kernel cannot be reused.
# Register discovery needs only the snapshot boot drive.
AHCI_REGS_BUILD = $(BUILD)/ahci-regs
.PHONY: ahci-regs-kernel run-64m-ahci-regs
ahci-regs-kernel:
	$(MAKE) -B BUILD="$(AHCI_REGS_BUILD)" OPUS_PCI=1 \
	    OPUS_TEST_AHCI_REGS=1 "$(AHCI_REGS_BUILD)/opus-64m.img"

run-64m-ahci-regs:
	$(MAKE) -B BUILD="$(AHCI_REGS_BUILD)" OPUS_PCI=1 \
	    OPUS_TEST_AHCI_REGS=1 QEMU_STORAGE= boot-64m

# Keep the register-only checkpoint intact. Use an empty virtual CD drive
# on SATA port 5 alongside the snapshot boot disk on port 0.
AHCI_PORTS_BUILD = $(BUILD)/ahci-ports
AHCI_PORTS_FLAGS = OPUS_PCI=1 OPUS_TEST_AHCI_REGS=1 OPUS_TEST_AHCI_PORTS=1
.PHONY: ahci-ports-kernel run-64m-ahci-ports
ahci-ports-kernel:
	$(MAKE) -B BUILD="$(AHCI_PORTS_BUILD)" $(AHCI_PORTS_FLAGS) \
	    "$(AHCI_PORTS_BUILD)/opus-64m.img"

run-64m-ahci-ports:
	$(MAKE) -B BUILD="$(AHCI_PORTS_BUILD)" $(AHCI_PORTS_FLAGS) \
	    QEMU_STORAGE="-device ide-cd,bus=ide.5" boot-64m

.PHONY: run-64m-read
run-64m-read:
	$(MAKE) BUILD="$(BUILD)/read" OPUS_PCI=1 OPUS_AHCI_IO=1 \
	    F5C= run-64m-storage

# Only the write build contains ATA write commands. The second invocation
# reopens the same raw file first on the host and then in a fresh guest.
.PHONY: run-64m-write run-64m-verify
run-64m-write:
	python3 tools/f5c.py prepare
	$(MAKE) BUILD="$(BUILD)/write" OPUS_PCI=1 OPUS_AHCI_IO=1 \
	    F5C=write run-64m-storage

run-64m-verify:
	python3 tools/f5c.py verify
	$(MAKE) BUILD="$(BUILD)/verify" OPUS_PCI=1 OPUS_AHCI_IO=1 \
	    F5C=verify run-64m-storage

# Exercise the normal disk search with only the snapshot boot disk attached.
.PHONY: run-64m-missing
run-64m-missing:
	$(MAKE) BUILD="$(BUILD)/missing" OPUS_PCI=1 OPUS_AHCI_IO=1 \
	    OPUS_TEST_MISSING=1 F5C= QEMU_STORAGE= boot-64m

.PHONY: boot-64m
boot-64m: $(BUILD)/opus-64m.img
	qemu-system-x86_64 \
	    -machine q35 \
	    -accel tcg \
	    -m 64M \
	    -nic none \
	    -drive "if=pflash,format=raw,unit=0,readonly=on,file=$(QEMU_FIRMWARE_DIR)/edk2-x86_64-code.fd" \
	    -drive "if=pflash,format=raw,unit=1,snapshot=on,file=$(QEMU_FIRMWARE_DIR)/edk2-i386-vars.fd" \
	    -drive "format=raw,snapshot=on,file=$<" \
		$(QEMU_STORAGE) \
	    $(QEMU_DISPLAY) -monitor stdio

.PHONY: run-64m-unexpected
run-64m-unexpected:
	$(MAKE) BUILD="$(BUILD)/unexpected" OPUS_TEST_UNEXPECTED=1 boot-64m

.PHONY: run-64m-ud2
run-64m-ud2:
	$(MAKE) BUILD="$(BUILD)/ud2" OPUS_TEST_UD2=1 boot-64m

.PHONY: run-64m-df
run-64m-df:
	$(MAKE) BUILD="$(BUILD)/df" OPUS_TEST_DF=1 boot-64m

.PHONY: run-64m-memmap
run-64m-memmap:
	$(MAKE) BUILD="$(BUILD)/memmap" OPUS_TEST_MEMMAP=1 OPUS_TEST_UD2=0 boot-64m

.PHONY: run-64m-pf
run-64m-pf:
	$(MAKE) BUILD="$(BUILD)/pf" OPUS_TEST_PF=1 OPUS_TEST_UD2=0 OPUS_TEST_MEMMAP=0 boot-64m

.PHONY: run-64m-gp
run-64m-gp:
	$(MAKE) BUILD="$(BUILD)/gp" OPUS_TEST_GP=1 OPUS_TEST_PF=0 OPUS_TEST_UD2=0 OPUS_TEST_MEMMAP=0 boot-64m

.PHONY: run-64m-paging
run-64m-paging:
	$(MAKE) BUILD="$(BUILD)/paging" OPUS_TEST_PAGING=1 boot-64m
