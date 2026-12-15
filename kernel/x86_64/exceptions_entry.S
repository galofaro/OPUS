#include "exceptions.h"

.section .text
.global exceptions_invalid_opcode_entry
.type exceptions_invalid_opcode_entry, @function

/* #UD saves RIP at the top of the stack and supplies no error code. */
exceptions_invalid_opcode_entry:
    movl $INVALID_OPCODE_VECTOR, %edi
    movq (%rsp), %rsi
    xorl %edx, %edx
    xorl %ecx, %ecx
    jmp .Lreport_and_halt

.size exceptions_invalid_opcode_entry, .-exceptions_invalid_opcode_entry

.global exceptions_double_fault_entry
.type exceptions_double_fault_entry, @function

/* #DF pushes a zero error code above the saved RIP on IST1. */
exceptions_double_fault_entry:
    movl $DOUBLE_FAULT_VECTOR, %edi
    movq 8(%rsp), %rsi
    movq (%rsp), %rdx
    xorl %ecx, %ecx
    jmp .Lreport_and_halt

.size exceptions_double_fault_entry, .-exceptions_double_fault_entry

.global exceptions_general_protection_entry
.type exceptions_general_protection_entry, @function

/* #GP saves an error code above RIP and supplies no fault address. */
exceptions_general_protection_entry:
    movl $GENERAL_PROTECTION_VECTOR, %edi
    movq 8(%rsp), %rsi
    movq (%rsp), %rdx
    xorl %ecx, %ecx
    jmp .Lreport_and_halt

.size exceptions_general_protection_entry, .-exceptions_general_protection_entry

.global exceptions_page_fault_entry
.type exceptions_page_fault_entry, @function

/* #PF also records the faulting address in CR2. */
exceptions_page_fault_entry:
    movq %cr2, %rcx
    movl $PAGE_FAULT_VECTOR, %edi
    movq 8(%rsp), %rsi
    movq (%rsp), %rdx

.size exceptions_page_fault_entry, .-exceptions_page_fault_entry

/* Call C with vector, saved RIP, error code and fault address. */
.Lreport_and_halt:
    cld
    andq $-16, %rsp
    call exceptions_report

1:
    hlt
    jmp 1b

/* Each table entry points to a stub that supplies its own vector number. */
.section .rodata
.balign 8
.global exceptions_external_entries
.type exceptions_external_entries, @object
exceptions_external_entries:
.text
.set .Lvector, FIRST_EXTERNAL_VECTOR
.rept IDT_ENTRY_COUNT - FIRST_EXTERNAL_VECTOR
    .pushsection .rodata
    .quad 2f
    .popsection
2:
    movl $.Lvector, %edi
    jmp .Lunexpected_external
    .set .Lvector, .Lvector + 1
.endr
.pushsection .rodata
.size exceptions_external_entries, .-exceptions_external_entries
.popsection

/* External interrupts save RIP at the top of the stack. */
.Lunexpected_external:
    movq (%rsp), %rsi
    xorl %edx, %edx
    xorl %ecx, %ecx
    jmp .Lreport_and_halt

.section .note.GNU-stack,"",@progbits
