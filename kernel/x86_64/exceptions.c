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
    KERNEL_INTERRUPT_GATE = 0x8e
};

static struct idt_gate idt[IDT_ENTRY_COUNT];

/* Populate vector 6 with the invalid-opcode handler's entry address. */
static void set_invalid_opcode_gate(uintptr_t handler_address,
                                    uint16_t code_selector)
{
    struct idt_gate *gate = &idt[INVALID_OPCODE_VECTOR];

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

/* Install the handler for the invalid-opcode exception. */
void exceptions_init(void)
{
    uint16_t code_selector;
    const struct idt_pointer pointer =
    {
        .limit = (uint16_t)(sizeof(idt) - 1),
        .base = (uintptr_t)idt
    };

    __asm__ volatile ("movw %%cs, %0" : "=r"(code_selector));
    set_invalid_opcode_gate((uintptr_t)exceptions_invalid_opcode_entry,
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

/* Display the invalid-opcode fault and the RIP saved by the CPU. */
void exceptions_report_invalid_opcode(uint64_t saved_rip)
{
    static const char hex[] = "0123456789ABCDEF";
    char line[] = "RIP 0x0000000000000000";

    for (unsigned i = 0; i < 16; ++i)
    {
        line[sizeof(line) - 2 - i] = hex[saved_rip & 0xf];
        saved_rip >>= 4;
    }

    display_clear_screen();
    draw_fault_line("INVALID OPCODE VECTOR 6", 16);
    draw_fault_line(line, 40);

}
