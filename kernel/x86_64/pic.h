#ifndef OPUS_PIC_H
#define OPUS_PIC_H

/* Shared by the PIC setup and the assembly interrupt handler. */
#define PIC_PRIMARY_COMMAND 0x20
#define PIC_SECONDARY_COMMAND 0xa0
#define PIC_CASCADE_IRQ 2
#define PIC_END_OF_INTERRUPT 0x20
#define PIC_CASCADE_EOI (0x60 | PIC_CASCADE_IRQ)
#define PIC_READ_ISR 0x0b
#define PIC_READ_IRR 0x0a
#define PIC_LINE_7_BIT 0x80

#ifndef __ASSEMBLER__
/* Remap both 8259s with CPU interrupts disabled. Leave every IRQ masked. */
void pic_init(void);

/* Allow only IRQ 0 if the legacy PIC route is available. */
int pic_enable_timer(void);
#endif

#endif
