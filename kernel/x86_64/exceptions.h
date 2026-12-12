#ifndef OPUS_EXCEPTIONS_H
#define OPUS_EXCEPTIONS_H

/* Install the invalid-opcode, general-protection, and page-fault gates. */
void exceptions_init(void);

#ifdef OPUS_TEST_PF
/* Issue the labeled kernel read for the page-fault diagnostic. */
void exceptions_test_page_fault(void);
#endif

#ifdef OPUS_TEST_GP
/* Issue the labeled kernel read for the general-protection diagnostic. */
void exceptions_test_general_protection(void);
#endif

#endif
