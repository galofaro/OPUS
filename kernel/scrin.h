#ifndef OPUS_SCRIN_H
#define OPUS_SCRIN_H

#include <stdint.h>

enum
{
    SCRIN_BLOCK_BYTES = 4096,
    SCRIN_BLOCKS = 16384,
    SCRIN_RECORDS = 256,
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

/* Validate both generations on a read-only, single-volume device. */
const char *scrin_mount(struct scrin_volume *volume, scrin_reader read,
                        void *context, uint64_t blocks);

/* Resolve a child using ASCII case folding. Return -1 if absent. */
int scrin_lookup(const struct scrin_volume *volume, unsigned parent,
                 const char *name);

/* Check one complete file while the reader is still available. */
const char *scrin_verify_file(const struct scrin_volume *volume, unsigned id,
                              scrin_reader read, void *context);

#endif
