#include <stdint.h>
#include "pic.h"
#include "exceptions.h"

enum
{
    PRIMARY_DATA = 0x21,
    SECONDARY_DATA = 0xa1,
    INIT_WITH_ICW4 = 0x11,
    MODE_8086 = 0x01,
    MASK_ALL = 0xff,
    PRIMARY_VECTOR = FIRST_EXTERNAL_VECTOR,
    SECONDARY_VECTOR = PRIMARY_VECTOR + 8
};

_Static_assert(PRIMARY_VECTOR % 8 == 0, "PIC vectors need eight-slot alignment");

/* Write one configuration byte to the selected controller. */
static void pic_write(uint16_t port, uint8_t value)
{
    __asm__ volatile ("outb %0, %w1" : : "a"(value), "Nd"(port));
}

/* Block all requests, including the secondary controller's cascade line. */
static void mask_all(void)
{
    pic_write(PRIMARY_DATA, MASK_ALL);
    pic_write(SECONDARY_DATA, MASK_ALL);
}

/* Assign IRQs 0–15 to vectors 32–47 without enabling delivery. */
void pic_init(void)
{
    mask_all();

    /* Start both controllers in cascaded, edge-triggered mode. */
    pic_write(PIC_PRIMARY_COMMAND, INIT_WITH_ICW4);
    pic_write(PIC_SECONDARY_COMMAND, INIT_WITH_ICW4);
    pic_write(PRIMARY_DATA, PRIMARY_VECTOR);
    pic_write(SECONDARY_DATA, SECONDARY_VECTOR);

    /* The primary expects a bit mask, the secondary its line number. */
    pic_write(PRIMARY_DATA, 1u << PIC_CASCADE_IRQ);
    pic_write(SECONDARY_DATA, PIC_CASCADE_IRQ);

    /* Use explicit end-of-interrupt commands once handlers are ready. */
    pic_write(PRIMARY_DATA, MODE_8086);
    pic_write(SECONDARY_DATA, MODE_8086);

    /* Initialization clears the masks. Keep all devices blocked for now. */
    mask_all();
}
