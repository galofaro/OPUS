#ifndef OPUS_SCRIN_DOCUMENT_H
#define OPUS_SCRIN_DOCUMENT_H

#include "scrin.h"

/* One root file, at most one block. Preserve the open record identity. */
struct scrin_document
{
    char name[64];
    uint8_t *bytes;
    size_t length;
    int exists;
    uint32_t record_crc;
    const char *warning;
};

struct scrin_device
{
    void *context;
    scrin_reader read;
    const char *(*write)(void *context, unsigned block, const uint8_t *data);
    unsigned inactive;
    unsigned payload;
    int publishing;
};

const char *scrin_document_io(struct scrin_volume *volume,
                              struct scrin_device *device,
                              struct scrin_document *file, int save);
const char *ahci_document(struct scrin_document *file, int save);

const char *ahci_open_text(struct scrin_document *file, const char *name);
int ahci_shutdown_ready(void);
const char *ahci_directory(const struct scrin_volume **volume);

#endif
