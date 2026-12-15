#include "gdt.h"

.section .text
.global gdt_load
.type gdt_load, @function

/* A far return reloads CS and leaves the caller's return address intact. */
gdt_load:
    lgdt (%rdi)
    pushq $GDT_CODE_SELECTOR
    leaq .Lreload_segments(%rip), %rax
    pushq %rax
    lretq

.Lreload_segments:
    movw $GDT_DATA_SELECTOR, %ax
    movw %ax, %ss
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs

    movw $GDT_TSS_SELECTOR, %ax
    ltr %ax
    ret

.size gdt_load, .-gdt_load
.section .note.GNU-stack,"",@progbits
