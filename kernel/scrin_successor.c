#include "scrin.h"

enum
{
    BLOCK = SCRIN_BLOCK_BYTES,
    LAST = SCRIN_BLOCKS - 1,
    B_DIRECTORY = SCRIN_BLOCKS - SCRIN_RESERVED,
    RECORD = 256,
    NEW_ID = 3,
    LENGTH = BLOCK + 1
};

/* Only changed blocks need storage. The original disk stays read-only. */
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
 * preview_read() - Present the proposed A and the original B together
 *
 * @context:  Live preview and underlying read-only device
 * @index:    Volume-relative block requested by the SCRIN reader
 * @out:      Destination for one complete 4 KiB block
 *
 * Unmodified directory blocks come from B at the same table offset.
 * The two proposed data blocks were free in both validated generations.
 *
 * Return: Zero on success or the underlying reader's error.
 */
static const char *preview_read(void *context, unsigned index, uint8_t *out)
{
    struct preview *p = context;
    const uint8_t *source;
    if (index < 3)
    {
        source = index == 0 ? p->header : index == 1 ? p->bitmap : p->directory;
    }
    else if (index < SCRIN_RESERVED)
    {
        return p->read(p->context, B_DIRECTORY + index - 2, out);
    }
    else if (index == p->start || index == p->start + 1)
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
 * add_file() - Encode the new root child in B's copied first table block
 *
 * @p:  Preview with a validated free two-block run and copied metadata
 *
 * The unused slot is entirely zero, including the record CRC field.
 * Unknown timestamps, parent ID and unused descriptors remain zero.
 *
 * Return: Zero on success or a fixture precondition error.
 */
static const char *add_file(struct preview *p)
{
    static const char name[] = "Boundary.txt";
    uint8_t *r = p->directory + NEW_ID * RECORD;
    if (p->directory[1] & 1)
    {
        return "READ ONLY ROOT";
    }
    for (unsigned i = 0; i < RECORD; ++i)
    {
        if (r[i])
        {
            return "RECORD 3 IN USE";
        }
    }
    for (unsigned i = 0; i < BLOCK; ++i)
    {
        p->payload[i] = 'A' + i % 26;
        p->payload[BLOCK + i] = i ? 0 : '!';
    }
    r[0] = SCRIN_FILE;
    r[2] = sizeof name - 1;
    r[3] = 1;
    put(r + 8, LENGTH, 8);
    for (unsigned i = 0; i < sizeof name - 1; ++i)
    {
        r[0x20 + i] = name[i];
    }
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
 * stage() - Construct slot A from the allocation fixture's current B
 *
 * @p:           Preview with a live device reader and planned start block
 * @generation:  Validated current counter with room for a successor
 *
 * Copy B's bitmap alone. Block 19 belongs only to the retired A.
 * Stream the directory CRC so no 64 KiB table is placed on the stack.
 *
 * Return: Zero for a sealed preview or the first read or layout error.
 */
static const char *stage(struct preview *p, uint64_t generation)
{
    const char *error = p->read(p->context, LAST, p->header);
    if (!error)
    {
        error = p->read(p->context, LAST - 1, p->bitmap);
    }
    if (!error)
    {
        error = p->read(p->context, B_DIRECTORY, p->directory);
    }
    if (error)
    {
        return error;
    }
    error = add_file(p);
    if (error)
    {
        return error;
    }
    uint8_t chunk[BLOCK];
    uint32_t crc = UINT32_MAX;
    for (unsigned i = 2; i < SCRIN_RESERVED; ++i)
    {
        error = preview_read(p, i, chunk);
        if (error)
        {
            return error;
        }
        crc = scrin_crc_update(crc, chunk, BLOCK);
    }
    uint8_t *h = p->header;
    h[14] = 0;
    put(h + 0x40, generation + 1, 8);
    put(h + 0x60, 1, 8);
    put(h + 0x68, 2, 8);
    put(h + 0x70, ~scrin_crc_update(UINT32_MAX, p->bitmap, BLOCK), 4);
    put(h + 0x74, ~crc, 4);
    put(h + 0x78, 0, 4);
    put(h + 0x78, ~scrin_crc_update(UINT32_MAX, h, 512), 4);
    return 0;
}

/**
 * verify_preview() - Remount the staged generation and read its files
 *
 * @p:  Sealed view of A at 5 over B at 4
 * @v:  Reusable output index for the mount
 *
 * Return: Zero if both slots validate and all three files match.
 */
static const char *verify_preview(struct preview *p, struct scrin_volume *v)
{
    const char *error = scrin_mount(v, preview_read, p, SCRIN_BLOCKS);
    if (error)
    {
        return error;
    }
    if (v->warning || v->slot || v->generation != 5 ||
        scrin_lookup(v, 0, "Welcome.txt") != 1 ||
        scrin_lookup(v, 0, "Version.txt") != 2 ||
        scrin_lookup(v, 0, "Boundary.txt") != NEW_ID ||
        v->entries[NEW_ID].length != LENGTH)
    {
        return "INVALID SUCCESSOR";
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
    error = scrin_read_file(v, NEW_ID, preview_read, p, data, sizeof data);
    if (error)
    {
        return error;
    }
    for (unsigned i = 0; i < LENGTH; ++i)
    {
        if (data[i] != (i == BLOCK ? '!' : 'A' + i % 26))
        {
            return "SUCCESSOR CONTENT ERROR";
        }
    }
    return 0;
}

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
    struct scrin_plan plan;
    if (v->warning || v->slot != 1 || v->generation != 4 ||
        space->generation != v->generation ||
        scrin_lookup(v, 0, "Boundary.txt") >= 0 ||
        scrin_plan_file(space, LENGTH, &plan) != SCRIN_FITS ||
        plan.count != 1 || plan.runs[0].start != 21 || plan.runs[0].count != 2)
    {
        return "UNEXPECTED SUCCESSOR SOURCE";
    }
    struct preview p;
    p.read = read;
    p.context = context;
    p.start = plan.runs[0].start;
    const char *error = stage(&p, v->generation);
    if (!error)
    {
        error = verify_preview(&p, v);
    }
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
