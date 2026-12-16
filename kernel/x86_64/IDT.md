# OPUS x86-64 interrupt descriptor table

This F4-IDT map covers vectors 0 through 255 in decimal. Ranges are
inclusive. The handler and status columns describe the IDT installed by
[`exceptions_init()`](exceptions.c) in Fundamentum 0.02.4.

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
| 32 | Primary PIC, timer IRQ 0 | Hardware | `timer_irq_entry` | Count, acknowledge and return |
| 33–38 | Primary PIC, IRQs 1–6 | Hardware | `exceptions_external_entries[vector - 32]` | Masked, default gate |
| 39 | Primary PIC, IRQ 7 | Hardware | `pic_irq7_entry` | Masked, check for spurious delivery |
| 40–46 | Secondary PIC, IRQs 8–14 | Hardware | `exceptions_external_entries[vector - 32]` | Masked, default gate |
| 47 | Secondary PIC, IRQ 15 | Hardware | `pic_irq15_entry` | Masked, check for spurious delivery |
| 48–255 | Unassigned device vectors | OS-defined vector | `exceptions_external_entries[vector - 32]` | Installed, report and halt |

## Double fault

Only vector 8 selects IST1. The CPU switches to the 8 KiB emergency
stack before entering the handler. The handler reports the saved RIP
and the CPU's zero error code, then halts. A double fault is an abort,
so the saved RIP may be unreliable.

## Timer interrupt

After installing the IDT, [PIC setup](pic.c) maps the two controllers
and masks all lines while CPU interrupts are disabled. IRQ 2 connects the
secondary controller to the primary. [PIT setup](pit.c) then programs
channel 0 in rate generator mode with a divisor of 11,932 for about
100 Hz. The deliberate startup fault tests run before IRQ 0 is enabled.

On the QEMU UEFI target the boot CPU's local APIC receives the PIC
signal through LINT0. Firmware leaves this ExtINT input masked.
OPUS temporarily maps the local controller page, clears only that
mask bit, checks it and releases the temporary page tables. The PIT
and 8259 PIC still generate and deliver the interrupt. OPUS leaves
the local APIC timer and I/O APIC routing alone.

When the route is ready, OPUS unmasks only IRQ 0 and executes `sti`.
If setup fails, including an unsupported x2APIC mode or a different
LINT0 delivery mode, the shell continues polling with interrupts off.

The [timer handler](timer_entry.S) saves RAX, increments a 64-bit
counter, sends an end-of-interrupt command to the primary PIC and
restores RAX. It uses the interrupted stack and calls no C code.
`iretq` restores the saved flags and resumes the interrupted code.
The counter records handler entries. A pending request may arrive
immediately after interrupts are enabled.

## Spurious interrupts

The [IRQ 7 and IRQ 15 handlers](exceptions_entry.S) check bit 7 of
the corresponding PIC's in-service register. A clear bit means the
controller has no request in service on that line.

- Spurious IRQ 7 returns without an end-of-interrupt command.
- Spurious IRQ 15 acknowledges only the primary PIC's cascade line
  (IRQ 2) with a specific end-of-interrupt command, then returns.

Both paths restore RAX and return with `iretq`. A set bit indicates
a genuine interrupt. Neither line has a device driver yet, so OPUS
reports the unexpected vector and halts as before.

## Unexpected external vectors

Other external vectors use default gates that report the vector and
saved RIP, then halt without acknowledging the PIC.

The opt-in `make run-64m-unexpected` diagnostic invokes vector 240 with
a software interrupt. It checks IDT dispatch and the halt policy.
This diagnostic runs before enabling hardware interrupts.

The architecture assignments follow [Intel's Software Developer's Manual, Volume 3A, §7.2](https://cdrdv2-public.intel.com/843856/253668-sdm-vol-3a-dec-24.pdf#page=199)
and [AMD's Architecture Programmer's Manual, Volume 3, Table 2-1](https://docs.amd.com/api/khub/documents/j44LvPXzuuXgM0WyHKQfeQ/content#page=93).
