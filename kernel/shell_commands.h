#ifndef OPUS_SHELL_COMMANDS_H
#define OPUS_SHELL_COMMANDS_H

/* One command reply or directory line, including its terminator. */
enum
{
#ifdef OPUS_TEST_MEMMAP
    SHELL_REPLY_SIZE = 768
#else
    SHELL_REPLY_SIZE = 384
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

#ifdef OPUS_TEST_SCRIN
#include "scrin.h"
/* Return one root listing line when this slot is a live child. */
int shell_scrin_entry(unsigned id, char output[static SHELL_REPLY_SIZE]);
#endif

/* Compare a whole ASCII command with an uppercase spelling. */
int shell_command_equals(const char input[], const char expected[]);

/* Return a filename, an empty string, or null for another command. */
const char *shell_file_name(const char *command, const char *verb);

/* The reply text may refer to command, output, or static text. */
struct shell_reply shell_run_command(const char command[],
                                     char output[static SHELL_REPLY_SIZE],
                                     unsigned columns);

#endif
