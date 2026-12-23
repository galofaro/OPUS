#include "shell_commands.h"
#include "display.h"
#include "version.h"
#include "memory.h"
#include "x86_64/exceptions.h"
#ifdef OPUS_DIAGNOSTIC_COMMANDS
#include "diagnostic_commands.h"
#endif
#include "format.h"
#ifdef OPUS_TEST_SCRIN
#include "x86_64/ahci.h"
#endif

enum
{
    BYTES_PER_KIB = 1024
};

/**
 * shell_command_equals() - Compare a complete command ignoring ASCII case
 *
 * @input:    Terminated command as typed
 * @expected: Uppercase spelling
 *
 * Return: One for an exact match after case folding, zero otherwise.
 */
int shell_command_equals(const char input[], const char expected[])
{
    unsigned i = 0;

    while (input[i] != '\0')
    {
        char ch = input[i];

        if (ch >= 'a' && ch <= 'z')
        {
            ch = (char)(ch - 'a' + 'A');
        }

        if (ch != expected[i])
        {
            return 0;
        }

        ++i;
    }

    return expected[i] == '\0';
}

/**
 * shell_file_name() - Match a four-letter verb without folding its argument
 *
 * @command: Terminated input
 * @verb:    EDIT or TYPE
 *
 * Return: Filename, empty string or null for another command.
 */
const char *shell_file_name(const char *command, const char *verb)
{
    char word[5];
    unsigned i = 0;
    while (i < 4 && command[i])
    {
        word[i] = command[i];
        ++i;
    }
    word[i] = 0;
    if (!shell_command_equals(word, verb) || (command[i] && command[i] != ' '))
    {
        return 0;
    }
    while (command[i] == ' ')
    {
        ++i;
    }
    return command + i;
}

#ifdef OPUS_TEST_SCRIN
/* Format one validated root child at a time within the shell reply bound. */
int shell_scrin_entry(unsigned id, char output[static SHELL_REPLY_SIZE])
{
    const struct ahci_inventory *report = ahci_inventory();
    const struct scrin_volume *v = &report->volume;
    if (report->error || report->io_error || !v->generation ||
        !id || id >= SCRIN_RECORDS)
    {
        return 0;
    }
    const struct scrin_entry *e = v->entries + id;
    if (!e->type || e->parent)
    {
        return 0;
    }
    struct format_buffer line;
    format_init(&line, output, SHELL_REPLY_SIZE);
    format_text(&line, e->name);
    if (e->type == SCRIN_DIRECTORY)
    {
        format_text(&line, " <DIR>");
    }
    else
    {
        format_text(&line, " ");
        format_decimal(&line, e->length);
        format_text(&line, " BYTES");
    }
    if (line.failed)
    {
        format_init(&line, output, SHELL_REPLY_SIZE);
        format_text(&line, "DIRECTORY LINE TOO LONG");
    }
    return 1;
}
#endif

/* Format core, framebuffer, and allocated memory accounting. */
static void format_memory_reply(struct format_buffer *buffer)
{
    uint64_t kernel_kib = memory_kernel_bytes() / BYTES_PER_KIB;
    uint64_t stack_kib = memory_stack_bytes() / BYTES_PER_KIB;
    uint64_t df_stack_kib = exceptions_double_fault_stack_bytes()
                          / BYTES_PER_KIB;
    uint64_t core_kib = kernel_kib + stack_kib;
    uint64_t allocated_kib = memory_allocated_bytes() / BYTES_PER_KIB;
    uint64_t total_kib = core_kib + allocated_kib;

    format_text(buffer, "KERNEL: ");
    format_decimal(buffer, kernel_kib);
    format_text(buffer, " KIB STACK: ");
    format_decimal(buffer, stack_kib);
    format_text(buffer, " KIB CORE: ");
    format_decimal(buffer, core_kib);
    format_text(buffer, " KIB\nDF STACK: ");
    format_decimal(buffer, df_stack_kib);
    format_text(buffer, " KIB (INCLUDED IN KERNEL)\nFRAMEBUFFER: ");
    format_decimal(buffer, display_framebuffer_bytes());
    format_text(buffer, " BYTES");
    format_text(buffer, "\nALLOCATED: ");
    format_decimal(buffer, allocated_kib);
    format_text(buffer, " KIB TOTAL: ");
    format_decimal(buffer, total_kib);
    format_text(buffer, " KIB");
#ifdef OPUS_TEST_MEMMAP
    diagnostic_memory(buffer);
#endif
}

/* Return the reply and let the shell handle the screen and prompt. */
struct shell_reply shell_run_command(const char command[],
                                     char output[static SHELL_REPLY_SIZE],
                                     unsigned columns)
{
    struct format_buffer buffer;
    format_init(&buffer, output, SHELL_REPLY_SIZE);
    const char *reply = command;

    const char *name = shell_file_name(command, "EDIT");
    if (name)
    {
        return (struct shell_reply){ .text = name, .action = SHELL_EDIT };
    }

    name = shell_file_name(command, "TYPE");
    if (name)
    {
        if (!*name)
        {
            return (struct shell_reply){ .text = "USAGE: TYPE NAME" };
        }
        return (struct shell_reply){ .text = name, .action = SHELL_TYPE };
    }
    if (shell_command_equals(command, "DIR"))
    {
        return (struct shell_reply){ .text = "", .action = SHELL_DIR };
    }
    if (shell_command_equals(command, "SHUTDOWN"))
    {
        return (struct shell_reply)
        {
            .text = "SHUT DOWN COMPUTER? (Y/N)",
            .action = SHELL_CONFIRM_SHUTDOWN
        };
    }

    if (shell_command_equals(command, "CLEAR"))
    {
        return (struct shell_reply){ .text = "", .action = SHELL_CLEAR };
    }

    if (shell_command_equals(command, "REBOOT"))
    {
        return (struct shell_reply){
            .text = "REBOOT COMPUTER? (Y/N)",
            .action = SHELL_CONFIRM_REBOOT
        };
    }

    if (shell_command_equals(command, "HELP"))
    {
        static const char help_list[] = "COMMANDS HELP VERSION MEMORY CLEAR"
        " REBOOT SHUTDOWN"
        "\nDIR          LIST FILES AND SIZES"
        "\nTYPE NAME    SHOW TEXT"
        "\nEDIT [NAME]  VIGIL - F2 SAVE  ESC EXIT";
#ifdef OPUS_DIAGNOSTIC_COMMANDS
        format_text(&buffer, help_list);
        diagnostic_help(&buffer);
        reply = output;
#else
        reply = help_list;
#endif
    }
    else if (shell_command_equals(command, "VERSION"))
    {
        reply = OPUS_VERSION_BANNER;
    }
    else if (shell_command_equals(command, "MEMORY"))
    {
        format_memory_reply(&buffer);
        reply = output;
    }
    else if (command[0] != '\0')
    {
        static const char unknown[] = "UNKNOWN COMMAND";

        reply = columns >= sizeof(unknown) - 1 ? unknown : "X";
#ifdef OPUS_DIAGNOSTIC_COMMANDS
        const char *result = diagnostic_command(command, &buffer);
        if (result)
        {
            reply = result;
        }
#endif
    }

    if (buffer.failed)
    {
        reply = "REPLY TOO LONG";
    }
    return (struct shell_reply){ .text = reply };
}
