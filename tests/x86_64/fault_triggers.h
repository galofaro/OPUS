#ifndef OPUS_FAULT_TRIGGERS_H
#define OPUS_FAULT_TRIGGERS_H

/* Trigger the selected startup fault before interrupts are enabled. */
void fault_triggers_boot(void);

/* Read an unmapped address for PFTEST. */
void fault_triggers_page_fault(void);

/* Read a noncanonical address for GPTEST. */
void fault_triggers_general_protection(void);

#endif
