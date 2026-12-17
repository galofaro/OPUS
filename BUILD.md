# Building OPUS Genesis

## Prepare the macOS host

Start in the repository root in a zsh Terminal on an Apple Silicon Mac.
The verified toolchain uses Apple Clang, Make, the `x86_64-elf-ld` cross
linker, mtools, and `qemu-system-x86_64`. Check the tools on your path:

```zsh
command -v clang make x86_64-elf-ld mformat mmd mcopy mtype qemu-system-x86_64
```

The [Makefile](Makefile) uses the firmware directory under
`$(brew --prefix qemu)/share/qemu`. It needs `edk2-x86_64-code.fd` and
`edk2-i386-vars.fd`. For another installation, pass
`QEMU_FIRMWARE_DIR=/path/to/firmware` to the QEMU Make command.

The repository includes stock Limine 12.11.2 for x86-64 UEFI and its
protocol header under `vendor/limine-12.11.2/`. The header is pinned to
commit `877c2d4c50e170575f8b8e7fbf7b8fa89b1dc157`.

## Build and identify the kernel

For a fresh build, keep the same Terminal open through the QEMU check:

```zsh
genesis_build=$(mktemp -d) && make BUILD="$genesis_build" all
file "$genesis_build/opus.elf"
shasum -a 256 "$genesis_build/opus.elf"
```

Continue once Make succeeds and `file` identifies a statically linked,
64-bit x86-64 ELF executable. Record the hash to identify the kernel
you test. For routine incremental builds, plain `make` uses `build/`.

## Refresh the image and boot in QEMU

```zsh
make BUILD="$genesis_build" run-64m
```

On a fresh build, Make verifies the stock loader checksum, copies the
loader, reduces its firmware reservation from 64 MiB to 8 MiB, and verifies
the patched copy. Both checks should print `OK`. Make packages that copy,
`opus.elf`, and `limine.conf` into `opus-64m.img`. Running the same command
after a source change refreshes the image as needed. With the default build
directory, use `make run-64m`.

QEMU boots with q35, TCG, 64 MiB guest RAM, UEFI, and networking disabled.
Watch for the invocation, three flashes, and the upper-left prompt. In the
QEMU window, perform these checks:

1. Enter `VERSION` and compare the banner with [kernel/version.h](kernel/version.h).
2. On the 0.01.3 development build, type `hElP?`, erase the question mark,
   and press Enter. Expect `COMMANDS HELP VERSION MEMORY`.
3. Enter `MEMORY` and record the full line. The core counts the page-rounded
   kernel image and reserved stack. Framebuffer bytes equal pitch times height.
4. Enter `HELPX`. Expect `UNKNOWN COMMAND` followed by a working prompt.

Enter `quit` in the Terminal's QEMU monitor to exit.

### Verified QEMU result — December 4, 2026

The Genesis 0.01.3 working tree with the printable ASCII font and US keyboard
changes built in an empty output directory. Both loader checks and all four
shell checks passed. The banner was `OPUS GENESIS 0.01.3`.

```text
ELF SHA-256  1139adda83e5aab7280beccf97fd29f23066b41d2f2cfac4ef23cf92f3beb7a0
KERNEL 20 KIB STACK 64 KIB CORE 84 KIB FRAMEBUFFER 4096000 BYTES
```

## Run the Fundamentum memory diagnostic

After preparing the same macOS tools and firmware, run:

```zsh
make run-64m-memmap
```

This target boots a separate memory-map build in 64 MiB QEMU. At the
OPUS prompt, `VERSION` identifies the build and `MEMORY` shows the map
inventory and pool state. `MAP <index>` inspects one range. In Fundamentum
0.02.2, `ALLOC` claims a page, `PAGECHECK` checks independent writes when
the first two pool slots are allocated, and `FREE <address>` releases a
page by the decimal physical address printed by `ALLOC`.

With the default build directory, identify this diagnostic ELF with
`shasum -a 256 build/memmap/opus.elf`. Each fresh boot starts a new pool.
Use `make run-64m` for the ordinary shell.

### Check Fundamentum 0.02.2 in 64 MiB QEMU

Both builds report `CORE` as the page-rounded kernel plus reserved stack.
`TOTAL` adds 4 KiB per allocated page. The kernel already includes the
allocator's records. The framebuffer is reported separately.

On a fresh diagnostic boot, check the following responses before claiming
any pages. The overflow input is one greater than the largest unsigned
64-bit value.

| Input | Expected response |
| --- | --- |
| `HELP` | `COMMANDS HELP VERSION MEMORY MAP ALLOC FREE PAGECHECK OBJECTCHECK OBJECTFULL` |
| `MAP` or `MAP ABC` | `USAGE: MAP <INDEX>` |
| `FREE` or `FREE ABC` | `USAGE: FREE <ADDRESS>` |
| `MAP 18446744073709551616` | `MAP INDEX OUT OF RANGE` |
| `FREE 18446744073709551616` | `INVALID PAGE ADDRESS` |
| `MAP 0` | First entry with base, length and type |

Run `MEMORY`, then `ALLOC` and `MEMORY` again. Expect eight free pages
to become seven and the total to rise by 4 KiB. Enter `FREE` followed
by a space and the decimal address returned by `ALLOC`. Check that
`MEMORY` returns to the initial counts.

After the page checks, run `OBJECTCHECK`. Expect `OBJECTS VERIFIED`:
the test writes to two aligned objects, frees the first, reuses its
address for a 32-byte request, and verifies the second object's contents.
The allocator keeps its 4 KiB backing page for later requests.

For F3c, start a fresh `make run-64m-memmap` boot. Run `VERSION` and
record the diagnostic ELF hash. Run `OBJECTFULL` twice. Expect
`OBJECT POOL FULL` each time. The command fills all 128 slots with
different byte patterns and makes one more 32-byte request. It checks
for 128 live slots and 4,096 allocated bytes immediately before and
after that request returns zero. It then reads back every object's
pattern, releases the objects and checks for zero live slots and one
retained page. A failed check prints `OBJECTFULL CHECK FAILED`.
After each run, `MEMORY` should show `ALLOCATED: 4 KIB` and `FREE: 7`.

Quit QEMU and run `make run-64m`. Check startup, `VERSION`, `HELP` and
`MEMORY`. Only `HELP VERSION MEMORY` should appear in the command list.
Try `MAP 0`, `ALLOC`, `FREE 4096`, `PAGECHECK`, `OBJECTCHECK` and
`OBJECTFULL`. Each should return `UNKNOWN COMMAND`. Check that `VERSION`
still works. Record the ordinary ELF hash with
`shasum -a 256 build/opus.elf`.

On December 10, 2026, both configurations passed at `31d0677`.
The ordinary core was 84 KiB and the diagnostic core was 88 KiB.
Both reported a 4,096,000-byte framebuffer.

On December 13, 2026, the owner verified the shell split at `8627e13`
with both targets. The ordinary shell listed `HELP VERSION MEMORY`,
printed its multiline memory report, and returned `UNKNOWN COMMAND` for
`OBJECTCHECK`. In the diagnostic shell, `MAP 0` printed entry 0 with
its base, length, and type, and `OBJECTCHECK` returned `OBJECTS VERIFIED`.

## Check the emergency stack reservation in Fundamentum 0.02.4

Run `make run-64m` and enter `MEMORY`. Repeat with `make run-64m-memmap`
on a fresh boot. Both should show `DF STACK: 8 KIB (INCLUDED IN KERNEL)`.
The 64 KiB `STACK` is the boot stack. Add only `KERNEL` and `STACK` to
get `CORE`. The emergency stack uses no allocator pages, so expect
`ALLOCATED: 0 KIB` and, on the memmap boot, `FREE: 8`.

This checks the reservation. The double-fault test below checks the
stack switch.

## Check CLEAR in the Fundamentum 0.02.4 shell

Run `make run-64m`. Submit `MEMORY` ten times to scroll the console.
Enter `CLEAR`. Expect a blank screen with one fresh `>` at the original
upper-left position. Repeat `CLEAR` and check that the prompt stays put.
Type `HELX`, erase the X with Backspace, type P and press Enter. Expect
`COMMANDS HELP VERSION MEMORY CLEAR REBOOT` and another working prompt.
Mixed-case `ClEaR` also clears the screen. `CLEARX` is an unknown command.
Diagnostic builds list their additional commands after `REBOOT`.

## Check REBOOT in the ordinary 64 MiB QEMU shell

Run `make run-64m` and enter `REBOOT` at the OPUS prompt. At
`REBOOT COMPUTER? (Y/N)`, press N to cancel. Enter also cancels.
Other keys leave the question open. Confirm that `VERSION` still works.

Repeat the command and press Y once. Both uppercase and lowercase
answers take effect immediately. Expect the virtual machine to restart,
show the cross and invocation, flash the text three times, and return
to a fresh prompt. Check `VERSION` and `MEMORY` after each of three
consecutive restarts in the same QEMU process.

OPUS requests a reset through the 8042 controller. If the controller
stays busy or the request has no effect, expect `REBOOT FAILED` and a
working prompt. On physical hardware the firmware selects the next
boot device. A one-time USB boot selection may need to be repeated.

## Check the timed invocation in Fundamentum 0.02.4

Time from the first visible O in `Ora et Labora` until the invocation
clears. Exclude the firmware and bootloader. On the 100 Hz timer the
complete text appears at tick 120 relative to the first character.
The cross stays visible while the text disappears at ticks 170, 245
and 320 and returns at 195, 270 and 345. At tick 395 (about 3.95 s)
the screen clears for the prompt. Check `VERSION` and `MEMORY`.

Record the elapsed time, three flashes and prompt separately in QEMU
and on the T440p. If timer setup fails or ticks stop advancing, OPUS
uses the old processor-dependent delays for the remaining sequence.
Seeing three flashes alone cannot establish that the timer worked.

## Check timer delivery in 64 MiB QEMU

Find the counter in the ordinary kernel after running `make run-64m`.
Use a second Terminal in the project directory.

```zsh
x86_64-elf-nm build/opus.elf | grep ' timer_tick_count$'
```

At the OPUS prompt, use the QEMU monitor to check `info pic` for
primary and secondary masks `fe` and `ff`. Check `info lapic` for an
unmasked LVT0 ExtINT input. In `info registers`, RFL bit 9 should be
set while the CPU is polling the keyboard.

Read `x /1gx 0xADDRESS` twice, substituting the counter's hexadecimal
address. Leave QEMU running between reads and enter `VERSION` in OPUS.
Expect a working prompt and about 100 additional ticks per second.
`info irq` counts incoming requests even while masked. Only the kernel
counter confirms that the handler ran.

## Check the Fundamentum fault reporters in 64 MiB QEMU

Each target uses a separate build directory. Run one at a time and
enter `quit` in the Terminal's QEMU monitor between boots.

| Target | Trigger | Expected report | ELF directory |
| --- | --- | --- | --- |
| `make run-64m-ud2` | Automatic during startup | Vector 6 and saved RIP | `build/ud2` |
| `make run-64m-df` | Automatic during startup | Vector 8, saved RIP and error zero | `build/df` |
| `make run-64m-pf` | Enter `PFTEST` after the mapping check below | Vector 14, saved RIP, CR2 equal to `0xffffc00000000000`, error zero | `build/pf` |
| `make run-64m-gp` | Enter `GPTEST` at the OPUS prompt | Vector 13, saved RIP and error zero | `build/gp` |
| `make run-64m-unexpected` | Automatic software interrupt during startup | Unexpected vector 240 and saved RIP | `build/unexpected` |

For the double-fault check, run `make run-64m-df` in QEMU only. The
diagnostic points RSP just above an unmapped page and reads from that
page. Saving the page-fault frame faults again. Expect
`DOUBLE FAULT VECTOR 8`, a RIP line and a zero error to stay visible.
The saved RIP of a double fault is unreliable, so use the stack to
verify delivery. Enter these commands in the QEMU monitor.

```text
info registers
x /6gx $rsp
```

Record RSP and check for `HLT=1`. The six words are the error code,
saved RIP, CS, flags, old RSP and SS. The old RSP should be
`0xffffc00000001000`. In another terminal, inspect this build's stack.

```zsh
shasum -a 256 build/df/opus.elf
x86_64-elf-nm -S build/df/opus.elf | grep ' double_fault_stack$'
```

The first two columns are the base and size in hex. Verify
`base <= RSP < base + size`. Enter `quit` in the monitor, then run
`make run-64m` and check that `VERSION`, `MEMORY` and `HELP` return
to the prompt.

For the unexpected vector check, expect `UNEXPECTED INTERRUPT VECTOR 240`
and a single RIP line to stay visible after halt. The software interrupt
saves the address of the next instruction, labeled `opus_test_unexpected_resume`.
Compare that address with the displayed RIP using the same diagnostic ELF.

```zsh
shasum -a 256 build/unexpected/opus.elf
x86_64-elf-objdump -d build/unexpected/opus.elf | grep -B2 -A1 '<opus_test_unexpected_resume>:'
```

This exercises the [default IDT gate policy](kernel/x86_64/IDT.md)
with device interrupts disabled. Quit QEMU and check the ordinary boot
with `make run-64m` after the diagnostic.

For the PF test, pause at the OPUS prompt with `stop` in the QEMU
monitor. Use `info registers` to read RIP and CR3. Use `gva2gpa` on
that RIP to confirm a live translation, then enter
`gva2gpa 0xffffc00000000000`. Proceed with `cont` and `PFTEST` when
the candidate reports `Unmapped` in that boot. The GP test reads from
the noncanonical address `0x8000000000000000`.

Record the displayed lines and confirm they stay visible after halt. In
a second host Terminal, identify the ELF and inspect the instruction
at the test label. For the GP build, run:

```zsh
shasum -a 256 build/gp/opus.elf
x86_64-elf-objdump -d build/gp/opus.elf | grep -A1 '<opus_test_gp_read>:'
```

Compare the displayed RIP with the label address in the same ELF.
For PF use `build/pf/opus.elf` and `opus_test_pf_read`.
For UD2 use `build/ud2/opus.elf` and `opus_test_ud2`.
Finally boot `make run-64m`. Verify three flashes, the ordinary
`HELP` list, `UNKNOWN COMMAND` for both `PFTEST` and `GPTEST`, and
a working `VERSION` command.

## Refresh an existing T440p test USB

Use the dedicated USB already prepared with stock Limine 12.11.2 and its
configuration. The hardware test uses 64-bit UEFI, Secure Boot disabled,
and the built-in keyboard. On macOS, connect the USB and identify it:

```zsh
diskutil list external physical
```

For the tested 15.6 GB drive, partition 1 is EFI and partition 2 is OPUS.
Read the identifiers from the current listing. Stop if the layout differs.
Set the two variables below to the whole device and its raw EFI partition,
using the same disk number for both. Replace both occurrences of `N`.

```zsh
usb_disk=/dev/diskN
usb_efi=/dev/rdiskNs1
(
    set -e -o pipefail
    kernel_file="${genesis_build:?Set genesis_build to the tested build directory}/opus.elf"
    shasum -a 256 "$kernel_file"
    diskutil unmountDisk "$usb_disk"
    sudo mcopy -o -i "$usb_efi" "$kernel_file" ::/boot/opus.elf
    sudo mtype -i "$usb_efi" ::/boot/opus.elf | cmp "$kernel_file" -
    diskutil eject "$usb_disk"
)
```

Use the same kernel file whose hash you recorded during QEMU testing.
The copy replaces only the kernel on the EFI partition. A silent `cmp`
means the readback matched byte for byte. After successful ejection, insert
the USB in the powered-off T440p. Power on, tap F12, and select the USB.
Check the startup, version, commands, and memory output. Exercise the
31-character input limit, Backspace and replacement at capacity, empty
Enter, and bottom-row scrolling. Shut down, remove the USB, and verify
that Arch boots normally.

### Verified T440p checkpoint — December 4, 2026

Tag `0.01.3` identifies the Genesis kernel tested on the T440p. USB readback
matched the fresh QEMU ELF byte for byte. Its SHA-256 was
`1139adda83e5aab7280beccf97fd29f23066b41d2f2cfac4ef23cf92f3beb7a0`.
Startup completed with three flashes. Lowercase `version` returned
`OPUS GENESIS 0.01.3` and `memory` returned:

```text
KERNEL 20 KIB STACK 64 KIB CORE 84 KIB FRAMEBUFFER 1228800 BYTES
```

Both Shift keys worked individually and together, including release in
either order. All US digit and punctuation lines matched. Backspacing
`hElP?` to `hElP` produced the command list on Enter. The 31-character
limit, replacement at capacity, empty input, bottom-row scrolling and
editing all passed. Arch booted normally after shutdown and USB removal.

## Genesis limits

The keyboard driver polls the translated scan codes provided by the tested
boot environment. The 0.01.3 keyboard mapping assumes a US layout. The shell
accepts 31 input characters per line and has no persistent file storage.
The memory report excludes firmware, page tables, and other loader data.
Stock Limine first reached the prompt at 117 MiB in the recorded QEMU tests.
The 64 MiB QEMU recipe uses the patched loader described above.
