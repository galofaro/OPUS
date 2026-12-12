#include <stdint.h>
#include "exceptions.h"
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
    IDT_ENTRY_COUNT = 256,
    INVALID_OPCODE_VECTOR = 6,
    GENERAL_PROTECTION_VECTOR = 13,
    PAGE_FAULT_VECTOR = 14,
    KERNEL_INTERRUPT_GATE = 0x8e
};

static struct idt_gate idt[IDT_ENTRY_COUNT];

/* Install a kernel interrupt gate at the given vector. */
static void set_interrupt_gate(uint64_t vector, uintptr_t handler_address,
                                    uint16_t code_selector)
{
    struct idt_gate *gate = &idt[vector];

    gate->offset_low = (uint16_t)handler_address;
    gate->code_selector = code_selector;
    gate->ist = 0;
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

/* Assembly entry point for the general-protection exception. */
extern void exceptions_general_protection_entry(void);

/* Assembly entry point for the page-fault exception. */
extern void exceptions_page_fault_entry(void);

/* Install the invalid-opcode, general-protection, and page-fault gates. */
void exceptions_init(void)
{
    uint16_t code_selector;
    const struct idt_pointer pointer =
    {
        .limit = (uint16_t)(sizeof(idt) - 1),
        .base = (uintptr_t)idt
    };

    __asm__ volatile ("movw %%cs, %0" : "=r"(code_selector));

    set_interrupt_gate(INVALID_OPCODE_VECTOR,
            (uintptr_t)exceptions_invalid_opcode_entry,
            code_selector);
    set_interrupt_gate(GENERAL_PROTECTION_VECTOR,
            (uintptr_t)exceptions_general_protection_entry,
            code_selector);
    set_interrupt_gate(PAGE_FAULT_VECTOR,
            (uintptr_t)exceptions_page_fault_entry,
            code_selector);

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

/* Display the invalid-opcode fault and the RIP saved by the CPU. */
void exceptions_report_invalid_opcode(uint64_t saved_rip)
{
    char line[] = "RIP 0x0000000000000000";
    write_hex64(line + sizeof("RIP 0x") -1, saved_rip);

    display_clear_screen();
    draw_fault_line("INVALID OPCODE VECTOR 6", 16);
    draw_fault_line(line, 40);

}

/* Display the general-protection fault, saved RIP, and CPU error code. */
void exceptions_report_general_protection(uint64_t saved_rip,
                                            uint64_t error_code)
{
    char rip_line[] = "RIP 0x0000000000000000";
    char error_line[] = "ERROR 0x0000000000000000";

    write_hex64(rip_line + sizeof("RIP 0x") - 1, saved_rip);
    write_hex64(error_line + sizeof("ERROR 0x") -1, error_code);

    display_clear_screen();
    draw_fault_line("GENERAL PROTECTION FAULT VECTOR 13", 16);
    draw_fault_line(rip_line, 40);
    draw_fault_line(error_line, 64);
}

/* Display the page-fault vector, saved RIP, fault address, and error code. */
void exceptions_report_page_fault(uint64_t saved_rip, uint64_t error_code,
                                  uint64_t fault_address)
{
    char rip_line[] = "RIP 0x0000000000000000";
    char cr2_line[] = "CR2 0x0000000000000000";
    char error_line[] = "ERROR 0x0000000000000000";

    write_hex64(rip_line + sizeof("RIP 0x") - 1, saved_rip);
    write_hex64(cr2_line + sizeof("CR2 0x") - 1, fault_address);
    write_hex64(error_line + sizeof("ERROR 0x") - 1, error_code);

    display_clear_screen();
    draw_fault_line("PAGE FAULT VECTOR 14", 16);
    draw_fault_line(rip_line, 40);
    draw_fault_line(cr2_line, 64);
    draw_fault_line(error_line, 88);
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
