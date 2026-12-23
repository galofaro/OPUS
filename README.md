# OPUS

OPUS is an independent, experimental operating system founded on
Luddite-inspired technological restraint and computational minimalism.
Its purpose is to place the computer at the service
of prayer, study, writing, and the duties of daily life.

OPUS is designed for one person working offline, with a keyboard, local files,
and direct control over personal information. Features must earn their place
through practical use. The project values hardware that can serve for years
and a system small enough for one person to understand.

## Current milestone — Fundamentum

Genesis established the keyboard-driven shell and closed at `0.01.3` on the
ThinkPad T440p. Fundamentum builds on that shell to give the kernel control
over physical memory and hardware interrupts. The current development
version is `0.02.9`. The latest T440p checkpoint is the
[0.02.8 disk-free shell and VIGIL build](BUILD.md#t440p-disk-free-shell-and-vigil-checkpoint)
at `f08ba59`. SCRIN persistence has been verified in QEMU only.

The `0.02.1` memory inventory ran in 64 MiB QEMU and on the T440p.
In 64 MiB QEMU, `0.02.2` passed checks for independent page writes,
pool exhaustion, invalid releases and page reuse. The shell's `MEMORY`
command tracks live allocations as pages are claimed and released.

In the F3-PF diagnostic, a kernel read from an unmapped address raised
a page fault (vector 14) in 64 MiB QEMU. The saved instruction pointer
matched the labeled read, and the reported fault address matched the
address the kernel tried to read.

F3-GP passed in a separate 64 MiB QEMU test. A kernel read from a
noncanonical address raised a general-protection fault (vector 13) with
the expected error code of zero. The saved instruction pointer matched
the labeled read.

F3a and F3b passed in 64 MiB QEMU on `0.02.2`. The kernel mapped an
owned physical page, verified a pattern through the new mapping, then
removed the mapping and released all four frames. The object allocator
serves requests of 1–32 bytes with 16-byte alignment. Its diagnostic
verified independent writes and reuse of a released slot. In F3c, the
diagnostic filled all 128 slots and reported `OBJECT POOL FULL` on the
129th request. All objects kept their data. A second run in the same
64 MiB QEMU boot reused the slots and kept the allocation at one page.

The kernel reserves an 8 KiB emergency stack for
double faults. In 64 MiB QEMU, both ordinary and memmap boots showed
that only [vector 8](kernel/x86_64/IDT.md) selects this stack. The
`make run-64m-df` diagnostic triggered a double fault. The handler
halted with its stack pointer inside the emergency stack and the report
still visible. The ordinary shell passed a separate boot check.

The 100 Hz timer now paces the three startup flashes over 3.95 seconds.
The shell supports `HELP`, `VERSION`, `MEMORY`, `CLEAR` and `REBOOT`.
On the T440p, startup took about four seconds and a confirmed reboot
returned to the shell after the owner selected the USB again.

The 0.02.6 diagnostic read the T440p controller's global registers on cold
and warm boots. Both reported ports 0 and 5 as implemented. The 0.02.7
diagnostic observed ATA at 6 Gbit/s on port 0 and ATAPI at 1.5 Gbit/s on
port 5. Both signatures and link speeds repeated on warm boot. Neither
diagnostic issued disk commands.

In 64 MiB QEMU, a separate [SCRIN diagnostic](BUILD.md#mount-a-scrin-reference-image-in-64-mib-qemu-f6b)
mounts a prepared volume read-only through AHCI. It lists the root,
resolves `WELCOME.TXT` to `Welcome.txt` and verifies the 14-byte file.

On 0.02.8, F6c diagnostics in QEMU reopened the device for each read,
verified empty and 4,097-byte files, and planned allocation across both
retained generations. The [RAM preview](BUILD.md#preview-scrin-generation-5-in-ram-f6c)
mounted generation 5 and recovered generation 4 after a simulated header
error. The [dedicated target check](BUILD.md#check-the-dedicated-scrin-write-target-in-qemu-f6c)
passed with writes disabled. A separate [payload test](BUILD.md#persist-the-scrin-payload-in-qemu-f6c)
wrote blocks 21–22 and verified the contents in a fresh QEMU process.
The [publication test](BUILD.md#publish-scrin-generation-5-in-qemu-f6c)
then created Boundary.txt in A at generation 5. The next publication
created [Empty.txt in B at generation 6](BUILD.md#create-emptytxt-in-scrin-generation-6-f6c)
with zero data blocks and retained A at 5. The [generation 7 update](BUILD.md#update-boundarytxt-in-scrin-generation-7-f6c)
replaced Boundary.txt in A while preserving Empty.txt and the original
contents in B6. The [generation 8 deletion](BUILD.md#delete-boundarytxt-in-scrin-generation-8-f6c)
removed Boundary.txt from B and kept Empty.txt readable. A7 retains the
updated file for recovery. These tests use a dedicated QEMU fixture.
Physical disk I/O tests remain pending.

The [F6d full-disk test](BUILD.md#refuse-a-scrin-save-with-one-free-block-f6d)
refused a two-block replacement with one block free. The guest remounted
the saved file and verified the pending edit in memory. In [15 simulated
I/O failures](BUILD.md#interrupt-a-scrin-save-in-qemu-f6d), the guest
stopped writing, distinguished an uncertain final save and verified the
surviving file after remount. Physical power-loss behaviour remains untested.

## Development

OPUS is a personal research and engineering project, developed one testable
milestone at a time. Its custom x86-64 kernel is written in C and assembly.
Development takes place on macOS, with QEMU for routine testing and a Lenovo
ThinkPad T440p as the first physical target.

Follow the [build guide](BUILD.md) to build the kernel, boot it in
64 MiB QEMU, and refresh the T440p test USB. See the [C style guide](STYLE.md)
for coding conventions.

AI tools have assisted with parts of this project.

*Ora et labora — Pray and work.*
