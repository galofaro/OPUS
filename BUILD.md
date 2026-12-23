# Building OPUS Fundamentum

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

For a fresh build, keep the same Terminal open through the QEMU check.
The default kernel for hardware has no AHCI disk I/O. The standard QEMU
kernel has guarded SCRIN storage and a separate output directory.

```zsh
genesis_build=$(mktemp -d) && make BUILD="$genesis_build" all qemu-kernel
file "$genesis_build/opus.elf" "$genesis_build/qemu/opus.elf"
shasum -a 256 "$genesis_build/opus.elf" "$genesis_build/qemu/opus.elf"
```

Continue once Make succeeds and `file` identifies a statically linked,
64-bit x86-64 ELF executable. Record the hash to identify the kernel
you test. For routine incremental builds, plain `make` uses `build/`.

### Capabilities and diagnostics

The standard QEMU target selects `OPUS_PCI`, `OPUS_AHCI_IO`, `OPUS_SCRIN`
and `OPUS_SCRIN_GUARD` for guarded VIGIL storage. Neither ordinary build
requires files under `tests/`. The named diagnostic targets select their
own objects and output directories. Keep a separate fresh `BUILD` directory
for each custom configuration because Make does not track flag changes.

Existing Make commands using `OPUS_TEST_PCI`, `OPUS_TEST_READ`,
`OPUS_TEST_SCRIN` or `OPUS_TEST_SCRIN_GUARD` still select the corresponding
capabilities in the order above. The new names take precedence. Only the
new capability names reach the compiler for these four settings.

## Refresh the image and boot in QEMU

```zsh
make BUILD="$genesis_build" run-64m
```

On a fresh build, Make verifies the stock loader checksum, copies the
loader, reduces its firmware reservation from 64 MiB to 8 MiB, and verifies
the patched copy. Both checks should print `OK`. Make packages that copy,
`opus.elf`, and `limine.conf` into `opus-64m.img`. Running the same command
after a source change refreshes the image as needed. With the default build
directory, use `make run-64m`. The boot image is `build/qemu/opus-64m.img`
with a temporary snapshot. A first run creates a separate 64 MiB SCRIN
data disk at `build/storage/f8a/scrin.img` on port 1, serial OPUS-SCRIN-RW.
It persists across process exits and changes of the build directory.
Keep a backup before deleting or cleaning `build/`. The older
`make run-64m-vigil` target continues to use `build/storage/f7/vigil.img`.
Use `make run-64m-no-disk` to exercise the disk-free hardware kernel in QEMU.

QEMU boots with q35, TCG, 64 MiB guest RAM, UEFI, and networking disabled.
Watch for the invocation, three flashes, and the upper-left prompt. In the
QEMU window, perform these checks:

1. Enter `VERSION` and compare the banner with [kernel/version.h](kernel/version.h).
2. Type `hElP?`, erase the question mark, and press Enter. Expect
   `COMMANDS HELP VERSION MEMORY CLEAR REBOOT SHUTDOWN` followed by
   help for DIR, TYPE and EDIT.
3. Enter `MEMORY` and record the full line. The core counts the page-rounded
   kernel image and reserved stack. Framebuffer bytes equal pitch times height.
4. Enter `HELPX`. Expect `UNKNOWN COMMAND` followed by a working prompt.

For the cold-boot check, choose an unused root filename with `DIR`.
Open it with `EDIT Name.txt`, enter two lines, save with F2 and wait for
`SAVED`. Press Esc, then enter `SHUTDOWN` and confirm with Y. After QEMU
exits, start the same target again, reopen the name and compare the text
and byte count. Exit without saving. The monitor's `quit` command also
ends the process but skips guest shutdown.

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
`MEMORY`. The memory diagnostics should be absent from the command list.
Try `MAP 0`, `ALLOC`, `FREE 4096`, `PAGECHECK`, `OBJECTCHECK` and
`OBJECTFULL`. Each should return `UNKNOWN COMMAND`. Check that `VERSION`
still works. Record the ordinary ELF hash with
`shasum -a 256 build/qemu/opus.elf`.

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
x86_64-elf-nm build/qemu/opus.elf | grep ' timer_tick_count$'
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

## Inspect AHCI global registers in 64 MiB QEMU

Run `make run-64m-ahci-regs` to rebuild the isolated diagnostic in
`build/ahci-regs/` and boot q35 with only the snapshot boot drive.
Use `make ahci-regs-kernel` to build the same ELF and image without booting.
Both targets enable `OPUS_PCI` and `OPUS_TEST_AHCI_REGS`. Keep them
separate from the storage I/O and SCRIN targets.

The diagnostic checks class `010601` and address `00:1f.2`. It accepts
the q35 controller (`8086:2922`) or the T440p controller (`8086:8c03`).
It reads BAR5 and PCI Command at boot and requires memory decoding and
a nonzero, 4 KiB-aligned, non-prefetchable 32-bit memory BAR. Only the
four global registers below are read from the temporary mapping.

QEMU 11.1.3 with q35 reported the following values on 0.02.6.

```text
BAR5 81010000
AHCI REGISTER DISCOVERY
CAP C0141F05
GHC 80000000
PI  0000003F
VS  00010000
AHCI REGISTER CHECK PASS
```

Confirm the prompt responds to `VERSION`, `HELP` and `MEMORY` and reports
zero allocated KiB. A failed probe should print an error without a pass
line and return to the prompt. Record physical values separately. The
QEMU-only loader must stay off the T440p USB.

### T440p AHCI register diagnostic — 0.02.6

The owner verified the replacement kernel on the dedicated USB byte for
byte and booted it with stock Limine. The tested ELF had SHA-256
`d9c045a4f1e5fc476b5285489a45f821be5f61b29d5bd41b37a459e5080c65a2`.
Both the cold boot and the warm restart reported the same values for
the Intel controller at `00:1f.2` (`8086:8c03`).

```text
BAR5 F163C000
AHCI REGISTER DISCOVERY
CAP D730FF45
GHC 80000000
PI  00000021
VS  00010300
AHCI REGISTER CHECK PASS
```

The controller exposes ports 0 and 5. This build read only the global
registers. Device types and port assignments remain unverified. Startup
took about four seconds with three flashes. MEMORY reported a 48 KiB
kernel, 64 KiB stack, 112 KiB total, zero allocated and a 1,228,800-byte
framebuffer. Shell and reboot checks passed. Arch booted normally after
power-off and USB removal.

## Inspect SATA ports 0 and 5 in 64 MiB QEMU

Run `make run-64m-ahci-ports` for an isolated 0.02.7 diagnostic with
a snapshot boot disk on port 0 and a virtual CD drive without media on
port 5. No data image is required. To build without booting, use
`make ahci-ports-kernel`. Both targets rebuild in `build/ahci-ports/`.
The separate `ahci-regs` directory retains the register-only kernel.

The port build adds `OPUS_TEST_AHCI_PORTS` to the PCI and global register
checks. It excludes the Q35 I/O path. It checks each selected port's PI
bit, then reads PxSSTS. Only an established, active link (DET 3, IPM 1)
allows a PxSIG read. The status fields are hexadecimal. DET describes
device detection, SPD the negotiated speed and IPM the interface power
state. See [AHCI §§3.3.9–10](https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/serial-ata-ahci-spec-rev1-3-1.pdf#page=37).

QEMU 11.1.3 q35 reported PI `0000003F` and the following two ports.

```text
SATA PORT DISCOVERY
PORT 00 SSTS 00000113 DET 3 SPD 1 IPM 1
  SIG 00000101 ATA
PORT 05 SSTS 00000113 DET 3 SPD 1 IPM 1
  SIG EB140101 ATAPI
```

Check that the prompt responds to `VERSION`, `HELP` and `MEMORY`, with
zero allocated KiB. After building the diagnostic, boot the same image
without the CD drive to check the empty-port case.

```zsh
make BUILD=build/ahci-ports OPUS_PCI=1 OPUS_TEST_AHCI_REGS=1 \
    OPUS_TEST_AHCI_PORTS=1 QEMU_STORAGE= boot-64m
```

Expect `NO DEVICE DETECTED` on port 5.
An unimplemented port is skipped. An inactive link or an unavailable
signature leaves the device type unresolved. These are controller
observations only. The diagnostic never requests a drive model, reads
sectors or starts a port.

### T440p SATA port discovery checkpoint

The owner designated `0.02.7` as a hardware checkpoint on December 22,
2026. The tested build was the isolated `make ahci-ports-kernel` diagnostic.
The owner verified the ELF on the dedicated USB byte for byte and booted
with stock Limine. SHA-256 of `build/ahci-ports/opus.elf` was
`eda4998ea299e57b2a9446cf6b3c589a918de9f20b4de39369eb17183c3531e6`.

The Intel controller at `00:1f.2` reported the same global registers as
the 0.02.6 diagnostic, including PI `00000021`. The cold boot showed
both links active.

```text
SATA PORT DISCOVERY
PORT 00 SSTS 00000133 DET 3 SPD 3 IPM 1
  SIG 00000101 ATA
PORT 05 SSTS 00000113 DET 3 SPD 1 IPM 1
  SIG EB140101 ATAPI
```

The warm boot reproduced both signatures and negotiated link speeds,
6 Gbit/s on port 0 and 1.5 Gbit/s on port 5. The signatures identify
device classes. OPUS issued no ATA commands and did not identify drive
models or access sectors.

Startup took about four seconds with three flashes. VERSION reported
`OPUS FUNDAMENTUM 0.02.7`. MEMORY showed a 48 KiB kernel, 64 KiB stack,
112 KiB total, zero allocated and a 1,228,800-byte framebuffer. Keyboard,
shell, scrolling, CLEAR, reboot cancellation and confirmed restart passed.
Arch booted normally after power-off and USB removal.

## Mount a SCRIN reference image in 64 MiB QEMU (F6b)

Run `make check-scrin` from the project root. This builds both C tools,
runs the in-memory checks and creates 24 sparse images in a fresh directory
under `build/`. It checks the reader's output, exit status and before/after
SHA-256 for each image. The cases and expected results are in
[`tools/scrin_cases.txt`](tools/scrin_cases.txt). The test retains the
images and logs for inspection.

For a fresh diagnostic, create a separate disposable image. The fixture
command refuses existing destinations. Choose a fresh directory for a new
run or reuse an already verified prepared image.

```zsh
make scrin-tools
mkdir -p build/storage/f6b
build/scrin --fixture prepared build/storage/f6b/prepared.img
build/scrin-check build/storage/f6b/prepared.img
shasum -a 256 build/storage/f6b/prepared.img
make run-64m-scrin
```

The isolated boot image is `build/f6b/opus-64m.img`. QEMU attaches the
data image on AHCI port 1 with serial `OPUS-SCRIN`. Both drives use
temporary snapshots because QEMU's IDE disk requires a writable backend.
The diagnostic kernel contains no ATA write commands. It checks both
generations while the controller is mapped and retains the validated
directory index for the startup listing.

Expect the following lines above a working shell prompt.

```text
SCRIN 1.0 READ ONLY B GENERATION 2
WELCOME.TXT ID 1 CONTENT OK
ROOT \
Welcome.txt 14 BYTES
```

Check `VERSION`, then enter `quit` in the QEMU monitor. Compare the
data image hash with the pre-boot hash. Record the kernel identity with
`shasum -a 256 build/f6b/opus.elf`. To try a recovery case, pass a
separate fixture from the host test directory as
`make run-64m-scrin SCRIN_IMAGE=path/to/bad-b.img`. Expect a directory CRC
warning and read-only generation A at 1. See [SCRIN §15](docs/SCRIN.md#15-acceptance-cases)
for the other cases. Keep F5 fixtures and all physical devices separate.
Use `make run-64m` for the ordinary shell regression.

## Reopen SCRIN twice in 64 MiB QEMU (F6c)

Use a separate prepared fixture. Run the first three commands once.
The fixture tool refuses an existing destination. For later boots, check
the saved image hash before reusing it.

```zsh
make scrin-tools
mkdir -p build/storage/f6c
build/scrin --fixture prepared build/storage/f6c/working.img
shasum -a 256 build/storage/f6c/working.img
make run-64m-scrin-reopen
```

The target rebuilds in `build/f6c-reopen/`. Both drives use snapshots.
The Q35 guest identifies `OPUS-SCRIN` on port 1, mounts the volume and
compares all 14 bytes of `Welcome.txt` with the [reference](docs/SCRIN.md#14-reference-images).
It releases the DMA page and temporary mapping, checks allocator usage
against the starting value and repeats the entire operation. Both visits
run during boot with interrupts disabled. A failed visit stops the check.

Expect these lines above the root listing and prompt.

```text
SCRIN 1.0 READ ONLY B GENERATION 2
WELCOME.TXT ID 1 CONTENT OK
F6C REOPEN 2 READS 14 BYTES EACH CLEANUP OK
```

Check that `MEMORY` reports zero allocated KiB. After quitting QEMU,
verify that the data hash still matches the prepared image SHA-256
`08830e5dba58dac5b42a75be08606aa133da3eb290d0f7729888989a3ee1be55`.
Use `make scrin-reopen-kernel` to build just the diagnostic boot image.
This check exercises read-only access. File changes remain pending.

## Read empty and two-block SCRIN files in QEMU (F6c)

Prepare a separate 64 MiB fixture once. The tool refuses to overwrite
an existing file. Both QEMU drives use temporary snapshots.

```zsh
make scrin-tools
mkdir -p build/storage/f6c
build/scrin --fixture boundary build/storage/f6c/boundary.img
build/scrin-check build/storage/f6c/boundary.img
shasum -a 256 build/storage/f6c/boundary.img
make run-64m-scrin-boundary
```

The diagnostic reopens the device and remounts SCRIN for each file.
Block 18 holds `Welcome.txt`. Record 2 describes `Empty.txt` with no
extents. Record 3 describes `Boundary.txt` with one two-block extent.
Block 19 contains 4,096 bytes of repeated A–Z. Block 20 starts with
`!` followed by 4,095 zero bytes. The guest checks the exact contents,
sector counts and untouched guard bytes around each new file buffer.

```text
WELCOME.TXT ID 1 CONTENT OK
EMPTY.TXT 0 BYTES GUARDS OK
BOUNDARY.TXT 4097 BYTES CONTENT AND GUARDS OK
F6C BOUNDARY 3 READS CLEANUP OK
```

Check that `MEMORY` reports zero allocated KiB. After quitting QEMU,
verify the data image still has SHA-256
`68fd442ed6ae5f44bc6a7ceafe5a9aa8a21cedb2729447fac0ff4399e5962cdb`.
The build-only target is `make scrin-boundary-kernel`. The host suite
also checks `bad-boundary`, which changes only byte 4,097 of the file
and must produce a content CRC error.

## Plan SCRIN file allocation in QEMU (F6c)

Create a separate fixture once. The C tool refuses existing destinations.
The kernel uses the same snapshot drives and Q35 checks as F6b.

```zsh
make scrin-tools
mkdir -p build/storage/f6c
build/scrin --fixture allocation build/storage/f6c/allocation.img
build/scrin-check build/storage/f6c/allocation.img
shasum -a 256 build/storage/f6c/allocation.img
make run-64m-scrin-plan
```

Both generations retain Welcome.txt in block 18. Version.txt occupies
19 in A at generation 3 and 20 in B at generation 4. The guest plans
two independent requests from the same validated maps without changing
them. Separate in-memory tests cover fragmentation and checkpoint needs.

```text
SCRIN 1.0 READ ONLY B GENERATION 4
WELCOME.TXT ID 1 CONTENT OK
F6C PLAN 1 BYTE BLOCK 21
4097 BYTES BLOCKS 21-22
FRAGMENTATION AND CHECKPOINT TESTS OK
```

Check MEMORY and quit QEMU. The fixture SHA-256 should still be
`3a01a509056b8eee524b2bd99480331cf8c218ec5c45441e98d9ed1c01f2d958`.
Use `make scrin-plan-kernel` for the isolated boot image alone.

## Preview SCRIN generation 5 in RAM (F6c)

Use the allocation fixture from the preceding check. Both drives stay in
snapshots and the guest has only the read interface.

```zsh
shasum -a 256 build/storage/f6c/allocation.img
make run-64m-scrin-successor
```

The diagnostic builds a RAM view of A at 5 from B at 4, then mounts it
with the normal SCRIN reader. It checks all three files, corrupts the
RAM header CRC to test fallback, then mounts the original device again.

```text
RAM A GENERATION 5 VALID
BOUNDARY.TXT 4097 BYTES BLOCKS 21-22 OK
FALLBACK AND DISK B GENERATION 4 OK
```

The final listing should show only Welcome.txt and Version.txt because
it comes from the original volume. Check MEMORY, quit QEMU and compare
the image hash again. Use `make scrin-successor-kernel` to build only
the isolated boot image. This test exercises no persistent writes.

## Check the dedicated SCRIN write target in QEMU (F6c)

For a pristine fixture, run `make check-scrin-target`. If the payload
has already been written, skip creation and use `make check-scrin-payload`
instead. If neither matches, retain the image for inspection.

Reserve `OPUS-SCRIN` for read-only diagnostics. The dedicated persistent
raw image uses `OPUS-SCRIN-RW` on Q35 AHCI port 1. The boot disk stays
in a snapshot. The preflight kernel contains no ATA writer.

Create the image once, only if absent. The tool refuses existing paths.

```zsh
make scrin-tools
mkdir -p build/storage/f6c
build/scrin --fixture writable build/storage/f6c/writable.img
```

Run the preflight from the repository root.

```zsh
make run-64m-scrin-guard
```

The launcher checks the fixed path, file type, size, link count and
initial SHA-256 before attaching the data disk. The guest checks the
unique ATA serial, port, capacity, logical sector size, FLUSH CACHE EXT,
both metadata generations, fixture UUID, generation headroom and current
file CRCs. The initial fixture selects B at 4. Expect these lines.

```text
OPUS-SCRIN-RW PREFLIGHT OK
TWO VALID GENERATIONS  WRITES DISABLED
```

Quit QEMU and run `make check-scrin-target` again. The UUID and serial
distinguish test fixtures and can be copied. Keep physical devices and
all reference images excluded.

## Persist the SCRIN payload in QEMU (F6c)

Only the pristine fixture from the previous step accepts the one-time
writer. The data disk is persistent, while the boot disk and firmware
variables use snapshots. With no other guest using the image, run
`make run-64m-scrin-payload` once. The target rebuilds the isolated
writer and checks the entire original image before launch.

The kernel repeats preflight and requires B at 4, no Boundary.txt,
a plan of exactly blocks 21–22 and a blank target range. Only port 1
LBAs 168–183 can receive writes. The guest flushes and reads back both
blocks, including all zero padding. Expect these lines.

```text
F6C BLOCKS 21-22 WRITE FLUSH READBACK OK
4097 BYTES CRC 7AB57AFE 4095 ZERO BYTES
BOUNDARY.TXT UNPUBLISHED
```

Enter `quit` in the monitor. The launcher checks the resulting full-image
SHA-256 against the original writable fixture with the two blocks from
the host boundary fixture substituted at byte 86,016. The expected hash
is `48b3f6a0150ed25310ed5f4fa7ebfc87c056eb1792bba89893b13a93e418d314`.
Stop on any error and preserve the image. A failed transfer may have
changed some sectors.

For a staged payload before publication, use the following checks.

```zsh
make check-scrin-payload
make run-64m-scrin-payload-verify
```

The fresh verifier contains no ATA writer and uses snapshots. Expect
`F6C BLOCKS 21-22 READ ONLY VERIFY OK`. Both boots should list only
Welcome.txt and Version.txt. Blocks 21–22 still appear free because this
test leaves the headers, bitmaps and directories untouched.

## Publish SCRIN generation 5 in QEMU (F6c)

These checks apply only to the intermediate A5 image.

```zsh
make check-scrin-published
make run-64m-scrin-published
```

Expect A at generation 5, B at generation 4, Welcome.txt (14 bytes),
Version.txt (1 byte) and Boundary.txt (4,097 bytes, CRC 7AB57AFE).
The published SHA-256 is
`7ee21fe5c1968a3aca2a2ed1702daa92fe99eb05b69cbff3c915ed9b47e92a76`.

For reproduction only, `make run-64m-scrin-publish` requires the exact
staged image from the preceding section. This one-time operation changes
the dedicated OPUS-SCRIN-RW disk on Q35 port 1. It validates the payload
and the proposed successor, zeros sector 0, replaces sectors 8–143 and
publishes sector 0 last. Each phase ends with a flush and readback.
Expect `SCRIN 1.0 PUBLISHED A GENERATION 5`. Enter `quit` in the monitor
to run the host hash check. On any failure preserve the image and
inspect both slots read-only before considering another write.

## Create Empty.txt in SCRIN generation 6 (F6c)

These checks apply only to the intermediate B6 image.

```zsh
make check-scrin-empty
make run-64m-scrin-empty-verify
```

Expect B at generation 6 and A at 5. The root retains Welcome.txt,
Version.txt and Boundary.txt and adds Empty.txt at record 4. The reader
checks identical allocation maps and a zero-capacity read that leaves
the destination untouched. Expect `EMPTY.TXT 0 BYTES 0 BLOCKS READ OK`.
The B6 SHA-256 is
`fae7dc25ad4d47d5955d931bc205cd7cccc26a3c034ef9f6f251811b29de8aa4`.

For reproduction only, `make run-64m-scrin-empty` requires the exact A5
image. It changes only slot B on OPUS-SCRIN-RW at Q35 port 1. The guest
zeros LBA 131064, replaces LBAs 130928–131063 and publishes the header
at LBA 131064 last. Each phase includes a flush and readback. Exit with
`quit` for the host hash check. Preserve the image on any error.

## Update Boundary.txt in SCRIN generation 7 (F6c)

These checks apply only to the intermediate A7 image.

```zsh
make check-scrin-update
make run-64m-scrin-update-verify
```

Expect A7 with Boundary.txt at record 3 on blocks 23–24. It contains
4,096 repeating lowercase alphabet bytes followed by a question mark
(CRC 3F081963). Empty.txt at record 4 still reads zero bytes. B6
retains the original uppercase pattern and exclamation mark on 21–22.
The A7 image SHA-256 is
`6bc5d570a2130ba3d514af98e5ca2bd72df47878cbb92b8ace64aba03a86954b`.

For reproduction only, `make run-64m-scrin-update` requires the exact
B6 image on the dedicated OPUS-SCRIN-RW device at Q35 port 1. It writes
LBAs 184–199, retires A at LBA 0, replaces LBAs 8–143 and publishes
the A7 header at LBA 0. Every phase ends with a flush and readback.
Exit with `quit` for the host comparison. Preserve the image on error.

## Delete Boundary.txt in SCRIN generation 8 (F6c)

Keep the current `build/storage/f6c/writable.img` intact. Repeat the
host hash check and boot the snapshot-only reader with these commands.

```zsh
make check-scrin-delete
make run-64m-scrin-delete-verify
```

Expect B8 with Welcome.txt, Version.txt and Empty.txt at IDs 1, 2 and 4.
Boundary.txt is absent. Both maps release blocks 21–22. The retained A7
still references 23–24, so the allocator must protect those blocks.
Deletion leaves the data bytes intact. The expected B8 SHA-256 is
`8825b69d84d42fe681ba676e50c51f1676625fd5e32ab1742fb2bd5dc8eced0e`.

For reproduction only, `make run-64m-scrin-delete` requires the exact
A7 image on OPUS-SCRIN-RW at Q35 port 1. It zeros the header at LBA
131064, writes B's directory and bitmap at LBAs 130928–131063, then
publishes B8 at LBA 131064. Each phase ends with a flush and readback.
Exit with `quit` for the host comparison. Preserve the image on error.

## Refuse a SCRIN save with one free block (F6d)

Keep the F6c B8 image intact. Prepare a separate A5/B6 fixture once.
The builder refuses an existing destination.

```zsh
make scrin-tools
mkdir -p build/storage/f6d
./build/scrin --fixture full build/storage/f6d/full.img
```

Repeat the host check and the isolated Q35 boot with these commands.

```zsh
./build/scrin-check build/storage/f6d/full.img
make run-64m-scrin-full
```

The launcher checks the fixture hash before boot and after monitor
`quit`. Both drives use snapshots. The data serial is OPUS-SCRIN-RW
for the replacement preflight. This build contains no ATA writer.

Filler.bin claims blocks 23–16365 in both maps. Block 19 is the only
free block. Allow time for verification of the 66,940,928-byte filler.
The 4,097-byte edit needs two blocks. A checkpoint cannot release
another block. Expect these lines.

```text
SAVE REFUSED  DISK FULL  NEED 2 FREE 1
NO WRITES  4097 UNSAVED BYTES RETAINED
REMOUNT OK  BOUNDARY.TXT CRC 7AB57AFE
EMPTY.TXT 0 BYTES READ OK
```

The diagnostic calls the same publication routine as the A7 update.
Any call to the write callback fails the test. It remounts B6 and
checks the saved uppercase pattern and the pending lowercase edit
byte for byte. Only the saved document persists across a reboot.

## Interrupt a SCRIN save in QEMU (F6d)

Prepare the separate retry fixture once. The builder refuses an existing
destination. Its SHA-256 matches the original B6 image from F6c.

```zsh
make scrin-tools
mkdir -p build/storage/f6d
./build/scrin --fixture retry build/storage/f6d/retry.img
make check-scrin-retry
```

Select a case from the table. Each build enables one fault in the A7
replacement path. QEMU uses a 64 MiB Q35 guest and snapshots of the
boot disk and OPUS-SCRIN-RW at port 1. The launcher checks the source
hash before boot and after monitor `quit`.

```zsh
make run-64m-scrin-fault SCRIN_FAULT=1
```

The fault wrapper passes preceding requests through the guarded AHCI
driver. A write error drops the selected block. A flush error delivers
the associated write and suppresses the flush. A read error rejects the
selected verification read. Case 12 delivers the first 100 header bytes
with the remaining sector bytes zero. This simulates a torn header.

The following results were observed on individual disposable raw copies.
Writes count 512-byte sectors. Flushes count commands actually issued.
The guest and host separately remounted each copy. The normal launcher
discards the guest's changes when QEMU exits.

| Case | Injected error | Writes | Flushes | Remount |
| ---: | --- | ---: | ---: | --- |
| 1 | Second data block (24) | 8 | 0 | B6 |
| 2 | Data flush | 16 | 0 | B6 |
| 3 | Data readback (23) | 16 | 1 | B6 |
| 4 | Retire A5 header | 16 | 1 | B6 |
| 5 | Retirement flush | 17 | 1 | B6 recovery |
| 6 | Retirement readback | 17 | 2 | B6 recovery |
| 7 | Bitmap write (1) | 17 | 2 | B6 recovery |
| 8 | Directory write (3) after the first table block | 33 | 2 | B6 recovery |
| 9 | Metadata flush | 153 | 2 | B6 recovery |
| 10 | Directory readback (2) | 153 | 3 | B6 recovery |
| 11 | Final A7 header write | 153 | 3 | B6 recovery |
| 12 | Torn A7 header | 154 | 3 | B6 recovery |
| 13 | Final header flush | 154 | 3 | A7 |
| 14 | Final header readback | 154 | 4 | A7 |
| 15 | Bitmap read during final validation | 154 | 4 | A7 |

Cases 1–10 must report `SAVE FAILED`. Cases 11–15 must report
`SAVE STATUS UNCERTAIN`, even if the subsequent read-only mount finds
the complete A7 replacement. Recovery means that only B6 validated.
Preflight still requires two valid generations before any write.

Expect `F6D REMOUNT CHECK OK` only after the exact error, no retry,
the expected generation, a complete file read and verification of all
4,097 pending bytes. B6 retains the uppercase contents (CRC 7AB57AFE).
A7 contains the lowercase replacement (CRC 3F081963). The host compared
the complete images against the expected changes to B6, including the
unchanged original contents and B metadata. Readable data after a
suppressed flush provides no guarantee of durability across power loss.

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

### T440p disk-free shell and VIGIL checkpoint

On December 22, 2026, the owner designated `0.02.8` at `f08ba59` after
byte-verifying the ordinary hardware ELF on the stock Limine USB.
The tested ELF's SHA-256 was
`8a2f33c83dc6c1e10f4f515df8ef8179d5f79dbf6b338e8747d3d927fb6af3b8`.

Cold boot, three invocation flashes in about four seconds, keyboard,
shell, in-memory VIGIL editing, missing-disk handling, warm reboots and
recovery into Arch passed. MEMORY reported 80 KiB kernel, 64 KiB stack,
144 KiB core, zero allocated and a 1,228,800-byte framebuffer. Confirmed
SHUTDOWN returned `SHUTDOWN UNSUPPORTED` and left a working prompt.
Physical power-off and saving to a physical SCRIN disk remain unverified.

### Verified T440p checkpoint — December 21, 2026

The ordinary Fundamentum `0.02.5` kernel passed the 64 MiB QEMU shell
checks. The owner compared the kernel on the stock Limine USB byte for byte
with the tested ELF before booting the ThinkPad T440p. Its SHA-256 was
`958ecd2ef848dcf584d8d7c936b7683c676742cc49c2fed1220820a957197e73`.

On the T440p, startup took about four seconds with three flashes.
`VERSION` printed `OPUS FUNDAMENTUM 0.02.5`. The 40 KiB kernel and 64 KiB
stack brought the core to 104 KiB. No pages were allocated and the
framebuffer occupied 1,228,800 bytes.

The built-in keyboard, 31-character input limit, shell, scrolling and
`CLEAR` passed. Reboot cancellation, invalid confirmation and confirmed
restart passed. F12 returned to OPUS and Arch booted normally after USB
removal. At this checkpoint the AHCI and SCRIN diagnostics had run only
in QEMU.

### Verified T440p checkpoint — December 16, 2026

Tag `0.02.4` identifies commit `a2eb695`. The ordinary 64 MiB QEMU build
passed three consecutive confirmed restarts in one QEMU session. The
kernel read back from the stock Limine USB matched that ELF byte for byte.
Its SHA-256 was
`abca81953e8178d16b873b2143dce0ea3c6c5ad92f58ff219b81d9ae6d7242eb`.

On the T440p, the invocation took about four seconds with three flashes.
`VERSION` printed `OPUS FUNDAMENTUM 0.02.4`. The 40 KiB kernel included
the 8 KiB double-fault stack. With the 64 KiB boot stack and zero pages
allocated, core and total were both 104 KiB. The framebuffer used
1,228,800 bytes.

All five commands appeared in `HELP`. Ten `MEMORY` reports scrolled
cleanly. `CLEAR` restored one upper-left prompt and Backspace worked.
At the reboot question, N and Enter cancelled, X left the question open
and Y restarted the machine. Selecting the USB again through F12 brought
back the prompt with the same version and total. After shutdown and USB
removal, Arch reached its usual login screen.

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
