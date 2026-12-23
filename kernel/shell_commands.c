#include "shell_commands.h"
#include "display.h"
#include "version.h"
#include "memory.h"
#include "x86_64/exceptions.h"
#include "x86_64/paging.h"
#include "format.h"
#ifdef OPUS_TEST_SCRIN
#include "x86_64/ahci.h"
#endif

enum
{
    BYTES_PER_KIB = 1024
};

/* Match typed ASCII letters against a complete uppercase command name. */
static int command_equals(const char input[], const char expected[])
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
    if (!command_equals(word, verb) || (command[i] && command[i] != ' '))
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

#ifdef OPUS_TEST_PAGING
/* Report the raw PML4 entry for the F3a test address. */
static const char *reply_to_root_entry(struct format_buffer *buffer)
{
    uint64_t entry;

    if (!paging_read_test_root_entry(&entry))
    {
        return "PML4 ENTRY UNAVAILABLE";
    }

    char *reply = buffer->next;
    format_text(buffer, "PML4 ENTRY ");
    format_decimal(buffer, entry);
    return reply;
}

/* Map the F3a test page and report its data frame's physical address. */
static const char *reply_to_map_test(struct format_buffer *buffer)
{
    uint64_t data_phys = paging_map_test_page();

    if (data_phys == 0)
    {
        return "MAPTEST FAILED";
    }

    char *reply = buffer->next;
    format_text(buffer, "DATA FRAME PHYS ");
    format_decimal(buffer, data_phys);
    return reply;
}

/* Report whether the test mapping and its frames were released. */
static const char *reply_to_unmap_test(void)
{
    switch (paging_unmap_test_page())
    {
        case PAGING_UNMAP_OK:
            return "TEST PAGE UNMAPPED AND FRAMES RELEASED";
        case PAGING_UNMAP_INACTIVE:
            return "NO TEST FRAMES HELD";
        case PAGING_UNMAP_ROOT_CHANGED:
            return "DETACH FAILED - FRAMES RETAINED";
        case PAGING_UNMAP_RELEASE_FAILED:
            return "FRAME RELEASE INCOMPLETE";
    }
    return "UNMAPTEST FAILED";
}
#endif

#ifdef OPUS_TEST_MEMMAP
/* Append the selected memory map entry or explain why it cannot be read. */
static void append_map_entry(struct format_buffer *buffer, uint64_t index)
{
    struct memory_range range;

    if (index >= memory_map_entry_count())
    {
        format_text(buffer, "MAP INDEX OUT OF RANGE");
        return;
    }

    if (!memory_read_range(index, &range))
    {
        format_text(buffer, "MAP ENTRY UNAVAILABLE");
        return;
    }

    format_text(buffer, "ENTRY ");
    format_decimal(buffer, index);
    format_text(buffer, " BASE: ");
    format_decimal(buffer, range.base);
    format_text(buffer, " LENGTH: ");
    format_decimal(buffer, range.length);
    format_text(buffer, " TYPE: ");
    format_decimal(buffer, range.type);
}

/* Claim one pool page and report its physical address. */
static void reply_to_alloc(struct format_buffer *buffer)
{
    uint64_t address = memory_allocate_page();

    if (address == 0)
    {
        format_text(buffer, "NO FREE POOL PAGE");
        return;
    }

    format_text(buffer, "ALLOCATED PHYS: ");
    format_decimal(buffer, address);
}

/* Recognize MAP as a whole command word, allowing mixed case. */
static int is_map_command(const char input[])
{
    return (input[0] == 'M' || input[0] == 'm') &&
           (input[1] == 'A' || input[1] == 'a') &&
           (input[2] == 'P' || input[2] == 'p') &&
           (input[3] == ' ' || input[3] == '\0');
}

/* Recognize FREE as a whole command word, allowing mixed case. */
static int is_free_command(const char input[])
{
    return (input[0] == 'F' || input[0] == 'f') &&
           (input[1] == 'R' || input[1] == 'r') &&
           (input[2] == 'E' || input[2] == 'e') &&
           (input[3] == 'E' || input[3] == 'e') &&
           (input[4] == ' ' || input[4] == '\0');
}

enum number_command
{
    MAP_INDEX,
    FREE_ADDRESS
};

/* Read one decimal argument and run the selected diagnostic command. */
static void reply_to_number(struct format_buffer *buffer, const char args[],
        enum number_command command)
{
    uint64_t value = 0;
    const char *usage = command == MAP_INDEX
        ? "USAGE: MAP <INDEX>" : "USAGE: FREE <ADDRESS>";
    const char *overflow = command == MAP_INDEX
        ? "MAP INDEX OUT OF RANGE" : "INVALID PAGE ADDRESS";

    while (*args == ' ')
    {
        ++args;
    }

    if (*args == '\0')
    {
        format_text(buffer, usage);
        return;
    }

    while (*args != '\0')
    {
        if (*args < '0' || *args > '9')
        {
            format_text(buffer, usage);
            return;
        }

        unsigned digit = (unsigned)(*args - '0');

        if (value > (UINT64_MAX - digit) / 10)
        {
            format_text(buffer, overflow);
            return;
        }

        value = value * 10 + digit;
        ++args;
    }

    if (command == MAP_INDEX)
    {
        append_map_entry(buffer, value);
        return;
    }

    if (!memory_release_page(value))
    {
        format_text(buffer, "PAGE RELEASE REJECTED");
        return;
    }

    format_text(buffer, "RELEASED PHYS: ");
    format_decimal(buffer, value);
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
    struct memory_inventory inventory;

    format_text(buffer, "\nMAP ENTRIES: ");
    format_decimal(buffer, memory_map_entry_count());
    format_text(buffer, " USABLE: ");

    if (memory_count_inventory(&inventory))
    {
        format_decimal(buffer, inventory.usable_bytes / BYTES_PER_KIB);
        format_text(buffer, " KIB CANDIDATE PAGES: ");
        format_decimal(buffer, inventory.candidate_pages);
    }
    else
    {
        format_text(buffer, "UNAVAILABLE CANDIDATE PAGES: UNAVAILABLE");
    }

    struct memory_pool_status pool;

    if (memory_read_pool_status(&pool))
    {
        format_text(buffer, "\nPOOL BASE: ");
        format_decimal(buffer, pool.base);
        format_text(buffer, " FREE: ");
        format_decimal(buffer, pool.free_pages);
    }
    else
    {
        format_text(buffer, "\nPOOL UNAVAILABLE");
    }

    format_text(buffer, "\n");
    append_map_entry(buffer, 0);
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
    if (command_equals(command, "DIR"))
    {
        return (struct shell_reply){ .text = "", .action = SHELL_DIR };
    }
    if (command_equals(command, "SHUTDOWN"))
    {
        return (struct shell_reply)
        {
            .text = "SHUT DOWN COMPUTER? (Y/N)",
            .action = SHELL_CONFIRM_SHUTDOWN
        };
    }

    if (command_equals(command, "CLEAR"))
    {
        return (struct shell_reply){ .text = "", .action = SHELL_CLEAR };
    }

    if (command_equals(command, "REBOOT"))
    {
        return (struct shell_reply){
            .text = "REBOOT COMPUTER? (Y/N)",
            .action = SHELL_CONFIRM_REBOOT
        };
    }

    if (command_equals(command, "HELP"))
    {
        static const char help_list[] = "COMMANDS HELP VERSION MEMORY CLEAR"
        " REBOOT SHUTDOWN"
        "\nDIR          LIST FILES AND SIZES"
        "\nTYPE NAME    SHOW TEXT"
        "\nEDIT [NAME]  VIGIL - F2 SAVE  ESC EXIT"
#ifdef OPUS_TEST_MEMMAP
        " MAP ALLOC FREE PAGECHECK OBJECTCHECK OBJECTFULL"
#endif
#ifdef OPUS_TEST_PF
        " PFTEST"
#endif
#ifdef OPUS_TEST_GP
        " GPTEST"
#endif
#ifdef OPUS_TEST_PAGING
        " ROOTENTRY MAPTEST PATTERN UNMAPTEST"
#endif
        ;
        reply = help_list;
    }
    else if (command_equals(command, "VERSION"))
    {
        reply = OPUS_VERSION_BANNER;
    }
    else if (command_equals(command, "MEMORY"))
    {
        format_memory_reply(&buffer);
        reply = output;
    }
#ifdef OPUS_TEST_PAGING
    else if (command_equals(command, "ROOTENTRY"))
    {
        reply = reply_to_root_entry(&buffer);
    }
    else if (command_equals(command, "MAPTEST"))
    {
        reply = reply_to_map_test(&buffer);
    }
    else if (command_equals(command, "PATTERN"))
    {
        reply = paging_check_test_pattern()
            ? "PATTERN VERIFIED"
            : "PATTERN UNVERIFIED";
    }
    else if (command_equals(command, "UNMAPTEST"))
    {
        reply = reply_to_unmap_test();
    }
#endif
#ifdef OPUS_TEST_PF
    else if (command_equals(command, "PFTEST"))
    {
        exceptions_test_page_fault();
        reply = "PFTEST READ SUCCEEDED";
    }
#endif
#ifdef OPUS_TEST_GP
    else if (command_equals(command, "GPTEST"))
    {
        exceptions_test_general_protection();
        reply = "GPTEST READ SUCCEEDED";
    }
#endif
#ifdef OPUS_TEST_MEMMAP
    else if (command_equals(command, "PAGECHECK"))
    {
        reply = memory_check_page_writes()
            ? "PAGE WRITES VERIFIED"
            : "PAGE WRITES UNVERIFIED";
    }
    else if (command_equals(command, "OBJECTCHECK"))
    {
        reply = memory_check_objects()
            ? "OBJECTS VERIFIED"
            : "OBJECTS UNVERIFIED";
    }
    else if (command_equals(command, "OBJECTFULL"))
    {
        reply = memory_check_object_exhaustion()
            ? "OBJECT POOL FULL"
            : "OBJECTFULL CHECK FAILED";
    }
    else if (command_equals(command, "ALLOC"))
    {
        reply_to_alloc(&buffer);
        reply = output;
    }
    else if (is_map_command(command))
    {
        reply_to_number(&buffer, command + 3, MAP_INDEX);
        reply = output;
    }
    else if (is_free_command(command))
    {
        reply_to_number(&buffer, command + 4, FREE_ADDRESS);
        reply = output;
    }
#endif
    else if (command[0] != '\0')
    {
        static const char unknown[] = "UNKNOWN COMMAND";

        reply = "X";
        if (columns >= sizeof(unknown) - 1)
        {
            reply = unknown;
        }
    }

    if (buffer.failed)
    {
        reply = "REPLY TOO LONG";
    }
    return (struct shell_reply){ .text = reply };
}
