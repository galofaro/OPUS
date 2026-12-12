#ifndef OPUS_EXCEPTIONS_H
#define OPUS_EXCEPTIONS_H

/* Install the invalid-opcode and page-fault exception gates. */
void exceptions_init(void);

#ifdef OPUS_TEST_PF
/* Issue the labeled kernel read for the page-fault diagnostic. */
void exceptions_test_page_fault(void);
#endif

#endif
