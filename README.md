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
over physical memory.

The `0.02.1` memory inventory ran in 64 MiB QEMU and on the T440p. In
`0.02.2`, the kernel allocated two pages from an eight-page test pool in
QEMU, verified independent writes to both, and released them back to the
pool. The next check is how the allocator handles exhaustion and invalid
releases.

## Development

OPUS is a personal research and engineering project, developed one testable
milestone at a time. Its custom x86-64 kernel is written in C and assembly.
Development takes place on macOS, with QEMU for routine testing and a Lenovo
ThinkPad T440p as the first physical target.

Follow the [build guide](BUILD.md) to build the kernel, boot it in
64 MiB QEMU, and refresh the T440p test USB. See the [C style guide](STYLE.md)
for coding conventions.

*Ora et labora — Pray and work.*
