#ifndef OPUS_SHELL_COMMANDS_H
#define OPUS_SHELL_COMMANDS_H

enum
{
    SHELL_BASE_REPLY_SIZE = 144 + 2 * 20
        + 20 + (sizeof("\nDF STACK:  KIB (INCLUDED IN KERNEL)") - 1)
        + (sizeof("\nALLOCATED:  KIB TOTAL:  KIB") - 1),
#ifdef OPUS_TEST_MEMMAP
    SHELL_REPLY_SIZE = SHELL_BASE_REPLY_SIZE + 5 * 20
        + (sizeof(" MAP ENTRIES: USABLE: KIB"
                   " ENTRY 0 BASE: LENGTH: TYPE: ") - 1)
        + 20 + (sizeof(" CANDIDATE PAGES: ") - 1)
        + (sizeof("\nPOOL BASE: FREE: ") - 1) + 20 + 1,
#else
    SHELL_REPLY_SIZE = SHELL_BASE_REPLY_SIZE,
#endif
};

/* Run a command. Its reply may refer to command, output, or static text. */
const char *shell_run_command(const char command[],
                              char output[static SHELL_REPLY_SIZE],
                              unsigned columns);

#endif
