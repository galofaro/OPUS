#include "scrin.h"
#ifdef OPUS_TEST_SCRIN_GUARD
#include "scrin_target.h"
#endif

/* SCRIN 1.0, 64 MiB profile. All on-disk locations are volume relative. */
enum
{
    RECORD_BYTES = 256,
    PER_BLOCK = SCRIN_BLOCK_BYTES / RECORD_BYTES,
    DIR_BLOCKS = SCRIN_RECORDS / PER_BLOCK,
    FIRST_DATA = SCRIN_RESERVED,
    END_DATA = SCRIN_BLOCKS - FIRST_DATA,
    HEADER_BYTES = 512
};

struct candidate
{
    uint8_t uuid[16];
    uint64_t generation;
    uint32_t bitmap_crc;
    uint32_t directory_crc;
    const char *error;
    int intact;
    int recognised;
    int unsupported;
};

/* Boot checks are serial. Reuse scratch storage across generations. */
static uint8_t block[SCRIN_BLOCK_BYTES];
static uint8_t ownership[SCRIN_BLOCK_BYTES];

/* Decode an unaligned little-endian field of up to eight bytes. */
static uint64_t get(const uint8_t *p, unsigned bytes)
{
    uint64_t value = 0;
    for (unsigned i = 0; i < bytes; i++)
    {
        value |= (uint64_t)p[i] << (8 * i);
    }
    return value;
}

/* Check a reserved region or a run of unused descriptors. */
static int zero(const uint8_t *p, unsigned size)
{
    for (unsigned i = 0; i < size; i++)
    {
        if (p[i])
        {
            return 0;
        }
    }
    return 1;
}

/* Carry the reflected CRC state between blocks. */
static uint32_t update(uint32_t crc, const uint8_t *p, unsigned bytes)
{
    for (unsigned i = 0; i < bytes; i++)
    {
        crc ^= p[i];
        for (unsigned j = 0; j < 8; j++)
        {
            crc = (crc >> 1) ^ ((crc & 1) ? 0xEDB88320u : 0);
        }
    }
    return crc;
}

#if defined(OPUS_TEST_SCRIN_SUCCESSOR) || defined(OPUS_TEST_SCRIN_PAYLOAD) || \
    defined(OPUS_VIGIL_DISK)
/**
 * scrin_crc_update() - Extend a diagnostic SCRIN checksum
 *
 * @crc:   Running CRC, initially UINT32_MAX
 * @data:  Input bytes in volume order
 * @size:  Number of bytes to include
 *
 * Return: Running CRC to complement once after the final span.
 */
uint32_t scrin_crc_update(uint32_t crc, const uint8_t *data, unsigned size)
{
    return update(crc, data, size);
}
#endif

/* Include four zero bytes in place of the object's own CRC field. */
static int sealed(const uint8_t *p, unsigned length, unsigned offset)
{
    static const uint8_t zeros[4] = {0};
    uint32_t crc = update(UINT32_MAX, p, offset);
    crc = update(crc, zeros, 4);
    crc = update(crc, p + offset + 4, length - offset - 4);
    return ~crc == get(p + offset, 4);
}

/* Require a terminated ASCII label with zero padding. */
static int valid_label(const uint8_t *p)
{
    unsigned i = 0;
    while (i < 32 && p[i] && p[i] < 128)
    {
        i++;
    }
    return i < 32 && zero(p + i, 32 - i);
}

/* Inspect only the externally located header. Never follow a disk pointer. */
static const char *header(struct candidate *c, unsigned slot)
{
    const uint8_t *p = block;
    c->intact = 0;
    c->unsupported = 0;
    c->recognised = get(p, 8) == UINT64_C(0x0053464E49524353);
    if (!c->recognised || !sealed(p, HEADER_BYTES, 0x78))
    {
        return "HEADER DAMAGED";
    }
    if (get(p + 8, 4) != 1 || get(p + 12, 2) != HEADER_BYTES ||
        get(p + 0x48, 8) != SCRIN_BLOCKS || get(p + 0x50, 4) != 512 ||
        get(p + 0x54, 4) != SCRIN_BLOCK_BYTES ||
        get(p + 0x58, 4) != SCRIN_RECORDS || get(p + 0x5C, 4))
    {
        c->unsupported = 1;
        return "UNSUPPORTED VOLUME";
    }
    if (zero(p + 16, 16) || !valid_label(p + 32) || p[15] ||
        !zero(p + 0x7C, SCRIN_BLOCK_BYTES - 0x7C))
    {
        return "INVALID HEADER";
    }
    c->intact = 1;
    c->generation = get(p + 0x40, 8);
    for (unsigned i = 0; i < 16; i++)
    {
        c->uuid[i] = p[16 + i];
    }
    if (p[14] != slot || !c->generation ||
        (c->generation & 1) != 1 - slot ||
        get(p + 0x60, 8) != (slot ? SCRIN_BLOCKS - 2 : 1) ||
        get(p + 0x68, 8) != (slot ? END_DATA : 2))
    {
        return "INVALID SLOT OR LAYOUT";
    }
    c->bitmap_crc = get(p + 0x70, 4);
    c->directory_crc = get(p + 0x74, 4);
    return 0;
}

/* Fold only lower-case ASCII letters. */
static unsigned fold(unsigned c)
{
    return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c;
}

/* Compare two terminated names without changing their stored spellings. */
static int same_name(const char *a, const char *b)
{
    while (*a && fold(*a) == fold(*b))
    {
        ++a;
        ++b;
    }
    return *a == *b;
}

/* Check the permitted set for one name component. */
int scrin_valid_name(const uint8_t *p, unsigned n)
{
    if (!n || n > 63 || p[0] == ' ' || p[n - 1] == ' ' || p[n - 1] == '.')
    {
        return 0;
    }
    for (unsigned i = 0; i < n; i++)
    {
        unsigned c = fold(p[i]);
        if (!(c >= 'A' && c <= 'Z') && !(c >= '0' && c <= '9') &&
            c != ' ' && c != '.' && c != '-' && c != '_' && c != 39 &&
            c != '(' && c != ')' && c != ',')
        {
            return 0;
        }
    }
    return 1;
}

/* Clear each claimed bit exactly once. Reject overlapping or missing runs. */
static int claim(uint64_t start, uint32_t count)
{
    if (start < FIRST_DATA || start >= END_DATA || !count ||
        count > END_DATA - start)
    {
        return 0;
    }
    for (unsigned i = start; i < start + count; i++)
    {
        unsigned mask = 1u << (i % 8);
        if (!(ownership[i / 8] & mask))
        {
            return 0;
        }
        ownership[i / 8] &= ~mask;
    }
    return 1;
}

/* Check extent bounds before subtracting or narrowing a disk address. */
static const char *extents(const uint8_t *p, uint64_t length)
{
    unsigned n = p[3];
    if (n > 8 || !zero(p + 0x60 + 12 * n, 96 - 12 * n) ||
        (p[0] == SCRIN_DIRECTORY && length) || (!length && get(p + 0xC0, 4)))
    {
        return "INVALID PAYLOAD";
    }
    unsigned blocks = 0;
    for (unsigned i = 0; i < n; i++)
    {
        const uint8_t *run = p + 0x60 + 12 * i;
        uint32_t count = get(run + 8, 4);
        if (!claim(get(run, 8), count))
        {
            return "INVALID EXTENT OR OWNERSHIP";
        }
        blocks += count;
    }
    uint64_t needed = length / SCRIN_BLOCK_BYTES +
                      (length % SCRIN_BLOCK_BYTES != 0);
    return blocks == needed ? 0 : "INVALID FILE LENGTH";
}

/* Validate one record and retain only the fields needed for navigation. */
static const char *record(struct scrin_entry *entry, unsigned id,
                          const uint8_t *p)
{
    entry->type = p[0];
    entry->read_only = p[1];
    if (!id && (p[0] != SCRIN_DIRECTORY || p[2] || get(p + 4, 4)))
    {
        return "INVALID ROOT";
    }
    if (!p[0])
    {
        return zero(p, RECORD_BYTES) ? 0 : "DIRTY UNUSED RECORD";
    }
    if (!sealed(p, RECORD_BYTES, 0xC4))
    {
        return "RECORD CRC";
    }
    if (p[0] > SCRIN_DIRECTORY || p[1] > 1 || !zero(p + 0xC8, 56) ||
        get(p + 4, 4) >= SCRIN_RECORDS)
    {
        return "INVALID RECORD";
    }
    if ((id && !scrin_valid_name(p + 32, p[2])) ||
        !zero(p + 32 + p[2], 64 - p[2]))
    {
        return "INVALID NAME";
    }
    entry->parent = p[4];
    entry->length = get(p + 8, 8);
    entry->record_crc = get(p + 0xC4, 4);
    for (unsigned i = 0; i <= p[2]; i++)
    {
        entry->name[i] = p[32 + i];
    }
    return extents(p, entry->length);
}

/* Bound the walk even for cycles. Count the drive prefix and separators. */
static int valid_path(const struct scrin_entry *entries, unsigned id)
{
    unsigned depth = 0;
    unsigned length = 3;
    while (id)
    {
        const struct scrin_entry *e = entries + id;
        depth += e->type == SCRIN_DIRECTORY;
        if (depth > 8 || entries[e->parent].type != SCRIN_DIRECTORY)
        {
            return 0;
        }
        for (unsigned i = 0; e->name[i]; i++)
        {
            length++;
        }
        id = e->parent;
        length += id != 0;
    }
    return length <= 255;
}

/* A single namespace covers both files and directories under each parent. */
static const char *tree(const struct scrin_entry *entries)
{
    for (unsigned i = 1; i < SCRIN_RECORDS; i++)
    {
        const struct scrin_entry *e = entries + i;
        if (!e->type)
        {
            continue;
        }
        if (!valid_path(entries, i))
        {
            return "INVALID PARENT OR PATH";
        }
        for (unsigned j = 1; j < i; j++)
        {
            if (entries[j].type && e->parent == entries[j].parent &&
                same_name(e->name, entries[j].name))
            {
                return "DUPLICATE NAME";
            }
        }
    }
    return 0;
}

/* All data claims must be consumed. Reserved and padding bits stay set. */
static int valid_bitmap(void)
{
    for (unsigned i = 0; i < sizeof ownership * 8; i++)
    {
        unsigned expected = i < FIRST_DATA || i >= END_DATA;
        if (((ownership[i / 8] >> (i % 8)) & 1u) != expected)
        {
            return 0;
        }
    }
    return 1;
}

/* Keep transport errors separate from a damaged metadata generation. */
static const char *generation(struct scrin_volume *v, struct candidate *c,
                              unsigned slot, scrin_reader read, void *context,
                              struct scrin_space *space)
{
    const char *io = read(context, slot ? SCRIN_BLOCKS - 2 : 1, ownership);
    if (io)
    {
        return io;
    }
    if (~update(UINT32_MAX, ownership, sizeof ownership) != c->bitmap_crc)
    {
        c->error = "BITMAP CRC";
        return 0;
    }
    /* claim() consumes ownership as it verifies the directory. */
    if (space)
    {
        for (unsigned i = 0; i < sizeof space->used[slot]; ++i)
        {
            space->used[slot][i] = ownership[i];
        }
    }
    unsigned start = slot ? END_DATA : 2;
    uint32_t crc = UINT32_MAX;
    for (unsigned i = 0; i < DIR_BLOCKS; i++)
    {
        io = read(context, start + i, block);
        if (io)
        {
            return io;
        }
        crc = update(crc, block, sizeof block);
        for (unsigned j = 0; j < PER_BLOCK && !c->error; j++)
        {
            unsigned id = i * PER_BLOCK + j;
            c->error = record(v->entries + id, id, block + j * RECORD_BYTES);
        }
    }
    if (~crc != c->directory_crc)
    {
        c->error = "DIRECTORY CRC";
    }
    if (!c->error && !valid_bitmap())
    {
        c->error = "BITMAP DISAGREEMENT";
    }
    if (!c->error)
    {
        c->error = tree(v->entries);
    }
    return 0;
}

/* Check intact identities before offering single-generation recovery. */
static const char *compare_headers(const struct candidate *a,
                                   const struct candidate *b)
{
    if (a->unsupported || b->unsupported)
    {
        return "UNSUPPORTED VOLUME";
    }
    if (!a->recognised && !b->recognised)
    {
        return "UNKNOWN FILESYSTEM";
    }
    if (!a->intact || !b->intact)
    {
        return 0;
    }
    for (unsigned i = 0; i < 16; i++)
    {
        if (a->uuid[i] != b->uuid[i])
        {
            return "CONFLICTING UUIDS";
        }
    }
    uint64_t x = a->generation, y = b->generation;
    if (a->error || b->error || (x > y ? x - y : y - x) != 1)
    {
        return "CONFLICTING GENERATIONS";
    }
    return 0;
}

/* Read-only callers need no retained bitmaps. */
const char *scrin_mount(struct scrin_volume *v, scrin_reader read,
                        void *context, uint64_t blocks)
{
    return scrin_mount_space(v, read, context, blocks, 0);
}

/**
 * scrin_mount_space() - Validate metadata and retain the newest index
 *
 * @v:        Output volume, usable only after success
 * @read:     Read one volume-relative block
 * @context:  Reader state valid throughout the mount
 * @blocks:   Independently measured capacity in 4 KiB blocks
 * @space:    Optional output bitmap pair for allocation planning
 *
 * Ordinary diagnostics can recover with one generation. The dedicated
 * preflight also requires a matching fixture UUID and room to advance.
 *
 * Return: Zero on success or an error string with no usable generation.
 */
const char *scrin_mount_space(struct scrin_volume *v, scrin_reader read,
                              void *context, uint64_t blocks,
                              struct scrin_space *space)
{
    struct candidate slots[2];
    if (space)
    {
        space->generation = 0;
    }
    v->generation = 0;
    v->file_error = 0;
    if (blocks != SCRIN_BLOCKS)
    {
        return "UNSUPPORTED GEOMETRY";
    }
    for (unsigned i = 0; i < 2; i++)
    {
        const char *io = read(context, i ? blocks - 1 : 0, block);
        if (io)
        {
            return io;
        }
        slots[i].error = header(&slots[i], i);
    }
    const char *error = compare_headers(slots, slots + 1);
    if (error)
    {
        return error;
    }
    unsigned newest = slots[0].error || (!slots[1].error &&
                       slots[1].generation > slots[0].generation);
    unsigned older = 1 - newest;
    for (unsigned i = 0; i < 2; i++)
    {
        unsigned slot = i ? newest : older;
        if (!slots[slot].error)
        {
            error = generation(v, slots + slot, slot, read, context, space);
            if (error)
            {
                return error;
            }
        }
    }
    if (slots[newest].error)
    {
        if (slots[older].error)
        {
            return slots[newest].error;
        }
        /* A rejected newer table may have overwritten the scratch index. */
        error = generation(v, slots + older, older, read, context, space);
        if (error || slots[older].error)
        {
            return error ? error : slots[older].error;
        }
        newest = older;
    }
#ifdef OPUS_TEST_SCRIN_GUARD
    /* Only a read-only remount may recover without a bitmap pair.
     * Preflight and publication always request both maps. */
#if defined(OPUS_TEST_SCRIN_FAULT) || defined(OPUS_VIGIL_DISK)
    int require_pair = space != NULL;
#else
    int require_pair = 1;
#endif
    if (require_pair && (slots[0].error || slots[1].error))
    {
        return "TWO VALID GENERATIONS REQUIRED";
    }
    /* compare_headers already checked the two volume identities agree. */
    for (unsigned i = 0; i < sizeof scrin_rw_uuid; ++i)
    {
        if (slots[newest].uuid[i] != scrin_rw_uuid[i])
        {
            return "WRONG SCRIN VOLUME UUID";
        }
    }
#ifndef OPUS_VIGIL_DISK
    if (slots[newest].generation == UINT64_MAX)
    {
        return "GENERATION LIMIT";
    }
#endif
#endif
    v->slot = newest;
    v->warning = slots[1 - newest].error;
    v->generation = slots[newest].generation;
    if (space && !v->warning)
    {
        space->generation = v->generation;
    }
    return 0;
}

/* Only expose entries after the entire generation has passed validation. */
int scrin_lookup(const struct scrin_volume *v, unsigned parent,
                 const char *name)
{
    if (v->generation)
    {
        for (unsigned i = 1; i < SCRIN_RECORDS; i++)
        {
            const struct scrin_entry *e = v->entries + i;
            if (e->type && e->parent == parent && same_name(name, e->name))
            {
                return i;
            }
        }
    }
    return -1;
}

/* Verify without retaining a copy of the contents. */
const char *scrin_verify_file(const struct scrin_volume *v, unsigned id,
                              scrin_reader read, void *context)
{
    return scrin_read_file(v, id, read, context, 0, 0);
}

/* Copy only the live bytes of a block to the caller's scratch buffer. */
static void copy_bytes(uint8_t *dest, unsigned bytes)
{
    for (unsigned i = 0; i < bytes; i++)
    {
        dest[i] = block[i];
    }
}

/* Exclude allocation padding from both the output and the checksum. */
const char *scrin_read_file(const struct scrin_volume *v, unsigned id,
                            scrin_reader read, void *context,
                            uint8_t *buffer, size_t capacity)
{
    if (!v->generation || id >= SCRIN_RECORDS ||
        v->entries[id].type != SCRIN_FILE)
    {
        return "NOT A FILE";
    }
    if ((!buffer && capacity) || (buffer && v->entries[id].length > capacity))
    {
        return "INVALID FILE BUFFER";
    }
    unsigned start = v->slot ? END_DATA : 2;
    const char *io = read(context, start + id / PER_BLOCK, block);
    if (io)
    {
        return io;
    }
    uint8_t p[RECORD_BYTES];
    for (unsigned i = 0; i < sizeof p; i++)
    {
        p[i] = block[id % PER_BLOCK * RECORD_BYTES + i];
    }
    if (!sealed(p, sizeof p, 0xC4) ||
        get(p + 0xC4, 4) != v->entries[id].record_crc || p[3] > 8)
    {
        return "RECORD CHANGED";
    }
    uint64_t remaining = v->entries[id].length;
    uint32_t crc = UINT32_MAX;
    for (unsigned i = 0; i < p[3]; i++)
    {
        const uint8_t *run = p + 0x60 + 12 * i;
        uint64_t first = get(run, 8);
        unsigned count = get(run + 8, 4);
        if (first < FIRST_DATA || first >= END_DATA || count > END_DATA - first)
        {
            return "INVALID EXTENT";
        }
        for (unsigned j = 0; j < count; j++)
        {
            io = read(context, first + j, block);
            if (io)
            {
                return io;
            }
            unsigned n = remaining < sizeof block ? remaining : sizeof block;
            crc = update(crc, block, n);
            if (buffer)
            {
                copy_bytes(buffer, n);
                buffer += n;
            }
            remaining -= n;
        }
    }
    return remaining || ~crc != get(p + 0xC0, 4) ? "CONTENT CRC ERROR" : 0;
}
