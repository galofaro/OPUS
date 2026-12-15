# OPUS x86-64 interrupt descriptor table

This F4-IDT map covers vectors 0 through 255 in decimal. Ranges are
inclusive. The handler and status columns describe the IDT installed by
`exceptions_init()` in the Fundamentum 0.02.3 source. [OPUS gate setup](exceptions.c)

| Vector | Assigned meaning | Kind | OPUS handler | Status |
| --- | --- | --- | --- | --- |
| 0 | Divide error (`#DE`) | CPU exception | None | Uninstalled |
| 1 | Debug (`#DB`) | CPU exception | None | Uninstalled |
| 2 | Non-maskable interrupt (NMI) | External interrupt with a fixed vector | None | Uninstalled |
| 3 | Breakpoint (`#BP`) | CPU exception | None | Uninstalled |
| 4 | Overflow (`#OF`) | CPU exception | None | Uninstalled |
| 5 | BOUND range exceeded (`#BR`) | CPU exception | None | Uninstalled |
| 6 | Invalid opcode (`#UD`) | CPU exception | `exceptions_invalid_opcode_entry` | Installed |
| 7 | Device not available (`#NM`) | CPU exception | None | Uninstalled |
| 8 | Double fault (`#DF`) | CPU exception | `exceptions_double_fault_entry` | Installed, IST1 |
| 9 | Legacy coprocessor segment overrun | Reserved in x86-64 | None | Uninstalled |
| 10 | Invalid task state segment (`#TS`) | CPU exception | None | Uninstalled |
| 11 | Segment not present (`#NP`) | CPU exception | None | Uninstalled |
| 12 | Stack-segment fault (`#SS`) | CPU exception | None | Uninstalled |
| 13 | General protection (`#GP`) | CPU exception | `exceptions_general_protection_entry` | Installed |
| 14 | Page fault (`#PF`) | CPU exception | `exceptions_page_fault_entry` | Installed |
| 15 | Reserved | Architecture-reserved | None | Uninstalled |
| 16 | x87 floating-point error (`#MF`) | CPU exception | None | Uninstalled |
| 17 | Alignment check (`#AC`) | CPU exception | None | Uninstalled |
| 18 | Machine check (`#MC`) | CPU exception | None | Uninstalled |
| 19 | SIMD floating-point exception (`#XM` or `#XF`) | CPU exception | None | Uninstalled |
| 20 | Virtualization exception (`#VE` on Intel, reserved on AMD) | CPU exception on Intel | None | Uninstalled |
| 21 | Control-protection exception (`#CP`) | CPU exception | None | Uninstalled |
| 22–27 | Reserved | Architecture-reserved | None | Uninstalled |
| 28 | Hypervisor injection exception (`#HV` on AMD, reserved on Intel) | CPU exception on AMD | None | Uninstalled |
| 29 | VMM communication exception (`#VC` on AMD, reserved on Intel) | CPU exception on AMD | None | Uninstalled |
| 30 | Security exception (`#SX` on AMD, reserved on Intel) | CPU exception on AMD | None | Uninstalled |
| 31 | Reserved | Architecture-reserved | None | Uninstalled |
| 32–255 | Unassigned device vectors | OS-defined vector | `exceptions_external_entries[vector - 32]` | Installed, report and halt |

## Double fault

Only vector 8 selects IST1. The CPU switches to the 8 KiB emergency
stack before entering the handler. The handler reports the saved RIP
and the CPU's zero error code, then halts. A double fault is an abort,
so the saved RIP may be unreliable.

## Unexpected external vectors

OPUS keeps maskable interrupts disabled during F4-IDT. Each vector in
32–255 has a default interrupt gate. Its assembly entry passes the vector
and saved RIP to the shared reporter, then halts with the report visible.
OPUS has yet to configure an interrupt controller, so this path sends
no end-of-interrupt command and never resumes the interrupted code.
F4a must define the controller's acknowledgment and spurious-interrupt
rules and install a device handler before enabling its source.

The opt-in `make run-64m-unexpected` diagnostic invokes vector 240 with
a software interrupt. It checks IDT dispatch and the halt policy.
Hardware delivery and controller behavior remain open for F4a.

The architecture assignments follow [Intel's Software Developer's Manual, Volume 3A, §7.2](https://cdrdv2-public.intel.com/843856/253668-sdm-vol-3a-dec-24.pdf#page=199)
and [AMD's Architecture Programmer's Manual, Volume 3, Table 2-1](https://docs.amd.com/api/khub/documents/j44LvPXzuuXgM0WyHKQfeQ/content#page=93).
