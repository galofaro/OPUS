#include <stdint.h>
#include "power.h"
#include "timer.h"
#include "pci.h"

enum
{
    CONTROLLER_PORT = 0x64,
    INPUT_BUFFER_FULL = 1u << 1,
    PULSE_RESET = 0xfe,
    READY_TICKS = 10,
    RESET_TICKS = 100,
    POLL_LIMIT = 1000000
};

/* Check the 8042 input buffer without consuming pending keystrokes. */
static int controller_ready(void)
{
    uint64_t start = timer_ticks();
    for (unsigned i = 0; i < POLL_LIMIT; ++i)
    {
        uint8_t status;
        __asm__ volatile ("inb %1, %0" : "=a"(status) : "N"(CONTROLLER_PORT));
        if (!(status & INPUT_BUFFER_FULL))
        {
            return 1;
        }
        if (timer_ticks() - start >= READY_TICKS)
        {
            break;
        }
        __asm__ volatile ("pause");
    }
    return 0;
}

/* Pulse the reset line. Bound both waits even when IRQ 0 is unavailable. */
void power_reboot(void)
{
    if (!controller_ready())
    {
        return;
    }

    __asm__ volatile ("outb %0, %1" : : "a"((uint8_t)PULSE_RESET),
                      "N"(CONTROLLER_PORT) : "memory");

    uint64_t start = timer_ticks();
    for (unsigned i = 0; i < POLL_LIMIT; ++i)
    {
        if (timer_ticks() - start >= RESET_TICKS)
        {
            break;
        }
        __asm__ volatile ("pause");
    }
}

/**
 * q35_control_port() - Locate PM1 control on the tested QEMU TCG machine
 *
 * Require the TCG signature and Q35 host and LPC identities before using
 * the ICH9 power-management base. Physical ACPI needs its own discovery.
 *
 * Return: Enabled PM1 control I/O port or zero for an unsupported machine.
 */
static uint16_t q35_control_port(void)
{
    uint32_t leaf, b, c, d;
    __asm__ volatile ("cpuid" : "=a"(leaf), "=b"(b), "=c"(c), "=d"(d)
                      : "a"(0x40000000u), "c"(0));
    /* TCGTCGTCGTCG in EBX, ECX and EDX. */
    if (b != 0x54474354 || c != 0x43544743 || d != 0x47435447 ||
        pci_read_config32(0, 0, 0, 0) != 0x29c08086 ||
        pci_read_config32(0, 31, 0, 0) != 0x29188086)
    {
        return 0;
    }
    uint32_t base = pci_read_config32(0, 31, 0, 0x40);
    uint32_t control = pci_read_config32(0, 31, 0, 0x44);
    if ((base & ~0xff80u) != 1 || !(base & 0xff80) ||
        control == UINT32_MAX || !(control & 0x80))
    {
        return 0;
    }
    return (base & 0xff80) + 4;
}

/**
 * power_shutdown() - Request QEMU soft power-off after confirmation
 *
 * Return: An error message if unsupported or the guest keeps running.
 */
const char *power_shutdown(void)
{
    uint16_t port = q35_control_port();
    if (!port)
    {
        return "SHUTDOWN UNSUPPORTED";
    }
    uint16_t value;
    __asm__ volatile ("inw %w1, %0" : "=a"(value) : "d"(port));
    if (value == UINT16_MAX)
    {
        return "SHUTDOWN UNAVAILABLE";
    }
    /* QEMU interprets SLP_TYP zero with SLP_EN set as soft power-off. */
    value = (value & ~(7u << 10)) | (1u << 13);
    __asm__ volatile ("outw %0, %w1" : : "a"(value), "d"(port) : "memory");
    uint64_t start = timer_ticks();
    for (unsigned i = 0; i < POLL_LIMIT; ++i)
    {
        if (timer_ticks() - start >= RESET_TICKS)
        {
            break;
        }
        __asm__ volatile ("pause");
    }
    return "SHUTDOWN FAILED";
}
