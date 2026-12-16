#include <stdint.h>
#include "pit.h"

enum
{
    PIT_CHANNEL_0 = 0x40,
    PIT_COMMAND = 0x43,
    PIT_INPUT_HZ = 1193182,
    PIT_TARGET_HZ = 100,
    /* Round to the nearest whole number of input cycles per tick. */
    PIT_DIVISOR = (PIT_INPUT_HZ + PIT_TARGET_HZ / 2) / PIT_TARGET_HZ,
    /* Channel 0, low byte then high byte, mode 2, binary count. */
    PIT_RATE_GENERATOR = 0x34
};

_Static_assert(PIT_DIVISOR >= 2 && PIT_DIVISOR <= UINT16_MAX,
               "PIT rate generator needs a valid 16-bit divisor");

/* Write one byte to the PIT command or channel port. */
static void pit_write(uint16_t port, uint8_t value)
{
    __asm__ volatile ("outb %0, %w1" : : "a"(value), "Nd"(port));
}

/* Start periodic pulses on channel 0 without changing PIC masks. */
void pit_init(void)
{
    pit_write(PIT_COMMAND, PIT_RATE_GENERATOR);
    pit_write(PIT_CHANNEL_0, (uint8_t)PIT_DIVISOR);
    pit_write(PIT_CHANNEL_0, (uint8_t)(PIT_DIVISOR >> 8));
}
