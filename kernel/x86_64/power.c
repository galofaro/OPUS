#include <stdint.h>
#include "power.h"
#include "timer.h"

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
