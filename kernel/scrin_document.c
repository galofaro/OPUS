#include "scrin_document.h"

enum
{
    BLOCK = SCRIN_BLOCK_BYTES,
    LAST = SCRIN_BLOCKS - 1,
    TABLE_B = SCRIN_BLOCKS - SCRIN_RESERVED,
    RECORD = 256,
    PER_BLOCK = BLOCK / RECORD
};

/* Single synchronous operation. No buffers or mappings escape the visit. */
static struct scrin_space space;
static uint8_t page[BLOCK];
static uint8_t check[BLOCK];
static uint8_t bitmap[BLOCK];
static uint8_t header[BLOCK];
static int uncertain;

/**
 * put() - Store a little-endian field
 *
 * @p:     Destination
 * @value: Field value
 * @n:     Width in bytes
 */
static void put(uint8_t *p, uint64_t value, unsigned n)
{
    for (unsigned i = 0; i < n; ++i)
    {
        p[i] = value >> (8 * i);
    }
}

/**
 * get32() - Read a little-endian field
 *
 * @p: Four source bytes
 *
 * Return: Decoded value.
 */
static uint32_t get32(const uint8_t *p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

/**
 * checksum() - Seal an independent byte range
 *
 * @p: Input
 * @n: Exact byte count
 *
 * Return: Final CRC.
 */
static uint32_t checksum(const uint8_t *p, unsigned n)
{
    return ~scrin_crc_update(UINT32_MAX, p, n);
}

/**
 * store() - Flush a write and verify the complete block
 *
 * @d:     Guarded device
 * @index: Volume block
 * @data:  Expected block including padding
 *
 * Return: Zero or first failure.
 */
static const char *store(struct scrin_device *d, unsigned index,
                         const uint8_t *data)
{
    const char *error = d->write(d->context, index, data);
    if (!error)
    {
        error = d->read(d->context, index, check);
    }
    if (error)
    {
        return error;
    }
    for (unsigned i = 0; i < BLOCK; ++i)
    {
        if (check[i] != data[i])
        {
            return "WRITE VERIFY FAILED";
        }
    }
    return 0;
}

/**
 * replace() - Update one record and its ownership in the successor
 *
 * @p:       Current file or unused record
 * @file:    Replacement bytes and canonical name
 * @payload: Reserved block or zero for empty files
 */
static void replace(uint8_t *p, const struct scrin_document *file,
                    unsigned payload)
{
    if (p[3])
    {
        unsigned old = get32(p + 0x60);
        bitmap[old / 8] &= ~(1u << (old % 8));
    }
    p[0] = SCRIN_FILE;
    p[3] = payload != 0;
    put(p + 8, file->length, 8);
    put(p + 24, 0, 8);
    unsigned n = 0;
    while (file->name[n])
    {
        p[32 + n] = file->name[n];
        ++n;
    }
    p[2] = n;
    put(p + 0x60, payload, 8);
    put(p + 0x68, payload != 0, 4);
    if (payload)
    {
        bitmap[payload / 8] |= 1u << (payload % 8);
    }
    put(p + 0xc0, checksum(file->bytes, file->length), 4);
    put(p + 0xc4, 0, 4);
    put(p + 0xc4, checksum(p, RECORD), 4);
}

/**
 * copy_table() - Stream the current directory into the inactive slot
 *
 * @d:    Guarded device
 * @file: Replacement or null for an unchanged checkpoint
 * @id:   Record index
 *
 * Return: Zero or first failure.
 */
static const char *copy_table(struct scrin_device *d,
                              const struct scrin_document *file, unsigned id)
{
    unsigned src = d->inactive ? 2 : TABLE_B;
    unsigned dst = d->inactive ? TABLE_B : 2;
    uint32_t before = UINT32_MAX;
    uint32_t after = UINT32_MAX;
    for (unsigned i = 0; i < SCRIN_RECORDS / PER_BLOCK; ++i)
    {
        const char *error = d->read(d->context, src + i, page);
        if (error)
        {
            return error;
        }
        before = scrin_crc_update(before, page, BLOCK);
        if (file && i == id / PER_BLOCK)
        {
            uint8_t *p = page + (id % PER_BLOCK) * RECORD;
            if (p[3] > 1 || (p[3] && get32(p + 0x60) >= TABLE_B) ||
                get32(p + 0xc4) != file->record_crc)
            {
                return "RECORD CHANGED";
            }
            replace(p, file, d->payload);
        }
        after = scrin_crc_update(after, page, BLOCK);
        error = store(d, dst + i, page);
        if (error)
        {
            return error;
        }
    }
    if (~before != get32(header + 0x74))
    {
        return "DIRECTORY CHANGED";
    }
    put(header + 0x74, ~after, 4);
    return 0;
}

/**
 * publish() - Commit one generation with its header last
 *
 * @v:    Mounted volume, refreshed on success
 * @d:    Guarded device
 * @file: Replacement or null for checkpoint
 * @id:   Record index
 *
 * Return: Zero or first failure.
 */
static const char *publish(struct scrin_volume *v, struct scrin_device *d,
                           const struct scrin_document *file, unsigned id)
{
    unsigned slot = 1 - v->slot;
    unsigned target = slot ? LAST : 0;
    unsigned map = slot ? LAST - 1 : 1;
    uint64_t next = v->generation + 1;
    d->inactive = slot;
    const char *error = d->read(d->context, slot ? 0 : LAST, header);
    if (error)
    {
        return error;
    }
    uint32_t crc = get32(header + 0x78);
    put(header + 0x78, 0, 4);
    if (checksum(header, 512) != crc)
    {
        return "HEADER CHANGED";
    }
    error = d->read(d->context, slot ? 1 : LAST - 1, bitmap);
    if (error || checksum(bitmap, BLOCK) != get32(header + 0x70))
    {
        return error ? error : "BITMAP CHANGED";
    }
    if (d->payload)
    {
        for (unsigned i = 0; i < BLOCK; ++i)
        {
            page[i] = i < file->length ? file->bytes[i] : 0;
        }
        error = store(d, d->payload, page);
        if (error)
        {
            return error;
        }
    }
    static const uint8_t blank[BLOCK];
    error = store(d, target, blank);
    if (!error)
    {
        error = copy_table(d, file, id);
    }
    if (!error)
    {
        error = store(d, map, bitmap);
    }
    if (error)
    {
        return error;
    }
    header[14] = slot;
    put(header + 0x40, next, 8);
    put(header + 0x60, map, 8);
    put(header + 0x68, slot ? TABLE_B : 2, 8);
    put(header + 0x70, checksum(bitmap, BLOCK), 4);
    put(header + 0x78, checksum(header, 512), 4);
    d->publishing = 1;
    error = store(d, target, header);
    if (!error)
    {
        error = scrin_mount_space(v, d->read, d->context, SCRIN_BLOCKS,
                                  &space);
    }
    if (error || v->generation != next || v->slot != slot)
    {
        return "SAVE STATUS UNCERTAIN";
    }
    return 0;
}

/**
 * save_file() - Reserve one whole replacement outside both generations
 *
 * @v:    Mounted volume
 * @d:    Guarded device
 * @file: Open document
 * @id:   Existing index or -1
 *
 * Return: Zero after exact readback or a failure.
 */
static const char *save_file(struct scrin_volume *v, struct scrin_device *d,
                             struct scrin_document *file, int id)
{
    if (!file->exists && id >= 0)
    {
        return "FILE EXISTS";
    }
    if (file->exists && (id < 0 || v->entries[id].type != SCRIN_FILE ||
        v->entries[id].record_crc != file->record_crc))
    {
        return "FILE CHANGED";
    }
    if (id < 0)
    {
        if (v->entries[0].read_only)
        {
            return "READ ONLY";
        }
        for (id = 1; id < SCRIN_RECORDS && v->entries[id].type; ++id)
        {
            /* Find the first unused record. */
        }
        if (id == SCRIN_RECORDS)
        {
            return "DIRECTORY FULL";
        }
    }
    else
    {
        if (v->entries[id].read_only || v->entries[id].length > BLOCK)
        {
            return "READ ONLY";
        }
        const char *error = scrin_verify_file(v, id, d->read, d->context);
        if (error)
        {
            return error;
        }
    }
    struct scrin_plan plan;
    enum scrin_result result = scrin_plan_file(&space, file->length, &plan);
    if (result == SCRIN_CHECKPOINT_NEEDED)
    {
        const char *error = publish(v, d, 0, 0);
        if (error)
        {
            return error;
        }
        d->publishing = 0;
        result = scrin_plan_file(&space, file->length, &plan);
    }
    if (result != SCRIN_FITS)
    {
        if (result == SCRIN_GENERATION_LIMIT)
        {
            return "GENERATION LIMIT";
        }
        return result == SCRIN_FULL ? "DISK FULL" : "NO SAFE ALLOCATION";
    }
    d->payload = plan.count ? plan.runs[0].start : 0;
    const char *error = publish(v, d, file, id);
    if (error)
    {
        return error;
    }
    if (scrin_lookup(v, 0, file->name) != id ||
        v->entries[id].length != file->length ||
        scrin_read_file(v, id, d->read, d->context, check, BLOCK))
    {
        return "SAVE STATUS UNCERTAIN";
    }
    for (unsigned i = 0; i < file->length; ++i)
    {
        if (check[i] != file->bytes[i])
        {
            return "SAVE STATUS UNCERTAIN";
        }
    }
    file->exists = 1;
    file->record_crc = v->entries[id].record_crc;
    return 0;
}

/**
 * scrin_document_io() - Mount for one synchronous open or save
 *
 * @v:    Scratch volume index
 * @d:    Fresh device visit
 * @file: Root name and caller-owned block buffer
 * @save: Nonzero for publication
 *
 * Return: Zero on success or a message.
 */
const char *scrin_document_io(struct scrin_volume *v, struct scrin_device *d,
                              struct scrin_document *file, int save)
{
    unsigned n = 0;
    while (n < sizeof file->name && file->name[n])
    {
        ++n;
    }
    if (!scrin_valid_name((const uint8_t *)file->name, n))
    {
        return "INVALID NAME";
    }
    d->payload = 0;
    d->publishing = 0;
    if (save && (uncertain || file->length > BLOCK))
    {
        return uncertain ? "SAVE STATUS UNCERTAIN" : "FILE TOO LARGE";
    }
    const char *error = scrin_mount_space(v, d->read, d->context,
                                          SCRIN_BLOCKS, save ? &space : 0);
    if (error)
    {
        return error;
    }
    int id = scrin_lookup(v, 0, file->name);
    if (save)
    {
        error = save_file(v, d, file, id);
        if (error && d->publishing)
        {
            uncertain = 1;
            return "SAVE STATUS UNCERTAIN";
        }
        return error;
    }
    file->warning = v->warning ? "RECOVERY - READ ONLY" : 0;
    file->exists = id >= 0;
    file->record_crc = 0;
    file->length = 0;
    if (id < 0)
    {
        return 0;
    }
    const struct scrin_entry *entry = v->entries + id;
    if (entry->length > BLOCK)
    {
        return "FILE TOO LARGE";
    }
    error = scrin_read_file(v, id, d->read, d->context, file->bytes, BLOCK);
    if (error)
    {
        return error;
    }
    if (entry->read_only)
    {
        file->warning = "READ ONLY";
    }
    file->length = entry->length;
    file->record_crc = entry->record_crc;
    for (unsigned i = 0; i < sizeof file->name; ++i)
    {
        file->name[i] = entry->name[i];
    }
    return 0;
}
