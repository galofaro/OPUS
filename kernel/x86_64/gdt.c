#include <stddef.h>
#include "gdt.h"

/* The x86-64 TSS stores three privilege stacks and seven interrupt stacks. */
struct task_state_segment
{
    uint32_t reserved0;
    uint64_t rsp[3];
    uint64_t reserved1;
    uint64_t ist[7];
    uint64_t reserved2;
    uint16_t reserved3;
    uint16_t io_map_base;
} __attribute__((packed));

/* A 64-bit TSS descriptor spans two consecutive GDT slots. */
struct tss_descriptor
{
    uint16_t limit_low;
    uint16_t base_low;
    uint8_t base_middle;
    uint8_t access;
    uint8_t limit_high_flags;
    uint8_t base_high;
    uint32_t base_upper;
    uint32_t reserved;
};

struct global_descriptor_table
{
    uint64_t null;
    uint64_t code;
    uint64_t data;
    struct tss_descriptor tss;
};

/* LGDT reads the limit followed immediately by the 64-bit base. */
struct gdt_pointer
{
    uint16_t limit;
    uint64_t base;
} __attribute__((packed));

_Static_assert(sizeof(struct task_state_segment) == 104, "Invalid TSS size");
_Static_assert(offsetof(struct task_state_segment, ist) == 36, "Invalid IST1");
_Static_assert(sizeof(struct gdt_pointer) == 10, "Invalid GDTR size");
_Static_assert(sizeof(struct global_descriptor_table) == 40, "Invalid GDT size");
_Static_assert(offsetof(struct global_descriptor_table, code) ==
               GDT_CODE_SELECTOR, "Invalid code selector");
_Static_assert(offsetof(struct global_descriptor_table, data) ==
               GDT_DATA_SELECTOR, "Invalid data selector");
_Static_assert(offsetof(struct global_descriptor_table, tss) ==
               GDT_TSS_SELECTOR, "Invalid TSS selector");

_Alignas(16) static struct task_state_segment boot_tss;
/* LTR writes the busy bit into the TSS descriptor. */
_Alignas(16) static struct global_descriptor_table boot_gdt;

/* Load the table, refresh the segment registers and select the TSS. */
extern void gdt_load(const struct gdt_pointer *pointer);

/* Load the boot CPU's GDT and TSS with the double-fault stack in IST1. */
void gdt_init(uintptr_t double_fault_stack_top)
{
    const uintptr_t base = (uintptr_t)&boot_tss;
    const struct gdt_pointer pointer =
    {
        .limit = sizeof(boot_gdt) - 1,
        .base = (uintptr_t)&boot_gdt
    };

    boot_tss.ist[GDT_DOUBLE_FAULT_IST - 1] = double_fault_stack_top;
    /* Place the I/O permission bitmap beyond the TSS limit. */
    boot_tss.io_map_base = sizeof(boot_tss);

    /* Ring-zero 64-bit code and writable data, both marked accessed. */
    boot_gdt.code = UINT64_C(0x00209b0000000000);
    boot_gdt.data = UINT64_C(0x0000930000000000);
    boot_gdt.tss.limit_low = sizeof(boot_tss) - 1;
    boot_gdt.tss.base_low = (uint16_t)base;
    boot_gdt.tss.base_middle = (uint8_t)(base >> 16);
    boot_gdt.tss.access = 0x89; /* Present, available 64-bit TSS. */
    boot_gdt.tss.base_high = (uint8_t)(base >> 24);
    boot_gdt.tss.base_upper = (uint32_t)(base >> 32);

    gdt_load(&pointer);
}
