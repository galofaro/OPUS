/*
* SCRIN 1.0
* Filesystem preparation and inspection utility
*/

#include <stdio.h>
#include <stdint.h>
#include <inttypes.h>
#include <stdbool.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include "../kernel/scrin_target.h"

enum
{
    SECTOR_BYTES = 512,
    BLOCK_BYTES = 4096,
    VOLUME_BYTES = 64 * 1024 * 1024,
    SECTOR_COUNT = VOLUME_BYTES / SECTOR_BYTES,
    BLOCK_COUNT = VOLUME_BYTES / BLOCK_BYTES,
    SECTORS_PER_BLOCK = BLOCK_BYTES / SECTOR_BYTES,

    RECORD_BYTES = 256,
    RECORD_COUNT = 256,
    RECORDS_PER_BLOCK = BLOCK_BYTES / RECORD_BYTES,
    DIRECTORY_BLOCKS = RECORD_COUNT / RECORDS_PER_BLOCK
                     + (RECORD_COUNT % RECORDS_PER_BLOCK != 0),
    DIRECTORY_BYTES = DIRECTORY_BLOCKS * BLOCK_BYTES,

    RECORD_UNUSED = 0,
    RECORD_FILE = 1,
    RECORD_DIRECTORY = 2,

    RECORD_TYPE_OFFSET = 0x00,
    RECORD_NAME_LENGTH_OFFSET = 0x02,
    RECORD_EXTENT_COUNT_OFFSET = 0x03,
    RECORD_LENGTH_OFFSET = 0x08,
    RECORD_NAME_OFFSET = 0x20,
    RECORD_EXTENTS_OFFSET = 0x60,
    RECORD_CONTENT_CRC_OFFSET = 0xC0,
    RECORD_CRC_OFFSET = 0xC4,

    BITMAP_BITS_PER_BLOCK = BLOCK_BYTES * 8,
    BITMAP_BLOCKS = BLOCK_COUNT / BITMAP_BITS_PER_BLOCK
                  + (BLOCK_COUNT % BITMAP_BITS_PER_BLOCK != 0),
    BITMAP_BYTES = BITMAP_BLOCKS * BLOCK_BYTES,
    GENERATION_BLOCKS = 1 + BITMAP_BLOCKS + DIRECTORY_BLOCKS,
    WELCOME_BLOCK = GENERATION_BLOCKS,
    BOUNDARY_BLOCK = WELCOME_BLOCK + 1,
    BOUNDARY_BYTES = BLOCK_BYTES + 1,
    SAVED_BOUNDARY = WELCOME_BLOCK + 3,
    FILLER_START = SAVED_BOUNDARY + 2,
    FILLER_BLOCKS = BLOCK_COUNT - GENERATION_BLOCKS - FILLER_START
};

_Static_assert(BLOCK_COUNT > 2 * GENERATION_BLOCKS, "No SCRIN data blocks");

static const char image_path[] = "build/storage/scrin.img";
static const uint8_t welcome[] = "Ora et Labora\n";

/* Store a 16-bit integer in two bytes, least significant byte first. */
static void write_le16(uint8_t *dest, uint16_t value)
{
    dest[0] = (uint8_t)value;
    dest[1] = (uint8_t)(value >> 8);
}

/* Store a 32-bit integer in four little-endian bytes. */
static void write_le32(uint8_t *dest, uint32_t value)
{
    dest[0] = (uint8_t)value;
    dest[1] = (uint8_t)(value >> 8);
    dest[2] = (uint8_t)(value >> 16);
    dest[3] = (uint8_t)(value >> 24);
}

/* Store the low 32 bits first, followed by the high 32 bits. */
static void write_le64(uint8_t *dest, uint64_t value)
{
    write_le32(dest, (uint32_t)value);
    write_le32(dest + 4, (uint32_t)(value >> 32));
}

/* Check byte order and the untouched bytes around each field. */
static int encoding_self_test(void)
{
    static const uint8_t expected[] =
    {
        0xA5, 0x34, 0x12,
        0xA5, 0x48, 0x6C, 0x50, 0x41,
        0xA5, 0xEF, 0xCD, 0xAB, 0x89, 0x67, 0x45, 0x23, 0x01,
        0xA5
    };
    uint8_t buffer[sizeof expected];

    memset(buffer, 0xA5, sizeof buffer);
    write_le16(buffer + 1, 0x1234u);
    write_le32(buffer + 4, 0x41506C48u);
    write_le64(buffer + 9, UINT64_C(0x0123456789ABCDEF));

    for (size_t i = 0; i < sizeof buffer; i++)
    {
        if (buffer[i] != expected[i])
        {
            fprintf(stderr, "Byte %zu: got %02X, expected %02X\n",
                    i, (unsigned)buffer[i], (unsigned)expected[i]);
            return 1;
        }
    }

    puts("Little-endian 16/32/64: OK");
    return 0;
}

/* Update the running CRC-32 with one byte. */
static uint32_t crc32_byte(uint32_t crc, uint8_t byte)
{
    crc ^= byte;

    for (unsigned i = 0; i < 8; i++)
    {
        uint32_t low = crc & 1u;

        crc >>= 1;

        if (low)
        {
            crc ^= 0xEDB88320u;
        }
    }

    return crc;
}

/* Update the running CRC-32 with a sequence of bytes. */
static uint32_t crc32_update(uint32_t crc, const uint8_t *data, size_t length)
{
    for (size_t i = 0; i < length; i++)
    {
        crc = crc32_byte(crc, data[i]);
    }

    return crc;
}

/* Calculate the CRC-32 of a complete sequence of bytes. */
static uint32_t crc32(const uint8_t *data, size_t length)
{
    uint32_t crc = crc32_update(0xFFFFFFFFu, data, length);

    return crc ^ 0xFFFFFFFFu;
}

/* Report one checksum and return the number of failures. */
static int check_crc32(const char *name, uint32_t actual, uint32_t expected)
{
    if (actual != expected)
    {
        fprintf(stderr, "%s: got %08" PRIX32 ", expected %08" PRIX32 "\n",
                name, actual, expected);
        return 1;
    }

    printf("%s: %08" PRIX32 "\n", name, actual);
    return 0;
}

/* Check SCRIN sections 9 and 14, including a split input. */
static int crc32_self_test(void)
{
    static const uint8_t digits[] = "123456789";
    int failures = 0;

    failures += check_crc32("Empty", crc32(NULL, 0), 0x00000000u);
    failures += check_crc32("123456789", crc32(digits, sizeof digits - 1),
                            0xCBF43926u);
    failures += check_crc32("Welcome.txt", crc32(welcome, sizeof welcome - 1),
                            0x41506C48u);

    /* Carry the state from "1234" into "56789" before finalising. */
    uint32_t crc = crc32_update(0xFFFFFFFFu, digits, 4);
    crc = crc32_update(crc, digits + 4, sizeof digits - 1 - 4);
    failures += check_crc32("Split input", crc ^ 0xFFFFFFFFu, 0xCBF43926u);

    return failures != 0;
}

/* Build the reference root in the caller's 256-byte directory slot. */
static void create_root_record(uint8_t *record)
{
    memset(record, 0, RECORD_BYTES);
    record[RECORD_TYPE_OFFSET] = RECORD_DIRECTORY;

    /* The record's own CRC field is still zero during calculation. */
    uint32_t crc = crc32(record, RECORD_BYTES);
    write_le32(record + RECORD_CRC_OFFSET, crc);
}

/* Encode a root file with zero or one contiguous run of data blocks. */
static void create_file_record(uint8_t *record, const char *name,
                               unsigned start, size_t length, uint32_t crc)
{
    /* Parent ID zero selects root. Timestamps and padding stay zero. */
    memset(record, 0, RECORD_BYTES);
    record[RECORD_TYPE_OFFSET] = RECORD_FILE;
    record[RECORD_NAME_LENGTH_OFFSET] = strlen(name);
    write_le64(record + RECORD_LENGTH_OFFSET, length);
    memcpy(record + RECORD_NAME_OFFSET, name, strlen(name));
    if (length)
    {
        uint8_t *extent = record + RECORD_EXTENTS_OFFSET;
        record[RECORD_EXTENT_COUNT_OFFSET] = 1;
        write_le64(extent, start);
        write_le32(extent + 8, 1 + (length - 1) / BLOCK_BYTES);
    }
    write_le32(record + RECORD_CONTENT_CRC_OFFSET, crc);
    write_le32(record + RECORD_CRC_OFFSET, crc32(record, RECORD_BYTES));
}

/* Build the reference Welcome.txt record for slot one under root. */
static void create_welcome_record(uint8_t *record)
{
    const size_t length = sizeof welcome - 1;
    create_file_record(record, "Welcome.txt", WELCOME_BLOCK, length,
                       crc32(welcome, length));
}

/* Build one block by its index within either reference directory. */
static void create_directory_block(uint8_t *block, size_t index, bool prepared)
{
    memset(block, 0, BLOCK_BYTES);
    if (index != 0)
    {
        return;
    }

    create_root_record(block);
    if (prepared)
    {
        create_welcome_record(block + RECORD_BYTES);
    }
}

/* Compare a constructed record with section 14 and check both boundaries. */
static int check_record(const char *name, void (*create)(uint8_t *),
                        const uint8_t *expected)
{
    uint8_t buffer[RECORD_BYTES + 2];
    uint8_t *record = buffer + 1;

    memset(buffer, 0xA5, sizeof buffer);
    create(record);

    if (buffer[0] != 0xA5 || buffer[sizeof buffer - 1] != 0xA5)
    {
        fprintf(stderr, "%s record exceeded its slot\n", name);
        return 1;
    }

    for (size_t i = 0; i < RECORD_BYTES; i++)
    {
        if (record[i] != expected[i])
        {
            fprintf(stderr, "%s offset 0x%02zX: got %02X, expected %02X\n",
                    name, i, (unsigned)record[i], (unsigned)expected[i]);
            return 1;
        }
    }

    printf("%s record: OK\n", name);
    return 0;
}

/* Check every slot and carry one CRC across the entire directory. */
static int check_directory(const uint8_t *root, const uint8_t *file)
{
    static const uint8_t unused[RECORD_BYTES] = {0};
    const bool prepared = file != NULL;
    const char *name = prepared ? "Prepared directory" : "Empty directory";
    uint8_t block[BLOCK_BYTES];
    uint32_t crc = 0xFFFFFFFFu;

    for (size_t slot = 0; slot < RECORD_COUNT; slot++)
    {
        size_t position = slot % RECORDS_PER_BLOCK;
        if (position == 0)
        {
            memset(block, 0xA5, sizeof block);
            create_directory_block(block, slot / RECORDS_PER_BLOCK, prepared);
            crc = crc32_update(crc, block, sizeof block);
        }

        const uint8_t *expected = unused;
        if (slot == 0)
        {
            expected = root;
        }
        else if (slot == 1 && prepared)
        {
            expected = file;
        }

        if (memcmp(block + position * RECORD_BYTES, expected, RECORD_BYTES))
        {
            fprintf(stderr, "%s: mismatch in slot %zu\n", name, slot);
            return 1;
        }
    }

    uint32_t expected_crc = prepared ? 0x93B5ACDBu : 0x245CE1BFu;
    return check_crc32(name, crc ^ 0xFFFFFFFFu, expected_crc);
}

/* Check the individual records and both complete section 14 tables. */
static int directory_self_test(void)
{
    static const uint8_t root[256] =
    {
        [0x00] = 0x02,
        [0xC4] = 0x8F, 0x60, 0x81, 0x4A
    };
    static const uint8_t file[256] =
    {
        [0x00] = 0x01, 0x00, 0x0B, 0x01,
        [0x08] = 0x0E,
        [0x20] = 'W', 'e', 'l', 'c', 'o', 'm', 'e', '.', 't', 'x', 't',
        [0x60] = 0x12,
        [0x68] = 0x01,
        [0xC0] = 0x48, 0x6C, 0x50, 0x41,
        [0xC4] = 0xC5, 0x22, 0xB5, 0x70
    };

    _Static_assert(RECORD_BYTES == 256, "SCRIN record size");
    _Static_assert(DIRECTORY_BYTES == 64 * 1024, "SCRIN directory size");
    int failures = check_record("Root", create_root_record, root);
    failures += check_record("Welcome.txt", create_welcome_record, file);
    failures += check_directory(root, NULL);
    failures += check_directory(root, file);
    return failures != 0;
}

/* Mark a block in the reference volume as reserved or allocated. */
static void bitmap_set(uint8_t *bitmap, size_t block)
{
    bitmap[block / 8] |= (uint8_t)(1u << (block % 8));
}

/* Build the allocation map shared by both initial metadata generations. */
static void create_bitmap(uint8_t *bitmap, bool prepared)
{
    /* Start with all bits reserved, then free only the data region. */
    memset(bitmap, 0xFF, BITMAP_BYTES);
    for (size_t block = GENERATION_BLOCKS;
         block < BLOCK_COUNT - GENERATION_BLOCKS; block++)
    {
        bitmap[block / 8] &= (uint8_t)~(1u << (block % 8));
    }

    if (prepared)
    {
        bitmap_set(bitmap, WELCOME_BLOCK);
    }
}

/* Compare every bit with the fixed 64 MiB layout in SCRIN sections 2 and 14. */
static int check_bitmap(bool prepared)
{
    const char *name = prepared ? "Prepared bitmap" : "Empty bitmap";
    uint8_t buffer[BITMAP_BYTES + 2];
    uint8_t *bitmap = buffer + 1;

    _Static_assert(BLOCK_COUNT == 16384 && BITMAP_BYTES == 4096,
                   "SCRIN reference bitmap geometry");
    memset(buffer, 0xA5, sizeof buffer);
    create_bitmap(bitmap, prepared);

    if (buffer[0] != 0xA5 || buffer[sizeof buffer - 1] != 0xA5)
    {
        fprintf(stderr, "%s exceeded its buffer\n", name);
        return 1;
    }

    for (size_t block = 0; block < BLOCK_COUNT; block++)
    {
        bool expected = block < 18 || block >= 16366
                     || (prepared && block == 18);
        bool occupied = (bitmap[block / 8] >> (block % 8)) & 1u;
        if (occupied != expected)
        {
            fprintf(stderr, "%s: block %zu should be %s\n", name, block,
                    expected ? "occupied" : "free");
            return 1;
        }
    }

    for (size_t i = 2048; i < BITMAP_BYTES; i++)
    {
        if (bitmap[i] != 0xFF)
        {
            fprintf(stderr, "%s: invalid padding at byte %zu\n", name, i);
            return 1;
        }
    }

    uint32_t expected_crc = prepared ? 0x6B251E13u : 0x5D78C5EEu;
    return check_crc32(name, crc32(bitmap, BITMAP_BYTES), expected_crc);
}

/* Write one deterministic SCRIN 1.0 header, including the reserved tail. */
static void create_header(uint8_t *h, unsigned slot, uint32_t bitmap_crc,
                          uint32_t directory_crc)
{
    memset(h, 0, BLOCK_BYTES);
    memcpy(h, "SCRINFS", 8);
    write_le16(h + 8, 1);
    write_le16(h + 12, SECTOR_BYTES);
    h[14] = slot;
    static const uint8_t uuid[16] =
    {
        0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x46, 0x77,
        0x88, 0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF
    };
    memcpy(h + 0x10, uuid, sizeof uuid);
    memcpy(h + 0x20, "Personal", 8);
    write_le64(h + 0x40, slot + 1);
    write_le64(h + 0x48, BLOCK_COUNT);
    write_le32(h + 0x50, SECTOR_BYTES);
    write_le32(h + 0x54, BLOCK_BYTES);
    write_le32(h + 0x58, RECORD_COUNT);
    write_le64(h + 0x60, slot ? BLOCK_COUNT - 2 : 1);
    write_le64(h + 0x68, slot ? BLOCK_COUNT - GENERATION_BLOCKS : 2);
    write_le32(h + 0x70, bitmap_crc);
    write_le32(h + 0x74, directory_crc);
    write_le32(h + 0x78, crc32(h, SECTOR_BYTES));
}

/* Check the four section 14 header CRCs before permitting fixture creation. */
static int header_self_test(void)
{
    static const uint32_t expected[] =
    {
        0x6EABD6FBu, 0xFB959FFCu, 0xD987001Cu, 0x4CB9491Bu
    };
    uint8_t h[BLOCK_BYTES];
    int failures = 0;
    for (unsigned i = 0; i < 4; i++)
    {
        create_header(h, i % 2, i < 2 ? 0x5D78C5EEu : 0x6B251E13u,
                      i < 2 ? 0x245CE1BFu : 0x93B5ACDBu);
        uint32_t stored = 0;
        for (unsigned j = 0; j < 4; j++)
        {
            stored |= (uint32_t)h[0x78 + j] << (8 * j);
        }
        failures += check_crc32(i % 2 ? "Header B" : "Header A", stored,
                                expected[i]);
    }
    return failures != 0;
}

enum fixture
{
    PREPARED, EMPTY, LOST_A, BAD_B, INVALID, VERSION, UUID_CONFLICT,
    DUPLICATE, CYCLE, DEPTH, OVERLAP, BITMAP, CONTENT, HISTORY, UNKNOWN,
    BAD_FEATURE, BAD_GEOMETRY, BAD_RECORD, BAD_EXTENT, NEWER_A,
    BOUNDARY, BAD_BOUNDARY, ALLOCATION, WRITABLE, FULL, RETRY, READ_ONLY_ROOT
};

static const char *const cases[] =
{
    "prepared", "empty", "lost-a", "bad-b", "invalid", "version", "uuid",
    "duplicate", "cycle", "depth", "overlap", "bitmap", "content", "history",
    "unknown", "feature", "geometry", "record", "extent", "newer-a",
    "boundary", "bad-boundary", "allocation", "writable", "full", "retry",
    "read-only-root"
};

/* Make a structural fault in both tables before sealing their checksums. */
static void change_records(uint8_t *block, enum fixture test)
{
    uint8_t *file = block + RECORD_BYTES;
    uint8_t *extra = file + RECORD_BYTES;
    if (test == BAD_RECORD)
    {
        file[0xC4] ^= 1;
    }
    if (test == BAD_EXTENT)
    {
        write_le64(file + 0x60, UINT64_MAX);
        write_le32(file + 0xC4, 0);
        write_le32(file + 0xC4, crc32(file, RECORD_BYTES));
    }
    if (test == DUPLICATE || test == OVERLAP)
    {
        memcpy(extra, file, RECORD_BYTES);
        extra[0x20] = test == DUPLICATE ? 'w' : 'X';
        if (test == DUPLICATE)
        {
            extra[3] = 0;
            extra[8] = 0;
            memset(extra + 0x60, 0, 100);
        }
        write_le32(extra + 0xC4, 0);
        write_le32(extra + 0xC4, crc32(extra, RECORD_BYTES));
    }
    if (test == DEPTH || test == CYCLE)
    {
        unsigned last = test == DEPTH ? 10 : 3;
        for (unsigned i = 2; i <= last; i++)
        {
            uint8_t *dir = block + i * RECORD_BYTES;
            dir[0] = 2;
            dir[2] = 1;
            dir[0x20] = 'A' + i;
            dir[4] = i == 2 ? (test == CYCLE ? 3 : 0) : i - 1;
            write_le32(dir + 0xC4, crc32(dir, RECORD_BYTES));
        }
    }
}

/**
 * change_header() - Apply fixture-specific identity and corruption rules
 *
 * @h:     Header block to modify and seal
 * @test:  Selected fixture
 * @slot:  Zero for A or one for B
 */
static void change_header(uint8_t *h, enum fixture test, unsigned slot)
{
    if (slot == 1)
    {
        switch (test)
        {
            case VERSION: h[8] = 2; break;
            case UUID_CONFLICT: h[16] ^= 1; break;
            case HISTORY: h[0x40] = 4; break;
            case BAD_FEATURE: h[0x5C] = 1; break;
            case BAD_GEOMETRY: write_le32(h + 0x58, 512); break;
            default: break;
        }
    }
    if (test == NEWER_A && slot == 0)
    {
        h[0x40] = 3;
    }
    if (test == WRITABLE || test == FULL || test == RETRY ||
        test == READ_ONLY_ROOT)
    {
        memcpy(h + 0x10, scrin_rw_uuid, sizeof scrin_rw_uuid);
    }
    if (test == ALLOCATION || test == WRITABLE)
    {
        write_le64(h + 0x40, 3 + slot);
    }
    if (test == FULL || test == RETRY)
    {
        write_le64(h + 0x40, 5 + slot);
    }
    write_le32(h + 0x78, 0);
    write_le32(h + 0x78, crc32(h, SECTOR_BYTES));
    if (test == INVALID)
    {
        h[0x78] ^= 1;
    }
    if (test == UNKNOWN || (test == LOST_A && slot == 0))
    {
        memset(h, 0, BLOCK_BYTES);
    }
}

/* Require a complete block write and byte-for-byte readback. */
static int put_block(int fd, unsigned index, const uint8_t *data)
{
    uint8_t check[BLOCK_BYTES];
    off_t offset = (off_t)index * BLOCK_BYTES;
    if (index >= BLOCK_COUNT ||
        pwrite(fd, data, BLOCK_BYTES, offset) != BLOCK_BYTES ||
        pread(fd, check, BLOCK_BYTES, offset) != BLOCK_BYTES ||
        memcmp(check, data, BLOCK_BYTES))
    {
        fprintf(stderr, "Block %u write or verification failed\n", index);
        return -1;
    }
    return 0;
}

/* Seal the intended bytes before optionally corrupting the final byte. */
static int put_boundary(int fd, enum fixture test, uint32_t *crc)
{
    uint8_t data[2 * BLOCK_BYTES] = {0};
    for (unsigned i = 0; i < BLOCK_BYTES; ++i)
    {
        data[i] = 'A' + i % 26;
    }
    data[BLOCK_BYTES] = '!';
    *crc = crc32(data, BOUNDARY_BYTES);
    if (test == BAD_BOUNDARY)
    {
        data[BLOCK_BYTES] ^= 1;
    }
    unsigned start = (test == FULL || test == RETRY) ? SAVED_BOUNDARY : BOUNDARY_BLOCK;
    return put_block(fd, start, data) ||
           put_block(fd, start + 1, data + BLOCK_BYTES);
}

/**
 * save_records() - Build A5 and B6 with an optional filler
 *
 * @block:         First directory block with root and Welcome.txt
 * @slot:          Zero for A5 or one for B6
 * @boundary_crc:  Checksum of the saved 4,097-byte document
 * @full:          Leave only block 19 free when true
 *
 * The new sparse image reads as zeros throughout the filler extent.
 * Both slots own that extent, so a checkpoint cannot free more space.
 */
static void save_records(uint8_t *block, unsigned slot, uint32_t boundary_crc,
                         bool full)
{
    create_file_record(block + 2 * RECORD_BYTES, "Version.txt",
                       WELCOME_BLOCK + 2, 1, crc32((const uint8_t *)"B", 1));
    create_file_record(block + 3 * RECORD_BYTES, "Boundary.txt",
                       SAVED_BOUNDARY, BOUNDARY_BYTES, boundary_crc);
    if (slot)
    {
        create_file_record(block + 4 * RECORD_BYTES, "Empty.txt", 0, 0, 0);
    }
    if (!full)
    {
        return;
    }
    static const uint8_t zero[BLOCK_BYTES];
    uint32_t crc = UINT32_MAX;
    for (unsigned i = 0; i < FILLER_BLOCKS; ++i)
    {
        crc = crc32_update(crc, zero, sizeof zero);
    }
    create_file_record(block + 5 * RECORD_BYTES, "Filler.bin",
                       FILLER_START, FILLER_BLOCKS * BLOCK_BYTES, ~crc);
}

/**
 * put_generation() - Write and verify one fixture metadata generation
 *
 * @fd:            New image descriptor
 * @slot:          Zero for A or one for B
 * @test:          Fixture layout and identity
 * @boundary_crc:  Optional checksum of the two-block test file
 *
 * Return: Zero on success or -1 on a block error.
 */
static int put_generation(int fd, unsigned slot, enum fixture test,
                          const uint32_t *boundary_crc)
{
    bool prepared = test != EMPTY;
    bool versions = test == ALLOCATION || test == WRITABLE;
    uint8_t block[BLOCK_BYTES];
    uint32_t crc = 0xFFFFFFFFu;
    unsigned start = slot ? BLOCK_COUNT - GENERATION_BLOCKS : 2;
    for (unsigned i = 0; i < DIRECTORY_BLOCKS; i++)
    {
        create_directory_block(block, i, prepared);
        if (i == 0 && test == READ_ONLY_ROOT)
        {
            block[1] = 1;
            write_le32(block + RECORD_CRC_OFFSET, 0);
            write_le32(block + RECORD_CRC_OFFSET, crc32(block, RECORD_BYTES));
        }
        if (i == 0 && (test == FULL || test == RETRY))
        {
            save_records(block, slot, *boundary_crc, test == FULL);
        }
        else if (i == 0 && boundary_crc)
        {
            create_file_record(block + 2 * RECORD_BYTES, "Empty.txt", 0, 0, 0);
            create_file_record(block + 3 * RECORD_BYTES, "Boundary.txt",
                               BOUNDARY_BLOCK, BOUNDARY_BYTES, *boundary_crc);
        }
        else if (i == 0 && versions)
        {
            uint8_t value = 'A' + slot;
            create_file_record(block + 2 * RECORD_BYTES, "Version.txt",
                               WELCOME_BLOCK + 1 + slot, 1, crc32(&value, 1));
        }
        else if (i == 0)
        {
            change_records(block, test);
        }
        crc = crc32_update(crc, block, sizeof block);
        if (test == BAD_B && slot && !i)
        {
            block[0] ^= 1;
        }
        if (put_block(fd, start + i, block))
        {
            return -1;
        }
    }
    create_bitmap(block, prepared);
    if (versions)
    {
        bitmap_set(block, WELCOME_BLOCK + 1 + slot);
    }
    if (test == FULL || test == RETRY)
    {
        unsigned end = test == FULL ? BLOCK_COUNT - GENERATION_BLOCKS
                                    : FILLER_START;
        for (unsigned i = WELCOME_BLOCK + 2; i < end; ++i)
        {
            bitmap_set(block, i);
        }
    }
    else if (boundary_crc)
    {
        bitmap_set(block, BOUNDARY_BLOCK);
        bitmap_set(block, BOUNDARY_BLOCK + 1);
    }
    if (test == BITMAP)
    {
        bitmap_set(block, WELCOME_BLOCK + 1);
    }
    if (put_block(fd, slot ? BLOCK_COUNT - 2 : 1, block))
    {
        return -1;
    }
    create_header(block, slot, crc32(block, sizeof block), ~crc);
    change_header(block, test, slot);
    return put_block(fd, slot ? BLOCK_COUNT - 1 : 0, block);
}

/* Keep A's old file in block 19 and B's replacement in block 20. */
static int put_versions(int fd)
{
    uint8_t data[BLOCK_BYTES] = {'A'};
    if (put_block(fd, WELCOME_BLOCK + 1, data))
    {
        return 1;
    }
    data[0] = 'B';
    return put_block(fd, WELCOME_BLOCK + 2, data);
}

/**
 * fixture() - Create a new image without reopening existing destinations
 *
 * @kind:  Fixture name from the command line
 * @path:  New image path, opened exclusively
 *
 * Return: Zero on success, one on failure or two for an unknown name.
 */
static int fixture(const char *kind, const char *path)
{
    size_t count = sizeof cases / sizeof cases[0];
    size_t test = 0;
    while (test < count && strcmp(kind, cases[test]))
    {
        test++;
    }
    if (test == count)
    {
        fprintf(stderr, "Unknown fixture: %s\n", kind);
        return 2;
    }
    if (header_self_test())
    {
        return 1;
    }
    int fd = open(path, O_RDWR | O_CREAT | O_EXCL, 0600);
    if (fd < 0)
    {
        perror(path);
        return 1;
    }
    uint8_t data[BLOCK_BYTES] = {0};
    if (test != EMPTY)
    {
        memcpy(data, welcome, sizeof welcome - 1);
        if (test == CONTENT)
        {
            data[0] ^= 1;
        }
    }
    uint32_t crc;
    bool saved = test == FULL || test == RETRY;
    bool boundary = test == BOUNDARY || test == BAD_BOUNDARY || saved;
    uint32_t *boundary_crc = boundary ? &crc : NULL;
    int failed = ftruncate(fd, VOLUME_BYTES) ||
                 put_block(fd, WELCOME_BLOCK, data) ||
                 ((test == ALLOCATION || test == WRITABLE || saved) &&
                  put_versions(fd)) ||
                 (boundary_crc && put_boundary(fd, test, boundary_crc)) ||
                 put_generation(fd, 0, test, boundary_crc) ||
                 put_generation(fd, 1, test, boundary_crc) ||
                 fsync(fd);
    if (close(fd) || failed)
    {
        fprintf(stderr, "Failed to prepare %s. Partial image kept.\n", path);
        return 1;
    }
    printf("Verified %s fixture writes to %s\n", kind, path);
    return 0;
}

/* Create a new image without overwriting an existing file. */
static int create_image(void)
{
    int fd = open(image_path, O_WRONLY | O_CREAT | O_EXCL, 0600);

    if (fd == -1)
    {
        perror(image_path);
        return -1;
    }

    if (ftruncate(fd, VOLUME_BYTES) == -1)
    {
        perror(image_path);
        close(fd);
        return -1;
    }

    if (close(fd) == -1)
    {
        perror(image_path);
        return -1;
    }

    return 0;
}

/* Run self-tests, prepare a named fixture or create the original blank. */
int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--self-test") == 0)
    {
        int failures = crc32_self_test();
        failures += encoding_self_test();
        failures += directory_self_test();
        failures += check_bitmap(false);
        failures += check_bitmap(true);
        failures += header_self_test();
        return failures != 0;
    }

    if (argc == 4 && strcmp(argv[1], "--fixture") == 0)
    {
        return fixture(argv[2], argv[3]);
    }
    if (argc != 1)
    {
        fprintf(stderr, "Usage: %s [--self-test | --fixture CASE NEW_IMAGE]\n",
                argv[0]);
        return 2;
    }

    printf("SCRIN 1.0\n");
    printf("Volume bytes: %d\n", VOLUME_BYTES);
    printf("Sector count: %d\n", SECTOR_COUNT);
    printf("Block count: %d\n", BLOCK_COUNT);
    printf("Sectors per block: %d\n", SECTORS_PER_BLOCK);

    if (create_image() == -1)
    {
        return 1;
    }

    printf("Created %s\n", image_path);

    return 0;
}
