# OPUS · Genesis, weekend one

Build a freestanding C kernel on an Apple Silicon Mac for the x86-64 ThinkPad
T440p. This session produces the kernel executable. The next session will
package it with Limine and test the first boot under QEMU.

## 1. Check the tools

```sh
uname -m
clang --version
make --version
x86_64-elf-ld --version
```

The development Mac reports `arm64`. Apple's Command Line Tools supply Clang
and Make. On a fresh Mac, `xcode-select --install` starts their installer.
With Homebrew available, `brew install x86_64-elf-binutils` adds the linker,
ELF reader, and disassembler. Once installed, the build runs offline.

## 2. Compile one function

From the project directory, run:

```sh
make build/kernel.o
file build/kernel.o
```

Read `kernel/kernel.c` alongside the command. Its only function masks ordinary
hardware interrupts and halts in a loop. The future bootloader must supply a
usable stack and enter the kernel with the expected x86-64 calling convention.

Clang's target selects the x86-64 instruction set and ELF format.
`-ffreestanding` selects C's freestanding environment. `-mno-red-zone`
keeps the compiler from using scratch space below the stack pointer, where
future interrupts could overwrite it. Expect `file` to report an x86-64
relocatable object. The linker will assign the code its final address.

## 3. Link the kernel

```sh
make
```

Read `kernel/linker.ld`. The script places the code at virtual address
`0xffffffff80000000` and names `kernel_entry` as the entry symbol. A future
loader will map physical RAM at this virtual address. The linker consumes the
object and the script and produces `build/opus.elf`.

## 4. Inspect the executable

```sh
make inspect
```

Look for `ELF64`, `EXEC`, and `X86-64` in the ELF header. Compare its entry
address with the address beside `<kernel_entry>` in the disassembly. Both
should be `0xffffffff80000000`. Find the `hlt` instruction and follow the
jump immediately after it back to the same instruction.

The weekend checkpoint is a verified static executable. Running its privileged
instructions requires a boot environment. Guest RAM usage, display output,
and startup on physical hardware are checks for later milestones.
