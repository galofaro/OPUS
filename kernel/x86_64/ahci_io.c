#include "ahci.h"
#include "memory.h"

/* Q35 diagnostic only. Port register indices count 32-bit words. */
enum
{
    CLB = 0x00 / 4, CLBU = 0x04 / 4,
    FB = 0x08 / 4, FBU = 0x0c / 4,
    IS = 0x10 / 4, IE = 0x14 / 4,
    CMD = 0x18 / 4, TFD = 0x20 / 4,
    SERR = 0x30 / 4, SACT = 0x34 / 4, CI = 0x38 / 4,
    START = 1u, RECEIVE = 1u << 4,
    RECEIVING = 1u << 14, RUNNING = 1u << 15,
    BUSY_OR_DRQ = 0x88, ERROR_OR_FAULT = 0x21,
    PORT_ERRORS = 0x7d800000u,
    IDENTIFY = 0xec, READ_DMA_EXT = 0x25,
#ifdef OPUS_TEST_WRITE
    WRITE_DMA_EXT = 0x35, FLUSH_CACHE_EXT = 0xea,
    HEADER_WRITE = 1u << 6,
#endif
    SCRATCH_LBA = 16,
    BLOCK_BYTES = 512, FIXTURE_BLOCKS = 131072, FIXTURE_LBA = 8
};

/* Slot zero, received FIS area, command table and payload share one page. */
struct dma_page
{
    uint32_t list[256];
    uint32_t received[64];
    uint32_t table[64];
    uint8_t data[BLOCK_BYTES];
};

_Static_assert(offsetof(struct dma_page, received) == 1024, "FIS alignment");
_Static_assert(offsetof(struct dma_page, table) == 1280, "table alignment");
_Static_assert(sizeof(struct dma_page) <= 4096, "DMA must fit in one page");

struct transfer
{
    volatile struct dma_page *page;
    uint32_t physical;
    struct ahci_io_stats *stats;
    int retain;
};

/* Timer interrupts are masked here, so bound each wait by register polls. */
static int begin_poll(struct transfer *dma, unsigned attempt)
{
    if (attempt > AHCI_POLL_LIMIT)
    {
        return 0;
    }
    if (attempt > dma->stats->longest_wait)
    {
        dma->stats->longest_wait = attempt;
    }
    return 1;
}

/* Wait for the requested status bits to clear within one poll budget. */
static int wait_clear(struct transfer *dma, volatile uint32_t *reg,
                      uint32_t mask)
{
    for (unsigned i = 1; begin_poll(dma, i); ++i)
    {
        if (!(*reg & mask))
        {
            return 1;
        }
        __asm__ volatile ("pause");
    }
    return 0;
}

/* Stop command processing before stopping received FIS writes. */
static int stop_port(volatile uint32_t *port, struct transfer *dma)
{
    port[CMD] &= ~START;
    if (!wait_clear(dma, &port[CMD], RUNNING))
    {
        return 0;
    }
    port[CMD] &= ~RECEIVE;
    return wait_clear(dma, &port[CMD], RECEIVING);
}

#if defined(OPUS_TEST_WRITE) || defined(OPUS_TEST_VERIFY)
/* Two 256-byte ramps with alternating bits inverted. */
static uint8_t scratch_byte(unsigned i)
{
    return (uint8_t)(i ^ 0xa5u);
}
#endif

/* Build slot zero. Only data commands need a physical region descriptor. */
static void prepare(struct transfer *dma, unsigned opcode, uint64_t lba)
{
    volatile struct dma_page *page = dma->page;
    for (unsigned i = 0; i < sizeof(*page); ++i)
    {
        ((volatile uint8_t *)page)[i] = 0;
    }
    page->list[0] = 5u;
    page->list[2] = dma->physical + offsetof(struct dma_page, table);
    page->table[0] = 0x8027u | (opcode << 16);
#ifdef OPUS_TEST_WRITE
    if (opcode == FLUSH_CACHE_EXT)
    {
        return;
    }
    if (opcode == WRITE_DMA_EXT)
    {
        page->list[0] |= HEADER_WRITE;
        for (unsigned i = 0; i < BLOCK_BYTES; ++i)
        {
            page->data[i] = scratch_byte(i);
        }
    }
#endif
    if (opcode != IDENTIFY)
    {
        page->table[1] = (1u << 30) | (lba & 0xffffffu);
        page->table[2] = (lba >> 24) & 0xffffffu;
        page->table[3] = 1;
    }
    /* The first PRD starts at byte 128. Its byte count is zero based. */
    page->list[0] |= 1u << 16;
    page->table[32] = dma->physical + offsetof(struct dma_page, data);
    page->table[35] = BLOCK_BYTES - 1;
}

/* Poll for slot retirement, checking both transport and device errors. */
static const char *issue(volatile uint32_t *port, struct transfer *dma,
                         unsigned opcode, unsigned expected_bytes)
{
    if (!wait_clear(dma, &port[TFD], BUSY_OR_DRQ))
    {
        return "DEVICE BUSY";
    }
    __asm__ volatile ("sfence" ::: "memory");
    port[CI] = 1;
    if (opcode == IDENTIFY)
    {
        ++dma->stats->identify_commands;
    }
    else if (expected_bytes != 0)
    {
        ++dma->stats->block_commands;
    }
    for (unsigned i = 1; begin_poll(dma, i); ++i)
    {
        uint32_t pending = port[CI];
        if (port[IS] & PORT_ERRORS)
        {
            return "AHCI COMMAND ERROR";
        }
        if (!(pending & 1u))
        {
            __asm__ volatile ("lfence" ::: "memory");
            if (port[TFD] & (BUSY_OR_DRQ | ERROR_OR_FAULT))
            {
                return "ATA STATUS ERROR";
            }
            return dma->page->list[1] == expected_bytes ? 0 : "DMA BYTE COUNT";
        }
        __asm__ volatile ("pause");
    }
    return "AHCI TIMEOUT";
}

/* Borrow an idle port for one command. Never restart firmware DMA. */
static const char *transfer_one(uintptr_t base, unsigned index,
                                struct transfer *dma, unsigned opcode,
                                uint64_t lba)
{
    unsigned expected_bytes = BLOCK_BYTES;
#ifdef OPUS_TEST_WRITE
    if (opcode == WRITE_DMA_EXT && (index != 1 || lba != SCRATCH_LBA))
    {
        return "WRITE OUTSIDE SCRATCH BLOCK";
    }
    if (opcode == FLUSH_CACHE_EXT)
    {
        expected_bytes = 0;
    }
#endif
    volatile uint32_t *port = (volatile uint32_t *)
        (base + AHCI_PORT_BASE + index * AHCI_PORT_STRIDE);
    if (port[CI] || port[SACT] || !stop_port(port, dma))
    {
        return "PORT NOT IDLE";
    }
    prepare(dma, opcode, lba);
    port[IE] = 0;
    port[CLBU] = 0;
    port[CLB] = dma->physical;
    port[FBU] = 0;
    port[FB] = dma->physical + offsetof(struct dma_page, received);
    port[SERR] = UINT32_MAX;
    port[IS] = UINT32_MAX;
    port[CMD] |= RECEIVE;
    port[CMD] |= START;
    const char *error = issue(port, dma, opcode, expected_bytes);
    /* Stopping the engine can clear CI. Remember incomplete DMA first. */
    int unfinished = port[CI] || port[SACT];
    if (!stop_port(port, dma) || unfinished || port[CI] || port[SACT])
    {
        dma->retain = 1;
        return error ? error : "DMA STOP FAILED";
    }
    port[CLB] = 0;
    port[FB] = 0;
    return error;
}

/* Decode ATA's word-swapped serial, LBA48 capacity and logical size. */
static int decode_identity(struct ahci_port *drive,
                           const volatile uint8_t *data)
{
    for (unsigned i = 0; i < 20; ++i)
    {
        uint8_t c = data[20 + (i ^ 1u)];
        drive->serial[i] = c >= 32 && c <= 126 ? (char)c : '?';
    }
    drive->serial[20] = 0;
    for (unsigned i = 20; i && drive->serial[i - 1] == ' '; --i)
    {
        drive->serial[i - 1] = 0;
    }
    if ((data[167] & 0xc4u) != 0x44u)
    {
        return 0;
    }
    /* Word 83 bit 13 advertises FLUSH CACHE EXT. */
    drive->flush_ext = (data[167] & 0x20u) != 0;
    for (unsigned i = 0; i < 8; ++i)
    {
        drive->sectors |= (uint64_t)data[200 + i] << (8 * i);
    }
    drive->sector_bytes = BLOCK_BYTES;
    if ((data[213] & 0xd0u) == 0x50u)
    {
        uint32_t words = 0;
        for (unsigned i = 0; i < 4; ++i)
        {
            words |= (uint32_t)data[234 + i] << (8 * i);
        }
        if (words <= 256 || words > UINT32_MAX / 2)
        {
            return 0;
        }
        drive->sector_bytes = 2 * words;
    }
    return drive->sectors && drive->sectors <= (UINT64_C(1) << 48);
}

#ifdef OPUS_TEST_SCRIN_GUARD
#define DATA_SERIAL "OPUS-SCRIN-RW"
#elif defined(OPUS_TEST_SCRIN)
#define DATA_SERIAL "OPUS-SCRIN"
#else
#define DATA_SERIAL "OPUS-DATA"
#endif

/* Require an exact match, including the end of the serial. */
static int is_target(const char *serial)
{
    static const char expected[] = DATA_SERIAL;
    for (unsigned i = 0; i < sizeof(expected); ++i)
    {
        if (serial[i] != expected[i])
        {
            return 0;
        }
    }
    return 1;
}

static const char missing_target[] = DATA_SERIAL " MISSING";

/* Identify all ATA disks before choosing the only permitted data disk. */
static const char *identify(uintptr_t base, struct ahci_inventory *report,
                            struct transfer *dma)
{
    report->target = AHCI_Q35_PORTS;
    for (unsigned i = 0; i < AHCI_Q35_PORTS; ++i)
    {
        struct ahci_port *drive = &report->ports[i];
        if ((drive->status & 0xfu) != 3 || drive->signature != 0x101)
        {
            continue;
        }
        const char *error = transfer_one(base, i, dma, IDENTIFY, 0);
        if (error)
        {
            return error;
        }
        if (!decode_identity(drive, dma->page->data))
        {
            return "INVALID ATA IDENTITY";
        }
        if (!is_target(drive->serial))
        {
            continue;
        }
        if (report->target != AHCI_Q35_PORTS)
        {
            return "DUPLICATE " DATA_SERIAL;
        }
        report->target = i;
    }
    if (report->target == AHCI_Q35_PORTS)
    {
        return missing_target;
    }
    const struct ahci_port *disk = &report->ports[report->target];
    if (disk->sectors != FIXTURE_BLOCKS || disk->sector_bytes != BLOCK_BYTES)
    {
        return "UNEXPECTED " DATA_SERIAL " GEOMETRY";
    }
    return 0;
}

static const char out_of_range[] = "LBA OUT OF RANGE";

/* Reject invalid addresses before programming any port registers. */
static const char *read_block(uintptr_t base, struct ahci_inventory *report,
                              struct transfer *dma, uint64_t lba)
{
    if (lba >= report->ports[report->target].sectors)
    {
        return out_of_range;
    }
    return transfer_one(base, report->target, dma, READ_DMA_EXT, lba);
}

#ifdef OPUS_TEST_SCRIN
struct disk_reader
{
    uintptr_t base;
    struct ahci_inventory *report;
    struct transfer *dma;
};

/* Reuse the bounded 512-byte transfer for each sector of a SCRIN block. */
static const char *read_scrin(void *context, unsigned index, uint8_t *dest)
{
    struct disk_reader *disk = context;
    enum { SECTORS = SCRIN_BLOCK_BYTES / BLOCK_BYTES };
    if (index >= SCRIN_BLOCKS)
    {
        return out_of_range;
    }
    for (unsigned i = 0; i < SECTORS; i++)
    {
        const char *error = read_block(disk->base, disk->report, disk->dma,
                                       index * SECTORS + i);
        if (error)
        {
            return error;
        }
        for (unsigned j = 0; j < BLOCK_BYTES; j++)
        {
            *dest++ = disk->dma->page->data[j];
        }
    }
    return 0;
}

#ifdef OPUS_TEST_SCRIN_REOPEN
/* Check Welcome.txt against the prepared fixture in SCRIN section 14. */
static const char *read_welcome(const struct scrin_volume *v,
                                struct disk_reader *disk)
{
    static const uint8_t expected[] = "Ora et Labora\n";
    uint8_t bytes[sizeof expected - 1] = {0};
    int id = scrin_lookup(v, 0, "WELCOME.TXT");
    if (id < 0)
    {
        return "WELCOME.TXT MISSING";
    }
    if (v->entries[id].length != sizeof bytes)
    {
        return "WELCOME.TXT LENGTH ERROR";
    }
    const char *error = scrin_read_file(v, id, read_scrin, disk,
                                         bytes, sizeof bytes);
    if (error)
    {
        return error;
    }
    for (unsigned i = 0; i < sizeof bytes; ++i)
    {
        if (bytes[i] != expected[i])
        {
            return "WELCOME.TXT BYTE MISMATCH";
        }
    }
    return 0;
}
#endif

#ifdef OPUS_TEST_SCRIN_BOUNDARY
/* Check one file per mount. Leave room to detect a whole padded copy. */
static const char *read_boundary(const struct scrin_volume *v,
                                 struct disk_reader *disk, int empty)
{
    enum { GUARD = 0xA5, SECTORS = SCRIN_BLOCK_BYTES / BLOCK_BYTES };
    uint8_t bytes[2 * SCRIN_BLOCK_BYTES + 2];
    unsigned length = empty ? 0 : SCRIN_BLOCK_BYTES + 1;
    int id = scrin_lookup(v, 0, empty ? "EMPTY.TXT" : "BOUNDARY.TXT");
    if (id < 0 || v->entries[id].length != length)
    {
        return empty ? "EXPECTED EMPTY.TXT 0" : "EXPECTED BOUNDARY.TXT 4097";
    }
    for (unsigned i = 0; i < sizeof bytes; ++i)
    {
        bytes[i] = GUARD;
    }
    unsigned before = disk->report->stats.block_commands;
    const char *error = scrin_read_file(v, id, read_scrin, disk,
                                         bytes + 1, length);
    if (error)
    {
        return error;
    }
    /* One directory block plus zero or two payload blocks. */
    unsigned sectors = disk->report->stats.block_commands - before;
    if (sectors != (empty ? 1 : 3) * SECTORS)
    {
        return "UNEXPECTED FILE READ COUNT";
    }
    for (unsigned i = 0; i < length; ++i)
    {
        uint8_t expected = i == SCRIN_BLOCK_BYTES ? '!' : 'A' + i % 26;
        if (bytes[i + 1] != expected)
        {
            return "BOUNDARY.TXT BYTE MISMATCH";
        }
    }
    for (unsigned i = length + 1; i < sizeof bytes; ++i)
    {
        if (bytes[i] != GUARD)
        {
            return "FILE BUFFER OVERRUN";
        }
    }
    return bytes[0] == GUARD ? 0 : "FILE BUFFER UNDERRUN";
}
#endif

/**
 * check_fixture() - Run the selected SCRIN check within one AHCI visit
 *
 * @base:    Temporary controller mapping
 * @report:  Disk inventory and output for the startup listing
 * @dma:     Transfer context valid for this visit
 *
 * Return: Zero on success or a diagnostic error string.
 */
static const char *check_fixture(uintptr_t base, struct ahci_inventory *report,
                                 struct transfer *dma)
{
    const char *error = identify(base, report, dma);
    if (error)
    {
        return error;
    }
    if (report->target != 1)
    {
        return "EXPECTED " DATA_SERIAL " ON PORT 01";
    }
#ifdef OPUS_TEST_SCRIN_GUARD
    if (!report->ports[1].flush_ext)
    {
        return "FLUSH CACHE EXT UNAVAILABLE";
    }
#endif
    struct disk_reader disk = {base, report, dma};
    struct scrin_volume *v = &report->volume;
    uint64_t sectors = report->ports[report->target].sectors;
#ifdef OPUS_TEST_SCRIN_PLAN
    struct scrin_space space;
    error = scrin_mount_space(v, read_scrin, &disk,
                              sectors / (SCRIN_BLOCK_BYTES / BLOCK_BYTES),
                              &space);
    if (!error)
    {
        error = scrin_check_plan(&space);
    }
#ifdef OPUS_TEST_SCRIN_SUCCESSOR
    if (!error)
    {
        error = scrin_check_successor(v, &space, read_scrin, &disk);
    }
#endif
#else
    error = scrin_mount(v, read_scrin, &disk,
                        sectors / (SCRIN_BLOCK_BYTES / BLOCK_BYTES));
#endif
    if (error)
    {
        return error;
    }
#ifdef OPUS_TEST_SCRIN_BOUNDARY
    if (report->completed_reads)
    {
        return read_boundary(v, &disk, report->completed_reads == 1);
    }
#endif
#ifdef OPUS_TEST_SCRIN_GUARD
    /* Never advertise a clean target with corrupt current contents. */
    for (unsigned i = 1; i < SCRIN_RECORDS; ++i)
    {
        if (v->entries[i].type == SCRIN_FILE)
        {
            error = scrin_verify_file(v, i, read_scrin, &disk);
            if (error)
            {
                return error;
            }
        }
    }
    return 0;
#elif defined(OPUS_TEST_SCRIN_REOPEN)
    return read_welcome(v, &disk);
#else
    int id = scrin_lookup(v, 0, "WELCOME.TXT");
    if (id >= 0)
    {
        v->file_error = scrin_verify_file(v, id, read_scrin, &disk);
    }
    return 0;
#endif
}
#else
/* Compare the host's ascending and descending half-sector patterns. */
static const char *check_fixture(uintptr_t base, struct ahci_inventory *report,
                                struct transfer *dma)
{
    const char *error = identify(base, report, dma);
    if (error)
    {
        return error;
    }
    error = read_block(base, report, dma, FIXTURE_LBA);
    if (error)
    {
        return error;
    }
    for (unsigned i = 0; i < BLOCK_BYTES; ++i)
    {
        unsigned expected = i < 256 ? i : 511 - i;
        if (dma->page->data[i] != expected)
        {
            return "LBA 8 DATA MISMATCH";
        }
        ++report->matched;
    }
    error = read_block(base, report, dma, FIXTURE_BLOCKS);
    if (error != out_of_range)
    {
        return error ? error : "INVALID LBA ACCEPTED";
    }
    report->range_rejected = 1;
    return 0;
}
#endif

#if defined(OPUS_TEST_WRITE) || defined(OPUS_TEST_VERIFY)
/* Check every byte, using the two sentinels and the scratch block's phase. */
static const char *check_window(uintptr_t base, struct ahci_inventory *report,
                                struct transfer *dma, int written)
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
        const char *error = read_block(base, report, dma, lba);
        if (error)
        {
            return error;
        }
        for (unsigned i = 0; i < BLOCK_BYTES; ++i)
        {
            uint8_t expected = written && lba == SCRATCH_LBA
                ? scratch_byte(i) : (uint8_t)markers[block][i % 16];
            if (dma->page->data[i] != expected)
            {
                return mismatch[block];
            }
        }
    }
    return 0;
}

/* The verify build can only read. The writer requires the pristine fixture. */
static const char *check_scratch(uintptr_t base, struct ahci_inventory *report,
                                 struct transfer *dma)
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
    const char *error = check_window(base, report, dma, 0);
    if (error)
    {
        return error;
    }
    report->phase = "WRITE";
    error = transfer_one(base, report->target, dma, WRITE_DMA_EXT, SCRATCH_LBA);
    if (error)
    {
        return error;
    }
    report->phase = "FLUSH";
    error = transfer_one(base, report->target, dma, FLUSH_CACHE_EXT, 0);
    if (error)
    {
        return error;
    }
#endif
    report->phase = "READBACK";
    return check_window(base, report, dma, 1);
}
#endif

/* Reuse a single low physical frame, retaining it if DMA may still run. */
void ahci_check_io(uintptr_t base, struct ahci_inventory *report)
{
    uint64_t offset;
    if (!memory_read_direct_map_offset(&offset))
    {
        report->io_error = "DIRECT MAP UNAVAILABLE";
        return;
    }
    uint64_t frame = memory_allocate_page();
    if (!frame)
    {
        report->io_error = "NO DMA PAGE";
        return;
    }
    struct transfer dma = {
        .page = (volatile struct dma_page *)(uintptr_t)(offset + frame),
        .physical = (uint32_t)frame,
        .stats = &report->stats
    };
    report->io_error = frame > UINT32_MAX ? "DMA PAGE ABOVE 4 GIB"
                                         : check_fixture(base, report, &dma);
#if defined(OPUS_TEST_WRITE) || defined(OPUS_TEST_VERIFY)
    if (!report->io_error)
    {
        report->io_error = check_scratch(base, report, &dma);
    }
#endif
    if (!dma.retain && !memory_release_page(frame))
    {
        report->phase = "CLEANUP";
        report->io_error = "DMA PAGE RELEASE FAILED";
    }
    /* A cleanup failure must take precedence over the expected error. */
    report->target_missing = report->io_error == missing_target;
}
