#ifndef OPUS_EXCEPTIONS_H
#define OPUS_EXCEPTIONS_H

/* Share the IDT vector numbers with the assembly entry points. */
#define INVALID_OPCODE_VECTOR 6
#define DOUBLE_FAULT_VECTOR 8
#define GENERAL_PROTECTION_VECTOR 13
#define PAGE_FAULT_VECTOR 14
#define FIRST_EXTERNAL_VECTOR 32
#define TIMER_VECTOR FIRST_EXTERNAL_VECTOR
#define IRQ7_VECTOR (FIRST_EXTERNAL_VECTOR + 7)
#define IRQ15_VECTOR (FIRST_EXTERNAL_VECTOR + 15)
#define IDT_ENTRY_COUNT 256

#ifndef __ASSEMBLER__
#include <stdint.h>

/* Return the double-fault stack reservation included in the kernel. */
uint64_t exceptions_double_fault_stack_bytes(void);

/* Install the supported exception gates and the external vector defaults. */
void exceptions_init(void);

#ifdef OPUS_TEST_PF
/* Issue the labeled kernel read for the page-fault diagnostic. */
void exceptions_test_page_fault(void);
#endif

#ifdef OPUS_TEST_GP
/* Issue the labeled kernel read for the general-protection diagnostic. */
void exceptions_test_general_protection(void);
#endif

#endif /* __ASSEMBLER__ */
#endif
