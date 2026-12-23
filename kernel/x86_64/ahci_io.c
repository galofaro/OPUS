#include "ahci.h"
#include "memory.h"
#ifndef OPUS_TEST_SCRIN
#include "ahci_checks.h"
#endif
#if defined(OPUS_TEST_SCRIN) && !defined(OPUS_VIGIL_DISK)
#include "scrin_checks.h"
#endif
#ifdef OPUS_VIGIL_DISK
#include "scrin_document.h"
#ifndef OPUS_TEST_SCRIN_GUARD
#error "VIGIL requires guarded Q35 storage"
#endif
#endif

/* Q35 only. Port register indices count 32-bit words. */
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
#if defined(OPUS_TEST_WRITE) || defined(OPUS_TEST_SCRIN_STORE) || \
    defined(OPUS_TEST_SCRIN_PUBLISH) || defined(OPUS_VIGIL_DISK)
    WRITE_DMA_EXT = 0x35, FLUSH_CACHE_EXT = 0xea,
    HEADER_WRITE = 1u << 6,
#endif
    BLOCK_BYTES = 512, TARGET_SECTORS = 131072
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
#if defined(OPUS_TEST_WRITE) || defined(OPUS_TEST_SCRIN_STORE) || \
    defined(OPUS_TEST_SCRIN_PUBLISH) || defined(OPUS_VIGIL_DISK)
    const uint8_t *sector;
#ifdef OPUS_VIGIL_DISK
    struct scrin_device *device;
#endif
#endif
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

#ifdef OPUS_TEST_WRITE
_Static_assert(SCRATCH_LBA == 16, "Only LBA 16 is writable in F5c");
#endif

#ifdef OPUS_TEST_SCRIN_STORE
_Static_assert(PAYLOAD_BLOCK == 21, "Only blocks 21 and 22 may be staged");
enum
{
    PAYLOAD_LBA = PAYLOAD_BLOCK * (SCRIN_BLOCK_BYTES / BLOCK_BYTES),
    PAYLOAD_SECTORS = 2 * SCRIN_BLOCK_BYTES / BLOCK_BYTES
};
#endif

/**
 * prepare() - Encode a single slot-zero ATA command
 *
 * @dma:     Active command page and sector buffer
 * @opcode:  ATA command selected by the diagnostic
 * @lba:     Validated sector number for a data transfer
 *
 * A flush has no data descriptor. Writes generate one sector at a time.
 */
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
#if defined(OPUS_TEST_WRITE) || defined(OPUS_TEST_SCRIN_STORE) || \
    defined(OPUS_TEST_SCRIN_PUBLISH) || defined(OPUS_VIGIL_DISK)
    if (opcode == FLUSH_CACHE_EXT)
    {
        return;
    }
    if (opcode == WRITE_DMA_EXT)
    {
        page->list[0] |= HEADER_WRITE;
        for (unsigned i = 0; i < BLOCK_BYTES; ++i)
        {
            page->data[i] = dma->sector[i];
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

/**
 * transfer_one() - Borrow an idle AHCI port for one bounded command
 *
 * @base:    Temporary controller mapping
 * @index:   Implemented Q35 port number
 * @dma:     Active transfer state, retained if DMA cannot safely stop
 * @opcode:  ATA command
 * @lba:     Sector number for a data transfer
 *
 * Return: Zero on completion or a diagnostic error string.
 */
static const char *transfer_one(uintptr_t base, unsigned index,
                                struct transfer *dma, unsigned opcode,
                                uint64_t lba)
{
    unsigned expected_bytes = BLOCK_BYTES;
#ifdef OPUS_VIGIL_DISK
    if (opcode == WRITE_DMA_EXT || opcode == FLUSH_CACHE_EXT)
    {
        const struct scrin_device *d = dma->device;
        if (!d || !dma->sector || index != 1)
        {
            return "WRITE NOT AUTHORIZED";
        }
        unsigned first = d->inactive ? SCRIN_BLOCKS - SCRIN_RESERVED : 1;
        unsigned header = d->inactive ? SCRIN_BLOCKS - 1 : 0;
        unsigned block = lba / (SCRIN_BLOCK_BYTES / BLOCK_BYTES);
        int data = block >= SCRIN_RESERVED &&
                   block < SCRIN_BLOCKS - SCRIN_RESERVED && block == d->payload;
        if (opcode == WRITE_DMA_EXT && !data &&
            lba != header * (SCRIN_BLOCK_BYTES / BLOCK_BYTES) &&
            block - first >= SCRIN_RESERVED - 1)
        {
            return "TRANSFER OUTSIDE SAVE PLAN";
        }
        expected_bytes = opcode == FLUSH_CACHE_EXT ? 0 : BLOCK_BYTES;
    }
#elif defined(OPUS_TEST_SCRIN_PUBLISH)
    if (opcode == WRITE_DMA_EXT || opcode == FLUSH_CACHE_EXT)
    {
        enum { SECTORS = SCRIN_BLOCK_BYTES / BLOCK_BYTES };
        uint64_t offset = lba - SCRIN_NEXT_METADATA * SECTORS;
        int replacement = SCRIN_REPLACE &&
            lba - SCRIN_BOUNDARY_START * SECTORS < 2 * SECTORS;
        if (index != 1 || !dma->sector ||
            (opcode == WRITE_DMA_EXT && !replacement &&
             lba != SCRIN_NEXT_HEADER * SECTORS &&
             offset >= (SCRIN_RESERVED - 1) * SECTORS))
        {
            return "TRANSFER OUTSIDE SCRIN PLAN";
        }
        expected_bytes = opcode == FLUSH_CACHE_EXT ? 0 : BLOCK_BYTES;
    }
#elif defined(OPUS_TEST_SCRIN_STORE)
    if (opcode == WRITE_DMA_EXT || opcode == FLUSH_CACHE_EXT)
    {
        if (!dma->sector || index != 1)
        {
            return "SCRIN TRANSFER NOT AUTHORIZED";
        }
        if (opcode == FLUSH_CACHE_EXT)
        {
            expected_bytes = 0;
        }
        else if (lba < PAYLOAD_LBA || lba >= PAYLOAD_LBA + PAYLOAD_SECTORS)
        {
            return "WRITE OUTSIDE SCRIN PAYLOAD";
        }
    }
#endif
#ifdef OPUS_TEST_WRITE
    if (opcode == WRITE_DMA_EXT &&
        (!dma->sector || index != 1 || lba != SCRATCH_LBA))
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
    if (disk->sectors != TARGET_SECTORS || disk->sector_bytes != BLOCK_BYTES)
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

struct disk_reader
{
    uintptr_t base;
    struct ahci_inventory *report;
    struct transfer *dma;
};

#ifdef OPUS_TEST_SCRIN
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

#ifdef OPUS_TEST_SCRIN_STORE
/**
 * store_payload() - Write and flush the fixed two-block payload run
 *
 * @context: Preflighted volume on the dedicated port
 * @bytes:   Two complete blocks including padding
 *
 * Return: Zero or the first transfer error.
 */
static const char *store_payload(void *context, const uint8_t *bytes)
{
    struct disk_reader *disk = context;
    struct transfer *dma = disk->dma;
    unsigned port = disk->report->target;
    const char *error = 0;

    for (unsigned i = 0; i < PAYLOAD_SECTORS && !error; ++i)
    {
        dma->sector = bytes + i * BLOCK_BYTES;
        error = transfer_one(disk->base, port, dma, WRITE_DMA_EXT,
                             PAYLOAD_LBA + i);
    }
    if (!error)
    {
        error = transfer_one(disk->base, port, dma, FLUSH_CACHE_EXT, 0);
    }
    dma->sector = 0;
    return error;
}
#endif

#if defined(OPUS_TEST_SCRIN_PUBLISH) || defined(OPUS_VIGIL_DISK)
/**
 * write_scrin() - Issue one header sector or one allowed block
 *
 * @context:  Preflighted Q35 disk on port one
 * @block:    Inactive metadata or planned replacement block
 * @data:     Source bytes valid through command completion
 * @flush:    Request a cache flush at a phase boundary
 *
 * Return: Zero on completion or the first transfer error.
 */
static const char *write_scrin(void *context, unsigned block,
                                const uint8_t *data, int flush)
{
    struct disk_reader *disk = context;
    struct transfer *dma = disk->dma;
    unsigned port = disk->report->target;
    enum { SECTORS = SCRIN_BLOCK_BYTES / BLOCK_BYTES };
#ifdef OPUS_VIGIL_DISK
    int header = block == 0 || block == SCRIN_BLOCKS - 1;
#else
    int header = block == SCRIN_NEXT_HEADER;
    if (!header && block - SCRIN_NEXT_METADATA >= SCRIN_RESERVED - 1 &&
        !(SCRIN_REPLACE && block - SCRIN_BOUNDARY_START < 2))
    {
        return "INVALID FIXTURE BLOCK";
    }
#endif
    const char *error = 0;
    for (unsigned i = 0; !error && i < (header ? 1 : SECTORS); ++i)
    {
        dma->sector = data + i * BLOCK_BYTES;
        error = transfer_one(disk->base, port, dma, WRITE_DMA_EXT,
                             block * SECTORS + i);
    }
    if (!error && flush)
    {
        error = transfer_one(disk->base, port, dma, FLUSH_CACHE_EXT, 0);
    }
    dma->sector = 0;
    return error;
}
#endif

#ifdef OPUS_VIGIL_DISK
static struct scrin_document *request;
static int saving;
static int suspended;
static int flush_failed;

/**
 * ahci_shutdown_ready() - Check completion of synchronous document writes
 *
 * Return: Zero if a failed transfer left the cache state unknown.
 */
int ahci_shutdown_ready(void)
{
    return !flush_failed;
}

/**
 * write_document() - Flush each block before readback
 *
 * @context: Disk visit
 * @block:   SCRIN block
 * @data:    Source bytes
 *
 * Return: Zero or transfer error.
 */
static const char *write_document(void *context, unsigned block,
                                  const uint8_t *data)
{
    const char *error = write_scrin(context, block, data, 1);
    /* A later successful flush also drains earlier cached transfers. */
    flush_failed = error != 0;
    return error;
}

/**
 * ahci_document() - Reopen the dedicated Q35 disk for one operation
 *
 * @file: Document with block buffer or null for a directory read
 * @save: Nonzero for publication
 *
 * Return: Zero or storage error.
 */
const char *ahci_document(struct scrin_document *file, int save)
{
    if (!file && save)
    {
        return "INVALID SAVE REQUEST";
    }
    if (suspended)
    {
        return "DISK ACCESS SUSPENDED";
    }
    uint64_t flags;
    __asm__ volatile ("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
    request = file;
    saving = save;
    ahci_probe();
    request = 0;
    const struct ahci_inventory *report = ahci_inventory();
    if (flags & (1u << 9))
    {
        __asm__ volatile ("sti" ::: "memory");
    }
    if (report->error || report->phase)
    {
        suspended = 1;
        if (save)
        {
            return "SAVE STATUS UNCERTAIN";
        }
        return report->error ? report->error : report->io_error;
    }
    return report->io_error;
}

/**
 * ahci_directory() - Refresh the root index without enabling writes
 *
 * @volume: Mounted index valid until the next disk operation on success
 *
 * Return: Zero or a storage error.
 */
const char *ahci_directory(const struct scrin_volume **volume)
{
    const char *error = ahci_document(0, 0);
    *volume = error ? 0 : &ahci_inventory()->volume;
    return error;
}

/**
 * ahci_open_text() - Open a complete, verified ASCII and LF document
 *
 * @file: Caller-owned descriptor with one block of writable storage
 * @name: Terminated root name, at most 63 characters
 *
 * Return: Zero on success including absent files, otherwise a message.
 */
const char *ahci_open_text(struct scrin_document *file, const char *name)
{
    unsigned n = 0;
    while (name[n])
    {
        if (n == sizeof file->name - 1)
        {
            return "NAME TOO LONG";
        }
        file->name[n] = name[n];
        ++n;
    }
    file->name[n] = 0;
    const char *error = ahci_document(file, 0);
    if (error)
    {
        return error;
    }
    for (unsigned i = 0; i < file->length; ++i)
    {
        uint8_t ch = file->bytes[i];
        if (ch != '\n' && (ch < 32 || ch > 126))
        {
            return "UNSUPPORTED TEXT - ASCII AND LF ONLY";
        }
    }
    return 0;
}
#endif

#ifndef OPUS_VIGIL_DISK
/**
 * visit_scrin() - Mount the identified disk before lending any operations
 *
 * @disk: Current controller visit on port one
 *
 * Return: Zero or a mount, preflight or scenario error.
 */
static const char *visit_scrin(struct disk_reader *disk)
{
    struct ahci_inventory *report = disk->report;
    struct scrin_volume *v = &report->volume;
    enum { SECTORS = SCRIN_BLOCK_BYTES / BLOCK_BYTES };
    uint64_t blocks = report->ports[1].sectors / SECTORS;
    struct scrin_check_disk checks =
    {
        .context = disk, .read = read_scrin, .volume = v
    };
#if defined(OPUS_TEST_SCRIN_PLAN) || defined(OPUS_TEST_SCRIN_PAYLOAD)
    struct scrin_space space;
    checks.space = &space;
    const char *error = scrin_mount_space(v, read_scrin, disk, blocks, &space);
#else
    const char *error = scrin_mount(v, read_scrin, disk, blocks);
#endif
    if (error)
    {
        return error;
    }
#ifdef OPUS_TEST_SCRIN_GUARD
    /* Never advertise a clean target with corrupt current contents. */
    for (unsigned i = 1; i < SCRIN_RECORDS; ++i)
    {
        if (v->entries[i].type == SCRIN_FILE)
        {
            error = scrin_verify_file(v, i, read_scrin, disk);
            if (error)
            {
                return error;
            }
        }
    }
#endif
#ifdef OPUS_TEST_SCRIN_BOUNDARY
    checks.visit = report->completed_reads;
    checks.sector_count = &report->stats.block_commands;
    checks.sectors_per_block = SECTORS;
#endif
#ifdef OPUS_TEST_SCRIN_STORE
    checks.store = store_payload;
#endif
#ifdef OPUS_TEST_SCRIN_PUBLISH
    checks.write = write_scrin;
#endif
    return scrin_checks_run(&checks);
}
#endif

/**
 * visit_disk() - Use the selected SCRIN volume during one AHCI visit
 *
 * @base:    Temporary controller mapping
 * @report:  Disk inventory and output for the startup listing
 * @dma:     Transfer context valid for this visit
 *
 * Return: Zero on success or a diagnostic error string.
 */
static const char *visit_disk(uintptr_t base, struct ahci_inventory *report,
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
#ifdef OPUS_VIGIL_DISK
    struct scrin_volume *v = &report->volume;
    if (!request && !saving)
    {
        return scrin_mount(v, read_scrin, &disk, SCRIN_BLOCKS);
    }
    struct scrin_device device =
    {
        .context = &disk, .read = read_scrin, .write = write_document
    };
    dma->device = saving ? &device : 0;
    error = scrin_document_io(v, &device, request, saving);
    dma->device = 0;
    return error;
#else
    return visit_scrin(&disk);
#endif
}
#else
/**
 * ahci_read_sector() - Read through the current bounded F5 visit
 *
 * @disk: Identified data disk
 * @lba:  Volume-relative sector number
 * @data: Borrowed bytes valid until the next command on success
 *
 * Return: Zero or the range or transfer error.
 */
const char *ahci_read_sector(struct disk_reader *disk, uint64_t lba,
                             const volatile uint8_t **data)
{
    const char *error = read_block(disk->base, disk->report, disk->dma, lba);
    *data = error ? 0 : disk->dma->page->data;
    return error;
}

#ifdef OPUS_TEST_WRITE
/**
 * ahci_write_scratch() - Write and flush only the preflighted F5c sector
 *
 * @disk: Identified device for this visit
 * @data: One sector of test bytes
 *
 * Return: Zero or the first authorization or transfer error.
 */
const char *ahci_write_scratch(struct disk_reader *disk, const uint8_t *data)
{
    struct ahci_inventory *report = disk->report;
    if (report->target != 1 || !report->ports[1].flush_ext || !data)
    {
        return "WRITE NOT AUTHORIZED";
    }
    report->phase = "WRITE";
    disk->dma->sector = data;
    const char *error = transfer_one(disk->base, 1, disk->dma, WRITE_DMA_EXT,
                                     SCRATCH_LBA);
    disk->dma->sector = 0;
    if (!error)
    {
        report->phase = "FLUSH";
        error = transfer_one(disk->base, 1, disk->dma, FLUSH_CACHE_EXT, 0);
    }
    return error;
}
#endif

/* Only an identified target can enter the F5 scenarios. */
static const char *visit_disk(uintptr_t base, struct ahci_inventory *report,
                              struct transfer *dma)
{
    const char *error = identify(base, report, dma);
    struct disk_reader disk = {base, report, dma};
    return error ? error : ahci_checks_run(&disk, report, out_of_range);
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
                                         : visit_disk(base, report, &dma);
#ifdef OPUS_VIGIL_DISK
    if (dma.retain)
    {
        suspended = 1;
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
