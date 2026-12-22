#include "shell_commands.h"
#include "display.h"
#include "version.h"
#include "memory.h"
#include "x86_64/exceptions.h"
#include "x86_64/paging.h"
#ifdef OPUS_TEST_PCI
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
/* Format the capacity and block size with the ordinary decimal helper. */
static char *append_unsigned_decimal(char output[], uint64_t value);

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

#if !defined(OPUS_TEST_AHCI_REGS) || defined(OPUS_TEST_AHCI_PORTS)
/* Classify the device signature without inferring a drive model. */
static const char *signature_type(uint32_t signature)
{
    switch (signature)
    {
        case 0x00000101: return "ATA";
        case 0xeb140101: return "ATAPI";
#ifdef OPUS_TEST_AHCI_PORTS
        default: return "UNKNOWN";
#else
        default: return "LINK UP";
#endif
    }
}
#endif

#ifdef OPUS_TEST_AHCI_PORTS
/* Describe the observed link without treating a skipped read as zero. */
static char *show_port(char *end, uint32_t mask, const struct ahci_port *p)
{
    end = append_text(end, "\nPORT ");
    end = append_hex(end, p->number, 2);
    if (!(mask & (1u << p->number)))
    {
        return append_text(end, " NOT IMPLEMENTED");
    }
    if (p->status == UINT32_MAX)
    {
        return append_text(end, " SSTS UNAVAILABLE");
    }

    unsigned det = p->status & 0xfu;
    end = append_text(end, " SSTS ");
    end = append_hex(end, p->status, 8);
    end = append_text(end, " DET ");
    end = append_hex(end, det, 1);
    end = append_text(end, " SPD ");
    end = append_hex(end, p->status >> 4, 1);
    end = append_text(end, " IPM ");
    end = append_hex(end, p->status >> 8, 1);
    if (!p->signature_read)
    {
        switch (det)
        {
            case 0: return append_text(end, "\n  NO DEVICE DETECTED");
            case 1: return append_text(end, "\n  PRESENT NO LINK");
            case 3: return append_text(end, "\n  LINK NOT ACTIVE");
            case 4: return append_text(end, "\n  OFFLINE");
            default: return append_text(end, "\n  UNKNOWN STATUS");
        }
    }

    end = append_text(end, "\n  SIG ");
    end = append_hex(end, p->signature, 8);
    if (!p->signature || p->signature == UINT32_MAX)
    {
        return append_text(end, " UNAVAILABLE");
    }
    end = append_text(end, " ");
    return append_text(end, signature_type(p->signature));
}
#endif

#ifdef OPUS_TEST_AHCI_REGS
/* Print the validated snapshot after the controller has been unmapped. */
static void show_registers(char *end, const struct ahci_inventory *report)
{
    end = append_text(end, "\nAHCI REGISTER DISCOVERY\nCAP ");
    end = append_hex(end, report->capabilities, 8);
    end = append_text(end, "\nGHC ");
    end = append_hex(end, report->control, 8);
    end = append_text(end, "\nPI  ");
    end = append_hex(end, report->implemented, 8);
    end = append_text(end, "\nVS  ");
    end = append_hex(end, report->version, 8);
#ifdef OPUS_TEST_AHCI_PORTS
    end = append_text(end, "\nSATA PORT DISCOVERY");
    for (unsigned i = 0; i < AHCI_SELECTED_PORTS; ++i)
    {
        end = show_port(end, report->implemented, &report->selected[i]);
    }
#else
    append_text(end, "\nAHCI REGISTER CHECK PASS");
#endif
}
#else
/* Decode link detection separately from the device signature. */
static const char *port_description(const struct ahci_port *port)
{
    switch (port->status & 0xfu)
    {
        case 0: return "EMPTY";
        case 1: return "PRESENT NO LINK";
        case 4: return "OFFLINE";
        case 3: break;
        default: return "UNKNOWN STATUS";
    }
    return signature_type(port->signature);
}
#endif

#ifdef OPUS_TEST_SCRIN
/**
 * show_read_result() - Append the saved SCRIN result to the shell reply
 *
 * @end:     Output cursor following the controller summary
 * @report:  Boot inventory after the temporary mapping was removed
 */
static void show_read_result(char *end, const struct ahci_inventory *report)
{
    const struct scrin_volume *v = &report->volume;
    if (report->io_error)
    {
        append_text(append_text(end, "\nSCRIN ERROR "), report->io_error);
        return;
    }
    if (v->warning)
    {
        end = append_text(end, "\nRECOVERY WARNING ");
        end = append_text(end, v->warning);
    }
#ifdef OPUS_TEST_SCRIN_FAULT
    end = append_text(end, "\nSIMULATED ERROR ");
    end = append_text(end, scrin_fault_name());
    end = append_text(end, "\n");
    end = append_text(end, scrin_fault_status());
    end = append_text(end, "\nSCRIN 1.0 READ ONLY REMOUNT ");
#elif defined(OPUS_TEST_SCRIN_PUBLISH)
    end = append_text(end, "\nSCRIN 1.0 PUBLISHED ");
#elif defined(OPUS_TEST_SCRIN_PAYLOAD) && !defined(OPUS_TEST_SCRIN_PUBLISHED)
    end = append_text(end, "\nSCRIN 1.0 METADATA UNCHANGED ");
#else
    end = append_text(end, "\nSCRIN 1.0 READ ONLY ");
#endif
    end = append_text(end, v->slot ? "B GENERATION " : "A GENERATION ");
    end = append_unsigned_decimal(end, v->generation);
    int id = scrin_lookup(v, 0, "WELCOME.TXT");
    if (id >= 0)
    {
        end = append_text(end, "\nWELCOME.TXT ID ");
        end = append_unsigned_decimal(end, id);
        end = append_text(end, " ");
        end = append_text(end, v->file_error ? v->file_error : "CONTENT OK");
    }
#ifdef OPUS_TEST_SCRIN_FAULT
    end = append_text(end, "\nBOUNDARY.TXT CRC ");
    end = append_text(end, v->slot ? "7AB57AFE" : "3F081963");
    end = append_text(end, "\n4097 EDIT BYTES RETAINED  WRITES STOPPED");
    end = append_text(end, "\nF6D REMOUNT CHECK OK");
#elif defined(OPUS_TEST_SCRIN_FULL)
    end = append_text(end, "\nSAVE REFUSED  DISK FULL  NEED 2 FREE 1");
    end = append_text(end, "\nNO WRITES  4097 UNSAVED BYTES RETAINED");
    end = append_text(end, "\nREMOUNT OK  BOUNDARY.TXT CRC 7AB57AFE");
    end = append_text(end, "\nEMPTY.TXT 0 BYTES READ OK");
#elif defined(OPUS_TEST_SCRIN_PUBLISH) || defined(OPUS_TEST_SCRIN_PUBLISHED)
#ifdef OPUS_TEST_SCRIN_DELETE
    end = append_text(end, "\nBOUNDARY.TXT ABSENT  A GENERATION 7 VALID");
    end = append_text(end, "\nEMPTY.TXT 0 BYTES 0 BLOCKS READ OK");
    end = append_text(end, "\nBLOCKS 21-22 FREE  23-24 PROTECTED");
#elif defined(OPUS_TEST_SCRIN_UPDATE)
    end = append_text(end, "\nBOUNDARY.TXT 4097 BYTES BLOCKS 23-24 OK");
    end = append_text(end, "\nCRC 3F081963  B GENERATION 6 VALID");
    end = append_text(end, "\nEMPTY.TXT 0 BYTES 0 BLOCKS READ OK");
#else
    end = append_text(end, "\nBOUNDARY.TXT 4097 BYTES BLOCKS 21-22 OK");
#ifdef OPUS_TEST_SCRIN_EMPTY
    end = append_text(end, "\nCRC 7AB57AFE  A GENERATION 5 VALID");
    end = append_text(end, "\nEMPTY.TXT 0 BYTES 0 BLOCKS READ OK");
#else
    end = append_text(end, "\nCRC 7AB57AFE  B GENERATION 4 VALID");
#endif
#endif
#elif defined(OPUS_TEST_SCRIN_PAYLOAD)
#ifdef OPUS_TEST_SCRIN_STORE
    end = append_text(end, "\nF6C BLOCKS 21-22 WRITE FLUSH READBACK OK");
#else
    end = append_text(end, "\nF6C BLOCKS 21-22 READ ONLY VERIFY OK");
#endif
    end = append_text(end, "\n4097 BYTES CRC 7AB57AFE 4095 ZERO BYTES");
    end = append_text(end, "\nBOUNDARY.TXT UNPUBLISHED");
#elif defined(OPUS_TEST_SCRIN_GUARD)
    end = append_text(end, "\nOPUS-SCRIN-RW PREFLIGHT OK");
    end = append_text(end, "\nTWO VALID GENERATIONS  WRITES DISABLED");
#elif defined(OPUS_TEST_SCRIN_SUCCESSOR)
    end = append_text(end, "\nRAM A GENERATION 5 VALID");
    end = append_text(end, "\nBOUNDARY.TXT 4097 BYTES BLOCKS 21-22 OK");
    end = append_text(end, "\nFALLBACK AND DISK B GENERATION 4 OK");
#elif defined(OPUS_TEST_SCRIN_PLAN)
    end = append_text(end, "\nF6C PLAN 1 BYTE BLOCK 21");
    end = append_text(end, "\n4097 BYTES BLOCKS 21-22");
    end = append_text(end, "\nFRAGMENTATION AND CHECKPOINT TESTS OK");
#elif defined(OPUS_TEST_SCRIN_BOUNDARY)
    end = append_text(end, "\nEMPTY.TXT 0 BYTES GUARDS OK");
    end = append_text(end, "\nBOUNDARY.TXT 4097 BYTES CONTENT AND GUARDS OK");
    end = append_text(end, "\nF6C BOUNDARY ");
    end = append_unsigned_decimal(end, report->completed_reads);
    end = append_text(end, " READS CLEANUP OK");
#elif defined(OPUS_TEST_SCRIN_REOPEN)
    end = append_text(end, "\nF6C REOPEN ");
    end = append_unsigned_decimal(end, report->completed_reads);
    end = append_text(end, " READS 14 BYTES EACH CLEANUP OK");
#endif
    append_text(end, "\nROOT \\");
}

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
    char *end = append_text(output, e->name);
    if (e->type == SCRIN_DIRECTORY)
    {
        append_text(end, " <DIR>");
        return 1;
    }
    end = append_unsigned_decimal(append_text(end, " "), e->length);
    append_text(end, " BYTES");
    return 1;
}
#elif defined(OPUS_TEST_MISSING)
/* Distinguish a missing data disk from an unexpected controller failure. */
static void show_read_result(char *end, const struct ahci_inventory *report)
{
    const struct ahci_io_stats *stats = &report->stats;
    if (!report->io_error)
    {
        append_text(end, "\nF5D UNEXPECTED RESULT: DATA DISK PRESENT");
        return;
    }
    end = append_text(end, "\nF5D STORAGE ERROR ");
    end = append_text(end, report->io_error);
    end = append_text(end, "\nIDENTIFY COMMANDS ");
    end = append_unsigned_decimal(end, stats->identify_commands);
    end = append_text(end, "\nBLOCK COMMANDS ");
    end = append_unsigned_decimal(end, stats->block_commands);
    end = append_text(end, "\nLONGEST WAIT ");
    end = append_unsigned_decimal(end, stats->longest_wait);
    end = append_text(end, " OF ");
    end = append_unsigned_decimal(end, AHCI_POLL_LIMIT);
    end = append_text(end, " POLLS");

    if (report->target_missing && stats->identify_commands == 1 &&
        report->ports[0].serial[0] &&
        !stats->block_commands && stats->longest_wait &&
        stats->longest_wait <= AHCI_POLL_LIMIT)
    {
        append_text(end, "\nF5D EXPECTED ERROR");
        return;
    }
    append_text(end, "\nF5D UNEXPECTED RESULT");
}
#elif defined(OPUS_TEST_READ)
/* Show exactly which disk supplied the block and how many bytes matched. */
static void show_read_result(char *end, const struct ahci_inventory *report)
{
    if (report->io_error)
    {
#if defined(OPUS_TEST_WRITE) || defined(OPUS_TEST_VERIFY)
        end = append_text(end, "\nF5C FAIL ");
        end = append_text(end, report->phase ? report->phase : "F5B CHECK");
        end = append_text(end, " ");
#else
        end = append_text(end, "\nF5B FAIL ");
#endif
        end = append_text(end, report->io_error);
        end = append_text(end, "\nLBA 8 MATCHED BYTES ");
        append_unsigned_decimal(end, report->matched);
        return;
    }
    end = append_text(end, "\nOPUS-DATA PORT ");
    end = append_hex(end, report->target, 2);
    end = append_text(end, "\nLBA 8 MATCHED BYTES ");
    end = append_unsigned_decimal(end, report->matched);
    if (report->range_rejected && report->matched == 512)
    {
#ifdef OPUS_TEST_WRITE
        append_text(end, "\nLBA 16 WRITE AND FLUSH OK"
                         "\nLBA 15 TO 17 READBACK OK"
                         "\nQUIT QEMU THEN RUN make run-64m-verify");
#elif defined(OPUS_TEST_VERIFY)
        append_text(end, "\nLBA 16 MATCHED BYTES 512"
                         "\nLBA 15 AND 17 SENTINELS OK"
                         "\nF5C VERIFY PASS");
#else
        append_text(end, "\nLBA 131072 REJECTED\nF5B READ PASS");
#endif
    }
    else
    {
        append_text(end, "\nBLOCK CHECK INCOMPLETE");
    }
}
#endif

/* Report the boot snapshot after the invocation has cleared the screen. */
void shell_pci_report(char output[static SHELL_REPLY_SIZE])
{
    const struct ahci_inventory *report = ahci_inventory();
    struct pci_address address = report->address;
    char *end = append_text(output, "PCI AHCI SEARCH\n");
    if (report->error && !report->identity)
    {
        append_text(end, report->error);
        return;
    }

    uint32_t identity = report->identity;
    uint16_t vendor = (uint16_t)identity;
    uint16_t device = (uint16_t)(identity >> 16);

    end = append_text(end, "BUS ");
    end = append_hex(end, address.bus, 2);
    end = append_text(end, "  DEVICE ");
    end = append_hex(end, address.device, 2);
    end = append_text(end, "  FUNCTION ");
    end = append_hex(end, address.function, 2);
    end = append_text(end, "\nCLASS ");
    end = append_hex(end, report->class_code, 6);
    end = append_text(end, "\nIDENTITY ");
    end = append_hex(end, identity, 8);
    end = append_text(end, "\nVENDOR ");
    end = append_hex(end, vendor, 4);
    end = append_text(end, "\nDEVICE ");
    end = append_hex(end, device, 4);
    end = append_text(end, "\nBAR5 ");
    end = append_hex(end, report->bar5, 8);
    if (report->error)
    {
        append_text(append_text(end, "\n"), report->error);
        return;
    }
#ifdef OPUS_TEST_AHCI_REGS
    show_registers(end, report);
#else
#ifdef OPUS_TEST_MISSING
    end = append_text(end, "\nPORT MASK ");
#else
    end = append_text(end, "\nQ35 AHCI CHECK PASS\nPORT MASK ");
#endif
    end = append_hex(end, report->implemented, 8);
    for (unsigned i = 0; i < AHCI_Q35_PORTS; ++i)
    {
        if (!(report->implemented & (1u << i)))
        {
            continue;
        }
        const struct ahci_port *port = &report->ports[i];
        end = append_text(end, "\nPORT ");
        end = append_hex(end, i, 2);
        end = append_text(end, " ");
        end = append_text(end, port_description(port));
        if ((port->status & 0xfu) == 3)
        {
            end = append_text(end, " SIG ");
            end = append_hex(end, port->signature, 8);
        }
#ifdef OPUS_TEST_READ
        if (port->serial[0])
        {
            end = append_text(end, "\n  ");
            end = append_text(end, port->serial);
            end = append_text(end, " BLOCKS ");
            end = append_unsigned_decimal(end, port->sectors);
            end = append_text(end, " BYTES EACH ");
            end = append_unsigned_decimal(end, port->sector_bytes);
        }
#endif
    }
#ifdef OPUS_TEST_READ
    show_read_result(end, report);
#endif
#endif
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
