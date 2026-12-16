#include <stdint.h>
#include "exceptions.h"
#include "gdt.h"
#include "display.h"

struct idt_gate
{
    uint16_t offset_low;
    uint16_t code_selector;
    uint8_t ist;
    uint8_t attributes;
    uint16_t offset_middle;
    uint32_t offset_high;
    uint32_t reserved;
};

_Static_assert(sizeof(struct idt_gate) == 16, "IDT gate must be 16 bytes");

enum
{
    KERNEL_INTERRUPT_GATE = 0x8e
};

static struct idt_gate idt[IDT_ENTRY_COUNT];

/* IST1 starts at the upper end of this downward-growing stack. */
_Alignas(4096) static uint8_t double_fault_stack[8 * 1024];

/* Return the double-fault stack reservation included in the kernel. */
uint64_t exceptions_double_fault_stack_bytes(void)
{
    return sizeof(double_fault_stack);
}

/* Install a kernel interrupt gate at the given vector. */
static void set_interrupt_gate(uint64_t vector, uintptr_t handler_address,
                               uint16_t code_selector, uint8_t ist)
{
    struct idt_gate *gate = &idt[vector];

    gate->offset_low = (uint16_t)handler_address;
    gate->code_selector = code_selector;
    gate->ist = ist;
    gate->attributes = KERNEL_INTERRUPT_GATE;
    gate->offset_middle = (uint16_t)(handler_address >> 16);
    gate->offset_high = (uint32_t)(handler_address >> 32);
    gate->reserved = 0;
}

/* LIDT reads a two-byte limit immediately followed by an eight-byte base. */
struct idt_pointer
{
    uint16_t limit;
    uint64_t base;
} __attribute__((packed));

_Static_assert(sizeof(struct idt_pointer) == 10,
        "IDT pointer must be 10 bytes");

/* Assembly entry point for the invalid-opcode exception. */
extern void exceptions_invalid_opcode_entry(void);

/* Assembly entry point for a double fault on the emergency stack. */
extern void exceptions_double_fault_entry(void);

/* Assembly entry point for the general-protection exception. */
extern void exceptions_general_protection_entry(void);

/* Assembly entry point for the page-fault exception. */
extern void exceptions_page_fault_entry(void);

/* Returning assembly handler for timer IRQ 0. */
extern void timer_irq_entry(void);

/* Check the primary PIC for a spurious IRQ 7. */
extern void pic_irq7_entry(void);

/* Check the secondary PIC for a spurious IRQ 15. */
extern void pic_irq15_entry(void);

/* Assembly entry addresses in ascending external vector order. */
extern const uintptr_t exceptions_external_entries[];

/* Install the supported exception gates and the external vector defaults. */
void exceptions_init(void)
{
    uint16_t code_selector;
    const struct idt_pointer pointer =
    {
        .limit = (uint16_t)(sizeof(idt) - 1),
        .base = (uintptr_t)idt
    };

    gdt_init((uintptr_t)(double_fault_stack + sizeof(double_fault_stack)));
    __asm__ volatile ("movw %%cs, %0" : "=r"(code_selector));

    set_interrupt_gate(INVALID_OPCODE_VECTOR,
            (uintptr_t)exceptions_invalid_opcode_entry,
            code_selector, 0);
    set_interrupt_gate(DOUBLE_FAULT_VECTOR,
            (uintptr_t)exceptions_double_fault_entry,
            code_selector, GDT_DOUBLE_FAULT_IST);
    set_interrupt_gate(GENERAL_PROTECTION_VECTOR,
            (uintptr_t)exceptions_general_protection_entry,
            code_selector, 0);
    set_interrupt_gate(PAGE_FAULT_VECTOR,
            (uintptr_t)exceptions_page_fault_entry,
            code_selector, 0);

    for (unsigned i = 0; i < IDT_ENTRY_COUNT - FIRST_EXTERNAL_VECTOR; ++i)
    {
        set_interrupt_gate(FIRST_EXTERNAL_VECTOR + i,
                           exceptions_external_entries[i], code_selector, 0);
    }

    /* Override the defaults for the timer and possible spurious IRQs. */
    set_interrupt_gate(TIMER_VECTOR, (uintptr_t)timer_irq_entry,
                       code_selector, 0);
    set_interrupt_gate(IRQ7_VECTOR, (uintptr_t)pic_irq7_entry,
                       code_selector, 0);
    set_interrupt_gate(IRQ15_VECTOR, (uintptr_t)pic_irq15_entry,
                       code_selector, 0);

    __asm__ volatile ("lidt %0" : : "m"(pointer) : "memory");
}

/* Draw one diagnostic line within the active framebuffer. */
static void draw_fault_line(const char *text, unsigned y)
{
    unsigned x = 16;
    uint64_t width = display_width();

    if (y + DISPLAY_CELL_HEIGHT > display_height())
    {
        return;
    }

    while (*text != '\0' && x + DISPLAY_CELL_WIDTH <= width)
    {
        display_draw_char((unsigned char)*text, x, y);
        x += DISPLAY_CELL_WIDTH;
        ++text;
    }
}

/* Fill 16 digit positions with the hexadecimal representation of value. */
static void write_hex64(char digits[16], uint64_t value)
{
    static const char hex[] = "0123456789ABCDEF";

    for (unsigned i = 0; i < 16; ++i)
    {
        digits[15 - i] = hex[value & 0xf];
        value >>= 4;
    }
}

/* Select the heading for the vector supplied by the entry point. */
static const char *fault_heading(uint64_t vector)
{
    switch (vector)
    {
        case INVALID_OPCODE_VECTOR:
            return "INVALID OPCODE VECTOR 6";
        case DOUBLE_FAULT_VECTOR:
            return "DOUBLE FAULT VECTOR 8";
        case GENERAL_PROTECTION_VECTOR:
            return "GENERAL PROTECTION FAULT VECTOR 13";
        case PAGE_FAULT_VECTOR:
            return "PAGE FAULT VECTOR 14";
        default:
            return "UNKNOWN EXCEPTION";
    }
}

/* Show the two or three decimal digits of an unassigned external vector. */
static void draw_external_heading(unsigned vector)
{
    char line[] = "UNEXPECTED INTERRUPT VECTOR 000";
    char *digit = line + sizeof("UNEXPECTED INTERRUPT VECTOR ") - 1;

    if (vector >= 100)
    {
        *digit++ = '0' + vector / 100;
    }
    *digit++ = '0' + vector / 10 % 10;
    *digit++ = '0' + vector % 10;
    *digit = '\0';
    draw_fault_line(line, 16);
}

/* Show the saved RIP and any additional fields supplied by the CPU. */
void exceptions_report(uint64_t vector, uint64_t saved_rip,
                       uint64_t error_code, uint64_t fault_address)
{
    char rip_line[] = "RIP 0x0000000000000000";
    write_hex64(rip_line + sizeof("RIP 0x") - 1, saved_rip);

    display_clear_screen();
    if (vector >= FIRST_EXTERNAL_VECTOR && vector < IDT_ENTRY_COUNT)
    {
        draw_external_heading(vector);
    }
    else
    {
        draw_fault_line(fault_heading(vector), 16);
    }
    draw_fault_line(rip_line, 40);

    unsigned error_y = 64;
    if (vector == PAGE_FAULT_VECTOR)
    {
        char cr2_line[] = "CR2 0x0000000000000000";
        write_hex64(cr2_line + sizeof("CR2 0x") - 1, fault_address);
        draw_fault_line(cr2_line, 64);
        error_y = 88;
    }

    if (vector == DOUBLE_FAULT_VECTOR || vector == GENERAL_PROTECTION_VECTOR ||
        vector == PAGE_FAULT_VECTOR)
    {
        char error_line[] = "ERROR 0x0000000000000000";
        write_hex64(error_line + sizeof("ERROR 0x") - 1, error_code);
        draw_fault_line(error_line, error_y);
    }
}

#ifdef OPUS_TEST_PF
/* Read one byte at the candidate address for the page-fault test. */
void exceptions_test_page_fault(void)
{
    const uintptr_t address = UINT64_C(0xffffc00000000000);

    __asm__ volatile (
        "opus_test_pf_read:\n\t"
        "movb (%0), %%al"
        :
        : "r"(address)
        : "rax", "memory"
    );
}
#endif

#ifdef OPUS_TEST_GP
/* Read one byte through a noncanonical address to raise vector 13. */
void exceptions_test_general_protection(void)
{
    const uintptr_t address = UINT64_C(0x8000000000000000);

    __asm__ volatile (
        "opus_test_gp_read:\n\t"
        "movb (%0), %%al"
        :
        : "c"(address)
        : "rax", "memory"
    );
}
#endif
