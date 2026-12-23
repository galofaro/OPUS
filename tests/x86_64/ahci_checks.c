#include "ahci_checks.h"

#ifdef OPUS_TEST_SCRIN_REOPEN
#include "memory.h"

/**
 * ahci_checks_reopen() - Repeat a complete visit with a fresh inventory
 *
 * @report: Controller snapshot cleared before each visit
 * @probe:  One boot-time controller visit
 */
void ahci_checks_reopen(struct ahci_inventory *report, void (*probe)(void))
{
#ifdef OPUS_TEST_SCRIN_BOUNDARY
    const unsigned visits = 3;
#else
    const unsigned visits = 2;
#endif
    uint64_t baseline = memory_allocated_bytes();
    for (unsigned visit = 0; visit < visits; ++visit)
    {
        /* Only the number of successful visits carries over. */
        for (size_t i = 0; i < sizeof *report; ++i)
        {
            ((unsigned char *)report)[i] = 0;
        }
        report->completed_reads = visit;
        probe();
        if (report->error || report->io_error)
        {
            return;
        }
        if (memory_allocated_bytes() != baseline)
        {
            report->error = "SCRIN VISIT LEAKED MEMORY";
            return;
        }
        ++report->completed_reads;
    }
}
#else
enum { BLOCK_BYTES = 512, FIXTURE_LBA = 8 };
#if defined(OPUS_TEST_WRITE) || defined(OPUS_TEST_VERIFY)
/**
 * scratch_byte() - Generate the two F5c ramps
 *
 * @i: Byte index within the sector
 *
 * Return: Ramp byte with alternating bits inverted.
 */
static uint8_t scratch_byte(unsigned i)
{
    return (uint8_t)(i ^ 0xa5u);
}

/**
 * check_window() - Compare the scratch sector and both neighboring sectors
 *
 * @disk:    Identified disk for this visit
 * @written: Expect the new pattern when set, otherwise the pristine marker
 *
 * Return: Zero on a match, or the first transfer or content error.
 */
static const char *check_window(struct disk_reader *disk, int written)
{
    static const char markers[3][17] = {
        "OPUS-F5C-LEFT---", "OPUS-F5C-UNUSED-", "OPUS-F5C-RIGHT--"
    };
    static const char *const mismatch[] = {
        "LBA 15 SENTINEL", "LBA 16 PATTERN", "LBA 17 SENTINEL"
    };
    for (unsigned block = 0; block < 3; ++block)
    {
        unsigned lba = SCRATCH_LBA - 1 + block;
        const volatile uint8_t *data;
        const char *error = ahci_read_sector(disk, lba, &data);
        if (error)
        {
            return error;
        }
        for (unsigned i = 0; i < BLOCK_BYTES; ++i)
        {
            uint8_t expected = written && lba == SCRATCH_LBA
                ? scratch_byte(i) : (uint8_t)markers[block][i % 16];
            if (data[i] != expected)
            {
                return mismatch[block];
            }
        }
    }
    return 0;
}

/**
 * check_scratch() - Check the target and verify the written sector
 *
 * @disk:   Identified disk for this visit
 * @report: Selected port and current diagnostic phase
 *
 * Only the writer issues a write after checking the pristine window.
 *
 * Return: Zero on success or the first failed check.
 */
static const char *check_scratch(struct disk_reader *disk,
                                 struct ahci_inventory *report)
{
    report->phase = "TARGET";
    if (report->target != 1)
    {
        return "EXPECTED OPUS-DATA ON PORT 01";
    }
#ifdef OPUS_TEST_WRITE
    if (!report->ports[report->target].flush_ext)
    {
        return "FLUSH CACHE EXT UNSUPPORTED";
    }
    report->phase = "PREFLIGHT";
    const char *error = check_window(disk, 0);
    if (error)
    {
        return error;
    }
    uint8_t bytes[BLOCK_BYTES];
    for (unsigned i = 0; i < BLOCK_BYTES; ++i)
    {
        bytes[i] = scratch_byte(i);
    }
    error = ahci_write_scratch(disk, bytes);
    if (error)
    {
        return error;
    }
#endif
    report->phase = "READBACK";
    return check_window(disk, 1);
}
#endif

/**
 * ahci_checks_run() - Check the two ramps and rejection past the last sector
 *
 * @disk:         Identified disk for this visit
 * @report:       Command counts and diagnostic results
 * @out_of_range: Exact bounds error expected from the driver
 *
 * Return: Zero or the first failed scenario.
 */
const char *ahci_checks_run(struct disk_reader *disk,
                            struct ahci_inventory *report,
                            const char *out_of_range)
{
    const volatile uint8_t *data;
    const char *error = ahci_read_sector(disk, FIXTURE_LBA, &data);
    if (error)
    {
        return error;
    }
    for (unsigned i = 0; i < BLOCK_BYTES; ++i)
    {
        unsigned expected = i < 256 ? i : 511 - i;
        if (data[i] != expected)
        {
            return "LBA 8 DATA MISMATCH";
        }
        ++report->matched;
    }
    uint64_t capacity = report->ports[report->target].sectors;
    error = ahci_read_sector(disk, capacity, &data);
    if (error != out_of_range)
    {
        return error ? error : "INVALID LBA ACCEPTED";
    }
    report->range_rejected = 1;
#if defined(OPUS_TEST_WRITE) || defined(OPUS_TEST_VERIFY)
    return check_scratch(disk, report);
#else
    return 0;
#endif
}
#endif
