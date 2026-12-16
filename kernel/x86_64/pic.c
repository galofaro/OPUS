#include <stdint.h>
#include "pic.h"
#include "exceptions.h"
#include "paging.h"

enum
{
    PRIMARY_DATA = 0x21,
    SECONDARY_DATA = 0xa1,
    INIT_WITH_ICW4 = 0x11,
    MODE_8086 = 0x01,
    MASK_ALL = 0xff,
    TIMER_LINE = 1u << 0,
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

/* Open only an existing ExtINT route from the PIC to the boot CPU. */
static int open_pic_input(uintptr_t base)
{
    volatile uint32_t *lint0 = (volatile uint32_t *)(base + 0x350);
    const uint32_t delivery_mode = 7u << 8;
    const uint32_t masked = 1u << 16;
    uint32_t value = *lint0;

    if ((value & delivery_mode) != delivery_mode)
    {
        return 0;
    }
    *lint0 = value & ~masked;
    return (*lint0 & masked) == 0;
}

/* With xAPIC active, firmware can leave the legacy input masked. */
static int prepare_pic_route(void)
{
    uint32_t eax, ebx, ecx, edx;
    __asm__ volatile ("cpuid" : "=a"(eax), "=b"(ebx), "=c"(ecx),
                      "=d"(edx) : "a"(1));
    if (!(edx & (1u << 9)))
    {
        return 1;
    }

    /* IA32_APIC_BASE gives the local controller's mode and address. */
    __asm__ volatile ("rdmsr" : "=a"(eax), "=d"(edx) : "c"(0x1b));
    if (!(eax & (1u << 11)))
    {
        return 1;
    }
    if (eax & (1u << 10))
    {
        return 0; /* x2APIC does not use the memory-mapped interface. */
    }
    uint64_t base = ((uint64_t)edx << 32) | (eax & 0xfffff000u);
    return paging_visit_device(base, open_pic_input);
}

/* Clear only the timer mask bit. The secondary PIC stays masked. */
int pic_enable_timer(void)
{
    if (!prepare_pic_route())
    {
        return 0;
    }
    pic_write(PRIMARY_DATA, MASK_ALL & ~TIMER_LINE);
    return 1;
}
