#include "fault_triggers.h"
#include <stdint.h>

#ifdef OPUS_TEST_BOOT_FAULT
/**
 * fault_triggers_boot() - Exercise the selected startup exception path
 *
 * Keep each label at the address expected in the saved interrupt frame.
 */
void fault_triggers_boot(void)
{
#ifdef OPUS_TEST_DF
    /* Reading the unmapped stack faults. Saving the page-fault frame
     * on that same page faults again, so the CPU must use IST1. */
    __asm__ volatile (
        "movabsq $0xffffc00000001000, %rsp\n\t"
        "opus_test_df_read:\n\t"
        "movb -8(%rsp), %al\n\t"
        "1: hlt\n\t"
        "jmp 1b"
    );
    __builtin_unreachable();
#endif
#ifdef OPUS_TEST_UNEXPECTED
    /* INT saves the address immediately after the instruction. */
    __asm__ volatile (
        "int $0xf0\n\t"
        "opus_test_unexpected_resume:\n\t"
        "nop"
        ::: "memory"
    );
#endif
#ifdef OPUS_TEST_UD2
    __asm__ volatile (
        "opus_test_ud2:\n\t"
        "ud2"
        ::: "memory"
    );
#endif
}
#endif

#ifdef OPUS_TEST_PF
/**
 * fault_triggers_page_fault() - Read an unmapped byte to raise vector 14
 */
void fault_triggers_page_fault(void)
{
    const uintptr_t address = UINT64_C(0xffffc00000000000);

    __asm__ volatile (
        "opus_test_pf_read:\n\t"
        "movb (%0), %%al"
        :
        : "r"(address)
        : "rax", "memory"
    );
}
#endif

#ifdef OPUS_TEST_GP
/**
 * fault_triggers_general_protection() - Use a noncanonical address for #GP
 */
void fault_triggers_general_protection(void)
{
    const uintptr_t address = UINT64_C(0x8000000000000000);

    __asm__ volatile (
        "opus_test_gp_read:\n\t"
        "movb (%0), %%al"
        :
        : "c"(address)
        : "rax", "memory"
    );
}
#endif
