#ifndef OPUS_SCRIN_H
#define OPUS_SCRIN_H

#include <stddef.h>
#include <stdint.h>

enum
{
    SCRIN_BLOCK_BYTES = 4096,
    SCRIN_BLOCKS = 16384,
    SCRIN_RECORDS = 256,
    SCRIN_RESERVED = 2 + SCRIN_RECORDS / (SCRIN_BLOCK_BYTES / 256),
    SCRIN_MAX_RUNS = 8,
    SCRIN_FILE = 1,
    SCRIN_DIRECTORY = 2
};

/* Return zero for a complete volume-relative block or an I/O error. */
typedef const char *(*scrin_reader)(void *context, unsigned block,
                                    uint8_t *buffer);

struct scrin_entry
{
    uint64_t length;
    uint32_t record_crc;
    uint8_t parent;
    uint8_t type;
    uint8_t read_only;
    char name[64];
};

/* The directory index survives the temporary AHCI mapping. */
struct scrin_volume
{
    struct scrin_entry entries[SCRIN_RECORDS];
    uint64_t generation;
    unsigned slot;
    const char *warning;
    const char *file_error;
};

/* Only the bits corresponding to real blocks are needed for planning. */
struct scrin_space
{
    uint8_t used[2][SCRIN_BLOCKS / 8];
    uint64_t generation;
};

struct scrin_run
{
    unsigned start;
    unsigned count;
};

struct scrin_plan
{
    unsigned count;
    struct scrin_run runs[SCRIN_MAX_RUNS];
};

enum scrin_result
{
    SCRIN_FITS, SCRIN_CHECKPOINT_NEEDED, SCRIN_FULL, SCRIN_FRAGMENTED,
    SCRIN_READ_ONLY, SCRIN_GENERATION_LIMIT
};

/* Propose runs for a whole file. Only SCRIN_FITS returns usable runs. */
enum scrin_result scrin_plan_file(const struct scrin_space *space,
                                  uint64_t bytes, struct scrin_plan *plan);

#ifdef OPUS_TEST_SCRIN_PLAN
/* Run the read-only allocation diagnostic on a captured bitmap pair. */
const char *scrin_check_plan(const struct scrin_space *space);
#endif

#if defined(OPUS_TEST_SCRIN_SUCCESSOR) || defined(OPUS_TEST_SCRIN_PAYLOAD) || \
    defined(OPUS_VIGIL_DISK)
/* Extend the unfinalised CRC over one metadata or content span. */
uint32_t scrin_crc_update(uint32_t crc, const uint8_t *data, unsigned size);
#endif

/* Each diagnostic is compiled for exactly one inactive slot. */
enum
{
#if defined(OPUS_TEST_SCRIN_DELETE)
    SCRIN_NEXT_GENERATION = 8,
#elif defined(OPUS_TEST_SCRIN_UPDATE)
    SCRIN_NEXT_GENERATION = 7,
#elif defined(OPUS_TEST_SCRIN_EMPTY)
    SCRIN_NEXT_GENERATION = 6,
#else
    SCRIN_NEXT_GENERATION = 5,
#endif
    SCRIN_DELETE = SCRIN_NEXT_GENERATION == 8,
    SCRIN_REPLACE = SCRIN_NEXT_GENERATION == 7,
    SCRIN_CREATE_EMPTY = SCRIN_NEXT_GENERATION == 6,
    SCRIN_METADATA_ONLY = SCRIN_CREATE_EMPTY || SCRIN_DELETE,
    SCRIN_NEXT_SLOT = 1 - (SCRIN_NEXT_GENERATION & 1),
    SCRIN_BOUNDARY_START = (SCRIN_REPLACE || SCRIN_DELETE) ? 23 : 21,
    SCRIN_NEXT_HEADER = SCRIN_NEXT_SLOT ? SCRIN_BLOCKS - 1 : 0,
    SCRIN_NEXT_BITMAP = SCRIN_NEXT_SLOT ? SCRIN_BLOCKS - 2 : 1,
    SCRIN_NEXT_TABLE = SCRIN_NEXT_SLOT ? SCRIN_BLOCKS - SCRIN_RESERVED : 2,
    SCRIN_NEXT_METADATA = SCRIN_NEXT_SLOT ? SCRIN_NEXT_TABLE : 1
};

#if defined(OPUS_TEST_SCRIN_PUBLISH) || defined(OPUS_TEST_SCRIN_FULL)
/* Distinguish insufficient free blocks from an invalid fixture. */
extern const char scrin_disk_full[];
extern const char scrin_uncertain[];

/* Write a permitted block or header sector with an optional flush. */
typedef const char *(*scrin_writer)(void *context, unsigned block,
                                    const uint8_t *data, int flush);

/* Publish the verified fixture successor and remount both generations. */
const char *scrin_publish(struct scrin_volume *v, struct scrin_space *space,
                          scrin_reader read, scrin_writer write, void *context,
                          const uint8_t *replacement);
#endif

#ifdef OPUS_TEST_SCRIN_FAULT
/* Report the injected boundary and outcome after a verified remount. */
const char *scrin_fault_name(void);
const char *scrin_fault_status(void);

/* Attempt A7 with one simulated I/O error on a disposable B6 volume. */
const char *scrin_check_fault(struct scrin_volume *v, struct scrin_space *space,
                              scrin_reader read, scrin_writer write,
                              void *context, const uint8_t *edit);
#endif

#ifdef OPUS_TEST_SCRIN_SUCCESSOR
/* Stage and remount the allocation fixture's successor in RAM. */
const char *scrin_check_successor(struct scrin_volume *v,
                                  const struct scrin_space *space,
                                  scrin_reader read, void *context);
#endif

/* Optionally capture both bitmaps during validation for one operation. */
const char *scrin_mount_space(struct scrin_volume *volume, scrin_reader read,
                              void *context, uint64_t blocks,
                              struct scrin_space *space);

/* Validate both generations on a read-only, single-volume device. */
const char *scrin_mount(struct scrin_volume *volume, scrin_reader read,
                        void *context, uint64_t blocks);

int scrin_valid_name(const uint8_t *name, unsigned length);

/* Resolve a child using ASCII case folding. Return -1 if absent. */
int scrin_lookup(const struct scrin_volume *volume, unsigned parent,
                 const char *name);

/* Check one complete file while the reader is still available. */
const char *scrin_verify_file(const struct scrin_volume *volume, unsigned id,
                              scrin_reader read, void *context);

/* Read exactly entry.length bytes. Use the buffer only on success.
 * A null buffer with zero capacity selects verification alone. */
const char *scrin_read_file(const struct scrin_volume *volume, unsigned id,
                            scrin_reader read, void *context,
                            uint8_t *buffer, size_t capacity);

#endif
