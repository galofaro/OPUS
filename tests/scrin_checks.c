#include "scrin_checks.h"

#ifdef OPUS_TEST_SCRIN_REOPEN
/**
 * read_welcome() - Compare Welcome.txt with the prepared fixture
 *
 * @v:    Reopened volume
 * @disk: Reader for this visit
 *
 * Return: Zero for the exact expected bytes or a read or content error.
 */
static const char *read_welcome(const struct scrin_volume *v,
                                struct scrin_check_disk *disk)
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
    const char *error = scrin_read_file(v, id, disk->read, disk->context,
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
/**
 * read_boundary() - Check the file length, sector count and buffer guards
 *
 * @v:     Reopened volume
 * @disk:  Reader and command counter for this visit
 * @empty: Select the zero-length file instead of the two-block file
 *
 * Return: Zero if only the requested bytes were copied, or a check error.
 */
static const char *read_boundary(const struct scrin_volume *v,
                                 struct scrin_check_disk *disk, int empty)
{
    enum { GUARD = 0xA5 };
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
    unsigned before = *disk->sector_count;
    const char *error = scrin_read_file(v, id, disk->read, disk->context,
                                         bytes + 1, length);
    if (error)
    {
        return error;
    }
    /* One directory block plus zero or two payload blocks. */
    unsigned sectors = *disk->sector_count - before;
    if (sectors != (empty ? 1 : 3) * disk->sectors_per_block)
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

#ifdef OPUS_TEST_SCRIN_PAYLOAD
/**
 * check_payload() - Inspect both complete blocks through the device
 *
 * @disk:   Validated SCRIN device for this visit
 * @blank:  Require all zeros before the first write when nonzero
 *
 * Compare padding too, but include only logical bytes in the CRC.
 *
 * Return: Zero on an exact match or the first transfer or content error.
 */
static const char *check_payload(struct scrin_check_disk *disk, int blank)
{
    uint8_t data[SCRIN_BLOCK_BYTES];
    uint32_t crc = UINT32_MAX;
    for (unsigned i = 0; i < 2; ++i)
    {
        const char *error = disk->read(disk->context, PAYLOAD_BLOCK + i, data);
        if (error)
        {
            return error;
        }
        for (unsigned j = 0; j < sizeof data; ++j)
        {
            unsigned offset = i * SCRIN_BLOCK_BYTES + j;
            if (data[j] != (blank ? 0 : scrin_fixtures_byte(offset)))
            {
                return blank ? "PAYLOAD NOT EMPTY" : "PAYLOAD MISMATCH";
            }
        }
        crc = scrin_crc_update(crc, data, i ? 1 : sizeof data);
    }
    uint32_t expected = SCRIN_DELETE ? 0x3f081963u : 0x7ab57afeu;
    return blank || ~crc == expected ? 0 : "PAYLOAD CRC ERROR";
}

#if defined(OPUS_TEST_SCRIN_UPDATE) && !defined(OPUS_TEST_SCRIN_PUBLISHED)
/* The editor owns these bytes across a failed transaction and remount. */
static uint8_t pending_edit[SCRIN_BLOCK_BYTES + 1];
#endif

#ifdef OPUS_TEST_SCRIN_FULL
/**
 * refuse_write() - Catch any attempt to write or flush the full fixture
 *
 * @context:  Live diagnostic disk
 * @block:    Unused requested block
 * @data:     Unused source buffer
 * @flush:    Unused flush request
 *
 * Return: An unconditional test failure without issuing an ATA command.
 */
static const char *refuse_write(void *context, unsigned block,
                                const uint8_t *data, int flush)
{
    (void)context;
    (void)block;
    (void)data;
    (void)flush;
    return "UNEXPECTED WRITE ON FULL DISK";
}

/**
 * check_full() - Attempt the B6 replacement with one free block
 *
 * @disk:   Validated device, retained through a fresh mount
 * @space:  Both validated allocation maps
 *
 * Return: Zero only after the failed save, remount and content checks.
 */
static const char *check_full(struct scrin_check_disk *disk,
                              struct scrin_space *space)
{
    struct scrin_volume *v = disk->volume;
    if (v->slot != 1 || v->generation != 6 ||
        scrin_lookup(v, 0, "Filler.bin") != 5 ||
        scrin_lookup(v, 0, "Empty.txt") != 4)
    {
        return "EXPECTED FULL B6 FIXTURE";
    }
    for (unsigned i = 0; i < sizeof space->used[0]; ++i)
    {
        /* Only bit 3 of byte 2 (block 19) may be clear. */
        unsigned expected = i == 2 ? 0xf7 : 0xff;
        if (space->used[0][i] != expected || space->used[1][i] != expected)
        {
            return "EXPECTED ONE FREE BLOCK";
        }
    }
    const char *error = check_payload(disk, 0);
    if (error)
    {
        return error;
    }
    scrin_fixtures_edit(pending_edit);
    error = scrin_publish(v, space, disk->read, refuse_write, disk->context,
                          pending_edit);
    if (error != scrin_disk_full)
    {
        return error ? error : "FULL SAVE FALSE SUCCESS";
    }

    error = scrin_mount_space(v, disk->read, disk->context,
                              SCRIN_BLOCKS, space);
    if (error)
    {
        return error;
    }
    uint8_t saved[sizeof pending_edit];
    uint8_t guard = 0xa5;
    if (v->warning || v->generation != 6 || v->slot != 1 ||
        scrin_lookup(v, 0, "Boundary.txt") != 3 ||
        v->entries[3].length != sizeof saved ||
        scrin_lookup(v, 0, "Empty.txt") != 4 || v->entries[4].length ||
        scrin_read_file(v, 4, disk->read, disk->context, &guard, 0) ||
        guard != 0xa5)
    {
        return "FULL REMOUNT FAILED";
    }
    error = scrin_read_file(v, 3, disk->read, disk->context,
                            saved, sizeof saved);
    if (error)
    {
        return error;
    }
    for (unsigned i = 0; i < sizeof saved; ++i)
    {
        unsigned edit = i == SCRIN_BLOCK_BYTES ? '?' : 'a' + i % 26;
        if (saved[i] != scrin_fixtures_byte(i) || pending_edit[i] != edit)
        {
            return "SAVED OR UNSAVED BYTES LOST";
        }
    }
    return 0;
}
#endif

#if (defined(OPUS_TEST_SCRIN_PUBLISH) || \
     defined(OPUS_TEST_SCRIN_PUBLISHED)) && \
    !defined(OPUS_TEST_SCRIN_FAULT)
/**
 * check_publication() - Inspect the physical successor index and contents
 *
 * @disk:   Mounted guarded device
 * @space:  Validated allocation maps
 *
 * Return: Zero if all files and the staged blocks match.
 */
static const char *check_publication(struct scrin_check_disk *disk,
                                     const struct scrin_space *space)
{
    struct scrin_volume *v = disk->volume;
    if (v->warning || v->slot != SCRIN_NEXT_SLOT ||
        v->generation != SCRIN_NEXT_GENERATION ||
        space->generation != v->generation ||
        scrin_lookup(v, 0, "Welcome.txt") != 1 ||
        scrin_lookup(v, 0, "Version.txt") != 2)
    {
        return "UNEXPECTED PUBLICATION";
    }
    int id = scrin_lookup(v, 0, "Boundary.txt");
    if (SCRIN_DELETE)
    {
        struct scrin_plan plan;
        if (id >= 0 || v->entries[3].type ||
            space->used[0][2] != 0x97 || space->used[0][3] != 1 ||
            space->used[1][2] != 0x17 || space->used[1][3] ||
            scrin_plan_file(space, SCRIN_BLOCK_BYTES + 1, &plan)
                != SCRIN_FITS ||
            plan.count != 1 || plan.runs[0].start != 21 ||
            plan.runs[0].count != 2)
        {
            return "INVALID DELETION OR ALLOCATION";
        }
    }
    else if (id != 3 || v->entries[3].length != SCRIN_BLOCK_BYTES + 1 ||
             space->used[0][2] != (SCRIN_REPLACE ? 0x97 : 0x77) ||
             space->used[0][3] != (SCRIN_REPLACE ? 1 : 0) ||
             space->used[1][2] != (SCRIN_NEXT_GENERATION >= 6 ? 0x77 : 0x17))
    {
        return "UNEXPECTED BOUNDARY FILE";
    }
    if (SCRIN_CREATE_EMPTY)
    {
        for (unsigned i = 0; i < sizeof space->used[0]; ++i)
        {
            if (space->used[0][i] != space->used[1][i])
            {
                return "EMPTY FILE CHANGED BITMAP";
            }
        }
    }
    if (SCRIN_NEXT_GENERATION >= 6)
    {
        uint8_t guard = 0xa5;
        if (scrin_lookup(v, 0, "EMPTY.TXT") != 4 || v->entries[4].length ||
            scrin_read_file(v, 4, disk->read, disk->context, &guard, 0) ||
            guard != 0xa5)
        {
            return "EMPTY READ FAILED";
        }
    }
    for (unsigned i = 1; i <= (SCRIN_DELETE ? 2 : 3); ++i)
    {
        const char *error = scrin_verify_file(v, i, disk->read, disk->context);
        if (error)
        {
            return error;
        }
    }
    if (SCRIN_REPLACE)
    {
        uint8_t data[SCRIN_BLOCK_BYTES + 1];
        const char *error = scrin_read_file(v, 3, disk->read, disk->context,
                                            data, sizeof data);
        if (error)
        {
            return error;
        }
        for (unsigned i = 0; i < SCRIN_BLOCK_BYTES; ++i)
        {
            if (data[i] != 'a' + i % 26)
            {
                return "REPLACEMENT CONTENT ERROR";
            }
        }
        if (data[SCRIN_BLOCK_BYTES] != '?' ||
            ~scrin_crc_update(UINT32_MAX, data, sizeof data) != 0x3f081963u)
        {
            return "REPLACEMENT CRC ERROR";
        }
    }
    /* The predecessor still owns the original, including its tail padding. */
    return check_payload(disk, 0);
}
#endif

#if !defined(OPUS_TEST_SCRIN_PUBLISHED) && !defined(OPUS_TEST_SCRIN_EMPTY) && \
    !defined(OPUS_TEST_SCRIN_UPDATE) && !defined(OPUS_TEST_SCRIN_DELETE)
/**
 * payload_test() - Check that both generations still leave 21 and 22 free
 *
 * @disk:   Guarded device with verified live files
 * @space:  Bitmaps from this mount
 *
 * Only the payload writer may fill the initially blank run. This check cannot
 * publish a directory entry or change allocation metadata.
 *
 * Return: Zero after readback or the first failed check.
 */
static const char *payload_test(struct scrin_check_disk *disk,
                                const struct scrin_space *space)
{
    const struct scrin_volume *v = disk->volume;
    struct scrin_plan plan;
    if (v->slot != 1 || v->generation != 4 || space->generation != 4 ||
        scrin_lookup(v, 0, "Boundary.txt") >= 0 ||
        scrin_plan_file(space, SCRIN_BLOCK_BYTES + 1, &plan) != SCRIN_FITS ||
        plan.count != 1 || plan.runs[0].start != PAYLOAD_BLOCK ||
        plan.runs[0].count != 2)
    {
        return "UNEXPECTED PAYLOAD PLAN";
    }
#ifdef OPUS_TEST_SCRIN_STORE
    const char *error = check_payload(disk, 1);
    if (error)
    {
        return error;
    }
    uint8_t bytes[2 * SCRIN_BLOCK_BYTES];
    for (unsigned i = 0; i < sizeof bytes; ++i)
    {
        bytes[i] = scrin_fixtures_byte(i);
    }
    error = disk->store(disk->context, bytes);
    if (error)
    {
        return error;
    }
#endif
    return check_payload(disk, 0);
}
#endif
#endif

/**
 * scrin_checks_run() - Exercise the selected mounted fixture
 *
 * @disk: Borrowed volume and operations for one visit
 *
 * Return: Zero on success or the first failed check.
 */
const char *scrin_checks_run(struct scrin_check_disk *disk)
{
#ifdef OPUS_TEST_SCRIN_PLAN
    const char *error = scrin_check_plan(disk->space);
#ifdef OPUS_TEST_SCRIN_SUCCESSOR
    if (!error)
    {
        error = scrin_check_successor(disk->volume, disk->space, disk->read,
                                      disk->context);
    }
#endif
    return error;
#elif defined(OPUS_TEST_SCRIN_FULL)
    return check_full(disk, disk->space);
#elif defined(OPUS_TEST_SCRIN_PUBLISH)
    const uint8_t *replacement = 0;
#if defined(OPUS_TEST_SCRIN_EMPTY) || defined(OPUS_TEST_SCRIN_UPDATE) || \
    defined(OPUS_TEST_SCRIN_DELETE)
    const char *error = check_payload(disk, 0);
#else
    const char *error = payload_test(disk, disk->space);
#endif
    if (error)
    {
        return error;
    }
#ifdef OPUS_TEST_SCRIN_UPDATE
    scrin_fixtures_edit(pending_edit);
    replacement = pending_edit;
#endif
#ifdef OPUS_TEST_SCRIN_FAULT
    return scrin_check_fault(disk->volume, disk->space, disk->read,
                             disk->write, disk->context, replacement);
#else
    error = scrin_publish(disk->volume, disk->space, disk->read,
                          disk->write, disk->context, replacement);
    if (error)
    {
        return error;
    }
    return check_publication(disk, disk->space) ? "SAVE STATUS UNCERTAIN" : 0;
#endif
#elif defined(OPUS_TEST_SCRIN_PUBLISHED)
    return check_publication(disk, disk->space);
#elif defined(OPUS_TEST_SCRIN_PAYLOAD)
    return payload_test(disk, disk->space);
#elif defined(OPUS_TEST_SCRIN_GUARD)
    (void)disk;
    return 0;
#elif defined(OPUS_TEST_SCRIN_REOPEN)
#ifdef OPUS_TEST_SCRIN_BOUNDARY
    if (disk->visit)
    {
        return read_boundary(disk->volume, disk, disk->visit == 1);
    }
#endif
    return read_welcome(disk->volume, disk);
#else
    struct scrin_volume *v = disk->volume;
    int id = scrin_lookup(v, 0, "WELCOME.TXT");
    if (id >= 0)
    {
        v->file_error = scrin_verify_file(v, id, disk->read, disk->context);
    }
    return 0;
#endif
}
