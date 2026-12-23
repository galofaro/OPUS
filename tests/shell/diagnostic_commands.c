#include "diagnostic_commands.h"
#include "shell_commands.h"
#include "memory.h"
#if defined(OPUS_TEST_PF) || defined(OPUS_TEST_GP)
#include "fault_triggers.h"
#endif
#include "x86_64/paging.h"

/**
 * diagnostic_help() - List enabled shell experiments in their original order
 *
 * @buffer: Ordinary HELP reply to extend
 */
void diagnostic_help(struct format_buffer *buffer)
{
#ifdef OPUS_TEST_MEMMAP
    format_text(buffer, " MAP ALLOC FREE PAGECHECK OBJECTCHECK OBJECTFULL");
#endif
#ifdef OPUS_TEST_PF
    format_text(buffer, " PFTEST");
#endif
#ifdef OPUS_TEST_GP
    format_text(buffer, " GPTEST");
#endif
#ifdef OPUS_TEST_PAGING
    format_text(buffer, " ROOTENTRY MAPTEST PATTERN UNMAPTEST");
#endif
}

#ifdef OPUS_TEST_PAGING
/**
 * reply_to_root_entry() - Inspect the root entry for the test address
 *
 * @buffer: Empty reply buffer
 *
 * Return: Formatted entry or an error message.
 */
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

/**
 * reply_to_map_test() - Attach the test page
 *
 * @buffer: Empty reply buffer
 *
 * Return: Physical address report or a mapping failure.
 */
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

/**
 * reply_to_unmap_test() - Detach the test page and release its frames
 *
 * Return: Description of the cleanup result.
 */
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
/**
 * append_map_entry() - Describe a boot memory range or lookup failure
 *
 * @buffer: Destination reply
 * @index:  Zero-based range number
 */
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

/**
 * reply_to_alloc() - Claim a page and report its address or exhaustion
 *
 * @buffer: Destination reply
 */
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

/**
 * is_map_command() - Recognize MAP regardless of ASCII case
 *
 * @input: Terminated command line
 *
 * Return: One for MAP followed by a space or terminator, zero otherwise.
 */
static int is_map_command(const char input[])
{
    return (input[0] == 'M' || input[0] == 'm') &&
           (input[1] == 'A' || input[1] == 'a') &&
           (input[2] == 'P' || input[2] == 'p') &&
           (input[3] == ' ' || input[3] == '\0');
}

/**
 * is_free_command() - Recognize FREE regardless of ASCII case
 *
 * @input: Terminated command line
 *
 * Return: One for FREE followed by a space or terminator, zero otherwise.
 */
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

/**
 * reply_to_number() - Validate an unsigned decimal argument before use
 *
 * @buffer:  Destination reply
 * @args:    Text following the command word
 * @command: Map lookup or physical page release
 */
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

/**
 * diagnostic_memory() - Append inventory, pool usage and the first map entry
 *
 * @buffer: Ordinary MEMORY reply to extend
 */
void diagnostic_memory(struct format_buffer *buffer)
{
    enum { BYTES_PER_KIB = 1024 };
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
}
#endif

/**
 * diagnostic_command() - Try commands selected for this build
 *
 * @command: Nonempty input unmatched by ordinary commands
 * @buffer:  Empty reply buffer for formatted results
 *
 * Return: Static or formatted text on a match, null otherwise.
 */
const char *diagnostic_command(const char *command,
                               struct format_buffer *buffer)
{
    (void)buffer;
#ifdef OPUS_TEST_PAGING
    if (shell_command_equals(command, "ROOTENTRY"))
    {
        return reply_to_root_entry(buffer);
    }
    if (shell_command_equals(command, "MAPTEST"))
    {
        return reply_to_map_test(buffer);
    }
    if (shell_command_equals(command, "PATTERN"))
    {
        return paging_check_test_pattern()
            ? "PATTERN VERIFIED"
            : "PATTERN UNVERIFIED";
    }
    if (shell_command_equals(command, "UNMAPTEST"))
    {
        return reply_to_unmap_test();
    }
#endif
#ifdef OPUS_TEST_PF
    if (shell_command_equals(command, "PFTEST"))
    {
        fault_triggers_page_fault();
        return "PFTEST READ SUCCEEDED";
    }
#endif
#ifdef OPUS_TEST_GP
    if (shell_command_equals(command, "GPTEST"))
    {
        fault_triggers_general_protection();
        return "GPTEST READ SUCCEEDED";
    }
#endif
#ifdef OPUS_TEST_MEMMAP
    char *output = buffer->next;
    if (shell_command_equals(command, "PAGECHECK"))
    {
        return memory_check_page_writes()
            ? "PAGE WRITES VERIFIED"
            : "PAGE WRITES UNVERIFIED";
    }
    if (shell_command_equals(command, "OBJECTCHECK"))
    {
        return memory_check_objects()
            ? "OBJECTS VERIFIED"
            : "OBJECTS UNVERIFIED";
    }
    if (shell_command_equals(command, "OBJECTFULL"))
    {
        return memory_check_object_exhaustion()
            ? "OBJECT POOL FULL"
            : "OBJECTFULL CHECK FAILED";
    }
    if (shell_command_equals(command, "ALLOC"))
    {
        reply_to_alloc(buffer);
        return output;
    }
    if (is_map_command(command))
    {
        reply_to_number(buffer, command + 3, MAP_INDEX);
        return output;
    }
    if (is_free_command(command))
    {
        reply_to_number(buffer, command + 4, FREE_ADDRESS);
        return output;
    }
#endif
    return 0;
}
