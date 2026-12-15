#ifndef OPUS_GDT_H
#define OPUS_GDT_H

/* Byte offsets of the kernel descriptors in the GDT. */
#define GDT_CODE_SELECTOR 0x08
#define GDT_DATA_SELECTOR 0x10
#define GDT_TSS_SELECTOR  0x18

#ifndef __ASSEMBLER__
#include <stdint.h>

/* IDT gates number the seven TSS stack pointers from one. */
#define GDT_DOUBLE_FAULT_IST 1

/* Load the boot CPU's GDT and TSS with the double-fault stack in IST1. */
void gdt_init(uintptr_t double_fault_stack_top);
#endif

#endif
