#include "pic.h"

.section .bss
.balign 8
.type timer_tick_count, @object
timer_tick_count:
    .zero 8
.size timer_tick_count, .-timer_tick_count

.section .text
.global timer_irq_entry
.type timer_irq_entry, @function

/* IRQ 0 reaches only the primary PIC. IRETQ restores the saved flags. */
timer_irq_entry:
    pushq %rax
    incq timer_tick_count(%rip)
    movb $PIC_END_OF_INTERRUPT, %al
    outb %al, $PIC_PRIMARY_COMMAND
    popq %rax
    iretq

.size timer_irq_entry, .-timer_irq_entry

.global timer_ticks
.type timer_ticks, @function
/* Return a snapshot without changing the interrupt counter. */
timer_ticks:
    movq timer_tick_count(%rip), %rax
    ret
.size timer_ticks, .-timer_ticks
.section .note.GNU-stack,"",@progbits
