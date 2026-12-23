#include "scrin_checks.h"

enum
{
    BLOCK = SCRIN_BLOCK_BYTES,
    LAST = SCRIN_BLOCKS - 1,
    B_DIRECTORY = SCRIN_BLOCKS - SCRIN_RESERVED,
    RECORD = 256,
    BOUNDARY_ID = 3,
    EMPTY_ID = 4,
    EDIT_ID = SCRIN_CREATE_EMPTY ? EMPTY_ID : BOUNDARY_ID,
    SOURCE_TABLE = SCRIN_NEXT_SLOT ? 2 : B_DIRECTORY,
    SOURCE_HEADER = SCRIN_NEXT_SLOT ? 0 : LAST,
    SOURCE_BITMAP = SCRIN_NEXT_SLOT ? 1 : LAST - 1,
    LENGTH = BLOCK + 1
};

/* Only changed blocks need storage. Read unchanged bytes on demand. */
struct preview
{
    scrin_reader read;
    void *context;
    unsigned start;
    uint8_t header[BLOCK];
    uint8_t bitmap[BLOCK];
    uint8_t directory[BLOCK];
    uint8_t payload[2 * BLOCK];
};

/**
 * put() - Store one little-endian SCRIN field
 *
 * @p:      First output byte
 * @value:  Unsigned field value
 * @size:   Field width in bytes, 1 through 8
 */
static void put(uint8_t *p, uint64_t value, unsigned size)
{
    for (unsigned i = 0; i < size; ++i)
    {
        p[i] = (uint8_t)value;
        value >>= 8;
    }
}

/**
 * preview_read() - Overlay the inactive slot on the current disk
 *
 * @context:  Live preview and underlying read-only device
 * @index:    Volume-relative block requested by the SCRIN reader
 * @out:      Destination for one complete 4 KiB block
 *
 * Only the Boundary.txt preview supplies synthetic data blocks.
 *
 * Return: Zero on success or the underlying reader's error.
 */
static const char *preview_read(void *context, unsigned index, uint8_t *out)
{
    struct preview *p = context;
    const uint8_t *source;
    if (index == SCRIN_NEXT_HEADER)
    {
        source = p->header;
    }
    else if (index == SCRIN_NEXT_BITMAP)
    {
        source = p->bitmap;
    }
    else if (index == SCRIN_NEXT_TABLE)
    {
        source = p->directory;
    }
    else if (index - SCRIN_NEXT_TABLE < SCRIN_RESERVED - 2)
    {
        return p->read(p->context, SOURCE_TABLE + index - SCRIN_NEXT_TABLE, out);
    }
    else if (!SCRIN_METADATA_ONLY && index - p->start < 2)
    {
        source = p->payload + (index - p->start) * BLOCK;
    }
    else
    {
        return p->read(p->context, index, out);
    }
    for (unsigned i = 0; i < BLOCK; ++i)
    {
        out[i] = source[i];
    }
    return 0;
}

/**
 * create_record() - Initialize an unused root child
 *
 * @p:  Preview with a validated allocation plan and copied metadata
 *
 * The unused slot is entirely zero, including the record CRC field.
 * Unknown timestamps, parent ID and unused descriptors remain zero.
 *
 * Return: Zero on success or a fixture precondition error.
 */
static const char *create_record(struct preview *p)
{
    const char *name = SCRIN_CREATE_EMPTY ? "Empty.txt" : "Boundary.txt";
    unsigned length = SCRIN_CREATE_EMPTY ? sizeof "Empty.txt" - 1
                                      : sizeof "Boundary.txt" - 1;
    uint8_t *r = p->directory + EDIT_ID * RECORD;
    if (p->directory[1] & 1)
    {
        return "READ ONLY ROOT";
    }
    for (unsigned i = 0; i < RECORD; ++i)
    {
        if (r[i])
        {
            return "NEW RECORD IN USE";
        }
    }
    r[0] = SCRIN_FILE;
    r[2] = length;
    for (unsigned i = 0; i < length; ++i)
    {
        r[0x20 + i] = name[i];
    }
    return 0;
}

/**
 * edit_record() - Apply the fixture change to the copied directory
 *
 * @p:  Preview derived from the current validated slot
 *
 * Only the successor releases the old extent. The predecessor still
 * protects it. Preserve creation time and use zero for unknown mtime.
 *
 * Return: Zero on success or a record or permission error.
 */
static const char *edit_record(struct preview *p)
{
    uint8_t *r = p->directory + EDIT_ID * RECORD;
    if (SCRIN_DELETE)
    {
        /* The validated A7 record owns the only run crossing 23–24. */
        if (p->directory[1] || r[0] != SCRIN_FILE || r[1] || r[3] != 1 ||
            r[0x60] != SCRIN_BOUNDARY_START || r[0x68] != 2 ||
            p->bitmap[2] != 0x97 || p->bitmap[3] != 1)
        {
            return "UNEXPECTED DELETION SOURCE";
        }
        for (unsigned i = 0; i < RECORD; ++i)
        {
            r[i] = 0;
        }
        for (unsigned i = SCRIN_BOUNDARY_START; i < SCRIN_BOUNDARY_START + 2; ++i)
        {
            p->bitmap[i / 8] &= ~(1u << (i % 8));
        }
        return 0;
    }
    if (SCRIN_REPLACE)
    {
        if (r[0] != SCRIN_FILE || r[1] || r[3] != 1 ||
            r[0x60] != 21 || r[0x68] != 2 || p->bitmap[2] != 0x77 ||
            p->bitmap[3] != 0)
        {
            return "UNEXPECTED BOUNDARY RECORD";
        }
        p->bitmap[2] &= ~0x60u;
        put(r + 0x18, 0, 8);
        put(r + 0xc4, 0, 4);
    }
    else
    {
        const char *error = create_record(p);
        if (error)
        {
            return error;
        }
    }
    if (SCRIN_CREATE_EMPTY)
    {
        /* Length, run count and empty content CRC are already zero. */
        put(r + 0xc4, ~scrin_crc_update(UINT32_MAX, r, RECORD), 4);
        return 0;
    }
    if (!SCRIN_REPLACE)
    {
        for (unsigned i = 0; i < BLOCK; ++i)
        {
            p->payload[i] = 'A' + i % 26;
            p->payload[BLOCK + i] = i ? 0 : '!';
        }
    }
    r[3] = 1;
    put(r + 8, LENGTH, 8);
    put(r + 0x60, p->start, 8);
    put(r + 0x68, 2, 4);
    put(r + 0xc0, ~scrin_crc_update(UINT32_MAX, p->payload, LENGTH), 4);
    put(r + 0xc4, ~scrin_crc_update(UINT32_MAX, r, RECORD), 4);
    for (unsigned i = p->start; i < p->start + 2; ++i)
    {
        p->bitmap[i / 8] |= 1u << (i % 8);
    }
    return 0;
}

/**
 * stage() - Construct the successor from the current slot
 *
 * @p:           Preview with a live device reader and planned start block
 * @generation:  Validated current counter with room for a successor
 *
 * Copy only the current bitmap. Empty.txt needs no new blocks.
 * Stream the directory CRC so no 64 KiB table is placed on the stack.
 *
 * Return: Zero for a sealed preview or the first read or layout error.
 */
static const char *stage(struct preview *p, uint64_t generation)
{
    const char *error = p->read(p->context, SOURCE_HEADER, p->header);
    if (!error)
    {
        error = p->read(p->context, SOURCE_BITMAP, p->bitmap);
    }
    if (!error)
    {
        error = p->read(p->context, SOURCE_TABLE, p->directory);
    }
    if (error)
    {
        return error;
    }
    error = edit_record(p);
    if (error)
    {
        return error;
    }
    uint8_t chunk[BLOCK];
    uint32_t crc = UINT32_MAX;
    for (unsigned i = 0; i < SCRIN_RESERVED - 2; ++i)
    {
        error = preview_read(p, SCRIN_NEXT_TABLE + i, chunk);
        if (error)
        {
            return error;
        }
        crc = scrin_crc_update(crc, chunk, BLOCK);
    }
    uint8_t *h = p->header;
    h[14] = SCRIN_NEXT_SLOT;
    put(h + 0x40, generation + 1, 8);
    put(h + 0x60, SCRIN_NEXT_BITMAP, 8);
    put(h + 0x68, SCRIN_NEXT_TABLE, 8);
    put(h + 0x70, ~scrin_crc_update(UINT32_MAX, p->bitmap, BLOCK), 4);
    put(h + 0x74, ~crc, 4);
    put(h + 0x78, 0, 4);
    put(h + 0x78, ~scrin_crc_update(UINT32_MAX, h, 512), 4);
    return 0;
}

/**
 * verify_preview() - Remount the staged generation and read its files
 *
 * @p:  Sealed successor view
 * @v:  Reusable output index for the mount
 *
 * Return: Zero if both slots validate and all files match.
 */
static const char *verify_preview(struct preview *p, struct scrin_volume *v)
{
    const char *error = scrin_mount(v, preview_read, p, SCRIN_BLOCKS);
    if (error)
    {
        return error;
    }
    if (v->warning || v->slot != SCRIN_NEXT_SLOT ||
        v->generation != SCRIN_NEXT_GENERATION ||
        scrin_lookup(v, 0, "Welcome.txt") != 1 ||
        scrin_lookup(v, 0, "Version.txt") != 2)
    {
        return "INVALID SUCCESSOR";
    }
    if (SCRIN_NEXT_GENERATION >= 6 &&
        (scrin_lookup(v, 0, "Empty.txt") != EMPTY_ID ||
         v->entries[EMPTY_ID].length ||
         scrin_verify_file(v, EMPTY_ID, preview_read, p)))
    {
        return "INVALID EMPTY FILE";
    }
    uint8_t data[LENGTH];
    error = scrin_verify_file(v, 1, preview_read, p);
    if (!error)
    {
        error = scrin_read_file(v, 2, preview_read, p, data, 1);
    }
    if (error || v->entries[2].length != 1 || data[0] != 'B')
    {
        return error ? error : "CURRENT FILE LOST";
    }
    int id = scrin_lookup(v, 0, "Boundary.txt");
    if (SCRIN_DELETE)
    {
        return id < 0 && !v->entries[BOUNDARY_ID].type ? 0 : "DELETE FAILED";
    }
    if (id != BOUNDARY_ID || v->entries[BOUNDARY_ID].length != LENGTH)
    {
        return "INVALID BOUNDARY FILE";
    }
    error = scrin_read_file(v, BOUNDARY_ID, preview_read, p, data, sizeof data);
    if (error)
    {
        return error;
    }
    for (unsigned i = 0; i < LENGTH; ++i)
    {
        unsigned first = SCRIN_REPLACE ? 'a' : 'A';
        unsigned last = SCRIN_REPLACE ? '?' : '!';
        if (data[i] != (i == BLOCK ? last : first + i % 26))
        {
            return "SUCCESSOR CONTENT ERROR";
        }
    }
    return 0;
}

const char scrin_disk_full[] = "DISK FULL";
const char scrin_uncertain[] = "SAVE STATUS UNCERTAIN";

/**
 * prepare_successor() - Validate the source and test the sealed view
 *
 * @p:        Output preview valid until the device context expires
 * @v:        Current index, replaced by the preview on success
 * @space:    Validated bitmap pair
 * @read:     Source block reader
 * @context:  Live device context
 *
 * Return: Zero for a complete preview or the first error.
 */
static const char *prepare_successor(struct preview *p, struct scrin_volume *v,
                                     const struct scrin_space *space,
                                     scrin_reader read, void *context)
{
    struct scrin_plan plan;
    int existing = SCRIN_DELETE || SCRIN_REPLACE;
    uint64_t bytes = SCRIN_METADATA_ONLY ? 0 : LENGTH;
    const char *name = SCRIN_CREATE_EMPTY ? "Empty.txt" : "Boundary.txt";
    int id = scrin_lookup(v, 0, name);
    if (v->warning || v->slot == SCRIN_NEXT_SLOT ||
        v->generation != SCRIN_NEXT_GENERATION - 1 ||
        space->generation != v->generation ||
        (existing ? id != BOUNDARY_ID : id >= 0) ||
        (existing && v->entries[BOUNDARY_ID].length != LENGTH))
    {
        return "UNEXPECTED SUCCESSOR SOURCE";
    }
    enum scrin_result result = scrin_plan_file(space, bytes, &plan);
    if (result == SCRIN_FULL && !plan.count)
    {
        return scrin_disk_full;
    }
    if (result != SCRIN_FITS ||
        (SCRIN_METADATA_ONLY ? plan.count != 0 :
         plan.count != 1 || plan.runs[0].start != SCRIN_BOUNDARY_START ||
         plan.runs[0].count != 2))
    {
        return "UNEXPECTED SUCCESSOR SOURCE";
    }
    p->read = read;
    p->context = context;
    p->start = SCRIN_METADATA_ONLY ? 0 : plan.runs[0].start;
    const char *error = stage(p, v->generation);
    return error ? error : verify_preview(p, v);
}

#if defined(OPUS_TEST_SCRIN_PUBLISH) || defined(OPUS_TEST_SCRIN_FULL)
/**
 * confirm_block() - Compare a flushed block with its intended bytes
 *
 * @p:      Live disk reader and staged metadata
 * @index:  Permitted volume block number
 * @want:   Expected full block including reserved header padding
 *
 * Return: Zero on a match or an I/O or comparison error.
 */
static const char *confirm_block(struct preview *p, unsigned index,
                                 const uint8_t *want)
{
    uint8_t actual[BLOCK];
    const char *error = p->read(p->context, index, actual);
    if (error)
    {
        return error;
    }
    for (unsigned i = 0; i < BLOCK; ++i)
    {
        if (actual[i] != want[i])
        {
            return "SLOT READBACK MISMATCH";
        }
    }
    return 0;
}

/**
 * scrin_publish() - Publish the verified successor under exclusive access
 *
 * @v:            Current index, usable again only on success
 * @space:        Both allocation maps, refreshed on success
 * @read:         Physical block reader
 * @write:        Restricted fixture writer with an optional flush
 * @context:      Live device with the staged payload already checked
 * @replacement:  Caller-owned 4,097-byte edit for A7, otherwise null
 *
 * Keep the current slot intact. Stop at the first error. Never retry
 * a final header automatically.
 *
 * Return: Zero after remount, a precommit error or uncertain status.
 */
const char *scrin_publish(struct scrin_volume *v, struct scrin_space *space,
                          scrin_reader read, scrin_writer write, void *context,
                          const uint8_t *replacement)
{
    struct preview p;
    if (SCRIN_REPLACE)
    {
        if (!replacement)
        {
            return "MISSING REPLACEMENT";
        }
        for (unsigned i = 0; i < sizeof p.payload; ++i)
        {
            p.payload[i] = i < LENGTH ? replacement[i] : 0;
        }
    }
    const char *error = prepare_successor(&p, v, space, read, context);
    if (error)
    {
        return error;
    }
    if (SCRIN_REPLACE)
    {
        /* Flush both replacement blocks before retiring any metadata. */
        error = write(context, p.start, p.payload, 0);
        if (!error)
        {
            error = write(context, p.start + 1, p.payload + BLOCK, 1);
        }
        for (unsigned i = 0; !error && i < 2; ++i)
        {
            error = confirm_block(&p, p.start + i, p.payload + i * BLOCK);
        }
        if (error)
        {
            return error;
        }
    }
    static const uint8_t zero[BLOCK];
    unsigned header = SCRIN_NEXT_HEADER;
    unsigned first = SCRIN_NEXT_METADATA;
    unsigned end = first + SCRIN_RESERVED - 1;
    error = write(context, header, zero, 1);
    if (!error)
    {
        error = confirm_block(&p, header, zero);
    }

    uint8_t data[BLOCK];
    for (unsigned i = first; !error && i < end; ++i)
    {
        error = preview_read(&p, i, data);
        if (!error)
        {
            error = write(context, i, data, i == end - 1);
        }
    }
    for (unsigned i = first; !error && i < end; ++i)
    {
        error = preview_read(&p, i, data);
        if (!error)
        {
            error = confirm_block(&p, i, data);
        }
    }
    if (error)
    {
        return error;
    }
    if (write(context, header, p.header, 1) ||
        confirm_block(&p, header, p.header) ||
        scrin_mount_space(v, read, context, SCRIN_BLOCKS, space))
    {
        return scrin_uncertain;
    }
    return 0;
}
#else
/**
 * scrin_check_successor() - Exercise a single creation entirely in RAM
 *
 * @v:        Mounted fixture index, restored from disk on success
 * @space:    Both validated bitmaps from the same mount
 * @read:     Read-only block callback valid for the whole check
 * @context:  Live device context passed to read
 *
 * Test normal selection and fallback after a damaged preview header.
 * The final mount bypasses the preview to verify the original disk.
 *
 * Return: Zero on success or the first failed check.
 */
const char *scrin_check_successor(struct scrin_volume *v,
                                  const struct scrin_space *space,
                                  scrin_reader read, void *context)
{
    struct preview p;
    const char *error = prepare_successor(&p, v, space, read, context);
    if (error)
    {
        return error;
    }

    /* Damage only the RAM copy of A's header CRC. */
    p.header[0x78] ^= 1;
    error = scrin_mount(v, preview_read, &p, SCRIN_BLOCKS);
    if (error || !v->warning || v->slot != 1 || v->generation != 4 ||
        scrin_lookup(v, 0, "Boundary.txt") >= 0)
    {
        return error ? error : "FALLBACK FAILED";
    }
    error = scrin_mount(v, read, context, SCRIN_BLOCKS);
    if (error || v->warning || v->slot != 1 || v->generation != 4 ||
        scrin_lookup(v, 0, "Boundary.txt") >= 0)
    {
        return error ? error : "DISK GENERATION CHANGED";
    }
    return scrin_verify_file(v, 2, read, context);
}
#endif
