#ifndef OPUS_SHELL_COMMANDS_H
#define OPUS_SHELL_COMMANDS_H

enum
{
#ifdef OPUS_TEST_READ
    /* Six port lines with serials and geometry, plus the fixture result. */
    SHELL_PORT_SPACE = 6 * 128 + 128,
#elif defined(OPUS_TEST_PCI)
    SHELL_PORT_SPACE = 6 * 40,
#else
    SHELL_PORT_SPACE = 0,
#endif
    SHELL_BASE_REPLY_SIZE = SHELL_PORT_SPACE + 144 + 2 * 20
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

enum shell_action
{
    SHELL_PRINT,
    SHELL_EDIT,
    SHELL_DIR,
    SHELL_TYPE,
    SHELL_CONFIRM_SHUTDOWN,
    SHELL_CLEAR,
    SHELL_CONFIRM_REBOOT
};

struct shell_reply
{
    const char *text;
    enum shell_action action;
};

#ifdef OPUS_TEST_PCI
#ifdef OPUS_TEST_SCRIN
#include "scrin.h"
/* Return one root listing line when this slot is a live child. */
int shell_scrin_entry(unsigned id, char output[static SHELL_REPLY_SIZE]);
#endif
/* Format the saved controller snapshot at startup. */
void shell_pci_report(char output[static SHELL_REPLY_SIZE]);
#endif

/* Return a filename, an empty string, or null for another command. */
const char *shell_file_name(const char *command, const char *verb);

/* The reply text may refer to command, output, or static text. */
struct shell_reply shell_run_command(const char command[],
                                     char output[static SHELL_REPLY_SIZE],
                                     unsigned columns);

#endif
