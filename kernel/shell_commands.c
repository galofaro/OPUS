#include "shell_commands.h"
#include "display.h"
#include "version.h"
#include "memory.h"
#include "x86_64/exceptions.h"
#include "x86_64/paging.h"
#ifdef OPUS_TEST_PCI
#include "x86_64/pci.h"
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

/* Append a zero-terminated string and return the new end position. */
static char *append_text(char output[], const char text[])
{
    while (*text != '\0')
    {
        *output = *text;
        ++output;
        ++text;
    }

    *output = '\0';
    return output;
}

#ifdef OPUS_TEST_PCI
/* Append a fixed number of hexadecimal digits, including leading zeros. */
static char *append_hex(char *end, uint32_t value, unsigned digits)
{
    static const char hex[] = "0123456789ABCDEF";
    while (digits != 0)
    {
        --digits;
        *end++ = hex[(value >> (4 * digits)) & 0xfu];
    }
    *end = '\0';
    return end;
}

/* Compare one configuration read with QEMU's observed q35 SATA identity. */
void shell_pci_report(char output[static SHELL_REPLY_SIZE])
{
    uint32_t identity = pci_read_config32(0, 31, 2, 0);
    uint16_t vendor = (uint16_t)identity;
    uint16_t device = (uint16_t)(identity >> 16);

    char *end = append_text(output, "PCI CONFIGURATION TEST\n"
                            "BUS 00  DEVICE 1F  FUNCTION 02\nIDENTITY ");
    end = append_hex(end, identity, 8);
    end = append_text(end, "\nVENDOR ");
    end = append_hex(end, vendor, 4);
    end = append_text(end, "\nDEVICE ");
    end = append_hex(end, device, 4);
    end = append_text(end, "\nPCI READ ");
    append_text(end, identity == 0x29228086u ? "PASS" : "FAIL");
}
#endif

/* Append an unsigned decimal value and return the new end position. */
static char *append_unsigned_decimal(char output[], uint64_t value)
{
    char digits[20];
    unsigned count = 0;

    do
    {
        digits[count] = (char)('0' + value % 10);
        ++count;
        value /= 10;
    }
    while (value != 0);

    while (count != 0)
    {
        --count;
        *output = digits[count];
        ++output;
    }

    *output = '\0';
    return output;
}

#ifdef OPUS_TEST_PAGING
/* Report the raw PML4 entry for the F3a test address. */
static const char *reply_to_root_entry(char output[])
{
    uint64_t entry;

    if (!paging_read_test_root_entry(&entry))
    {
        return "PML4 ENTRY UNAVAILABLE";
    }

    char *end = append_text(output, "PML4 ENTRY ");
    (void)append_unsigned_decimal(end, entry);
    return output;
}

/* Map the F3a test page and report its data frame's physical address. */
static const char *reply_to_map_test(char output[])
{
    uint64_t data_phys = paging_map_test_page();

    if (data_phys == 0)
    {
        return "MAPTEST FAILED";
    }

    char *end = append_text(output, "DATA FRAME PHYS ");
    (void)append_unsigned_decimal(end, data_phys);
    return output;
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
static void append_map_entry(char output[], uint64_t index)
{
    struct memory_range range;
    char *end = output;

    if (index >= memory_map_entry_count())
    {
        (void)append_text(end, "MAP INDEX OUT OF RANGE");
        return;
    }

    if (!memory_read_range(index, &range))
    {
        (void)append_text(end, "MAP ENTRY UNAVAILABLE");
        return;
    }

    end = append_text(end, "ENTRY ");
    end = append_unsigned_decimal(end, index);
    end = append_text(end, " BASE: ");
    end = append_unsigned_decimal(end, range.base);
    end = append_text(end, " LENGTH: ");
    end = append_unsigned_decimal(end, range.length);
    end = append_text(end, " TYPE: ");
    (void)append_unsigned_decimal(end, range.type);
}

/* Claim one pool page and report its physical address. */
static void reply_to_alloc(char output[])
{
    uint64_t address = memory_allocate_page();

    if (address == 0)
    {
        (void)append_text(output, "NO FREE POOL PAGE");
        return;
    }

    char *end = append_text(output, "ALLOCATED PHYS: ");
    (void)append_unsigned_decimal(end, address);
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
static void reply_to_number(char output[], const char args[],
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
        (void)append_text(output, usage);
        return;
    }

    while (*args != '\0')
    {
        if (*args < '0' || *args > '9')
        {
            (void)append_text(output, usage);
            return;
        }

        unsigned digit = (unsigned)(*args - '0');

        if (value > (UINT64_MAX - digit) / 10)
        {
            (void)append_text(output, overflow);
            return;
        }

        value = value * 10 + digit;
        ++args;
    }

    if (command == MAP_INDEX)
    {
        append_map_entry(output, value);
        return;
    }

    if (!memory_release_page(value))
    {
        (void)append_text(output, "PAGE RELEASE REJECTED");
        return;
    }

    char *end = append_text(output, "RELEASED PHYS: ");
    (void)append_unsigned_decimal(end, value);
}
#endif

/* Format core, framebuffer, and allocated memory accounting. */
static void format_memory_reply(char output[])
{
    uint64_t kernel_kib = memory_kernel_bytes() / BYTES_PER_KIB;
    uint64_t stack_kib = memory_stack_bytes() / BYTES_PER_KIB;
    uint64_t df_stack_kib = exceptions_double_fault_stack_bytes()
                          / BYTES_PER_KIB;
    uint64_t core_kib = kernel_kib + stack_kib;
    uint64_t allocated_kib = memory_allocated_bytes() / BYTES_PER_KIB;
    uint64_t total_kib = core_kib + allocated_kib;
    char *end = output;

    end = append_text(end, "KERNEL: ");
    end = append_unsigned_decimal(end, kernel_kib);
    end = append_text(end, " KIB STACK: ");
    end = append_unsigned_decimal(end, stack_kib);
    end = append_text(end, " KIB CORE: ");
    end = append_unsigned_decimal(end, core_kib);
    end = append_text(end, " KIB\nDF STACK: ");
    end = append_unsigned_decimal(end, df_stack_kib);
    end = append_text(end, " KIB (INCLUDED IN KERNEL)\nFRAMEBUFFER: ");
    end = append_unsigned_decimal(end, display_framebuffer_bytes());
    end = append_text(end, " BYTES");
    end = append_text(end, "\nALLOCATED: ");
    end = append_unsigned_decimal(end, allocated_kib);
    end = append_text(end, " KIB TOTAL: ");
    end = append_unsigned_decimal(end, total_kib);
    end = append_text(end, " KIB");
#ifdef OPUS_TEST_MEMMAP
    struct memory_inventory inventory;

    end = append_text(end, "\nMAP ENTRIES: ");
    end = append_unsigned_decimal(end, memory_map_entry_count());
    end = append_text(end, " USABLE: ");

    if (memory_count_inventory(&inventory))
    {
        end = append_unsigned_decimal(end,
                inventory.usable_bytes / BYTES_PER_KIB);
        end = append_text(end, " KIB CANDIDATE PAGES: ");
        end = append_unsigned_decimal(end, inventory.candidate_pages);
    }
    else
    {
        end = append_text(end, "UNAVAILABLE CANDIDATE PAGES: UNAVAILABLE");
    }

    struct memory_pool_status pool;

    if (memory_read_pool_status(&pool))
    {
        end = append_text(end, "\nPOOL BASE: ");
        end = append_unsigned_decimal(end, pool.base);
        end = append_text(end, " FREE: ");
        end = append_unsigned_decimal(end, pool.free_pages);
    }
    else
    {
        end = append_text(end, "\nPOOL UNAVAILABLE");
    }

    end = append_text(end, "\n");
    append_map_entry(end, 0);
#endif
}

/* Return the reply and let the shell handle the screen and prompt. */
struct shell_reply shell_run_command(const char command[],
                                     char output[static SHELL_REPLY_SIZE],
                                     unsigned columns)
{
    const char *reply = command;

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
        " REBOOT"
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
        format_memory_reply(output);
        reply = output;
    }
#ifdef OPUS_TEST_PAGING
    else if (command_equals(command, "ROOTENTRY"))
    {
        reply = reply_to_root_entry(output);
    }
    else if (command_equals(command, "MAPTEST"))
    {
        reply = reply_to_map_test(output);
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
        reply_to_alloc(output);
        reply = output;
    }
    else if (is_map_command(command))
    {
        reply_to_number(output, command + 3, MAP_INDEX);
        reply = output;
    }
    else if (is_free_command(command))
    {
        reply_to_number(output, command + 4, FREE_ADDRESS);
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

    return (struct shell_reply){ .text = reply };
}
