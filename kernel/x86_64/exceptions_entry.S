.section .text
.global exceptions_invalid_opcode_entry
.type exceptions_invalid_opcode_entry, @function

/* Pass the faulting RIP to the C reporter, then halt. */
exceptions_invalid_opcode_entry:
    movq (%rsp), %rdi
    cld
    andq $-16, %rsp
    call exceptions_report_invalid_opcode

1:
    hlt
    jmp 1b

.size exceptions_invalid_opcode_entry, .-exceptions_invalid_opcode_entry

.global exceptions_general_protection_entry
.type exceptions_general_protection_entry, @function

/* Pass the saved RIP and CPU error code to the C reporter, then halt. */
exceptions_general_protection_entry:
    movq 8(%rsp), %rdi
    movq (%rsp), %rsi
    cld
    andq $-16, %rsp
    call exceptions_report_general_protection

1:
    hlt
    jmp 1b

.size exceptions_general_protection_entry, .-exceptions_general_protection_entry

.global exceptions_page_fault_entry
.type exceptions_page_fault_entry, @function

/* Pass the saved RIP, error code, and fault address to the C reporter. */
exceptions_page_fault_entry:
    movq 8(%rsp), %rdi
    movq (%rsp), %rsi
    movq %cr2, %rdx
    cld
    andq $-16, %rsp
    call exceptions_report_page_fault

1:
    hlt
    jmp 1b

.size exceptions_page_fault_entry, .-exceptions_page_fault_entry

.section .note.GNU-stack,"",@progbits
