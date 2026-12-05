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

.section .note.GNU-stack,"",@progbits
