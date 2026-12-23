#ifndef OPUS_SCRIN_CHECKS_H
#define OPUS_SCRIN_CHECKS_H

#include "scrin_fixtures.h"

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

#ifdef OPUS_TEST_SCRIN_SUCCESSOR
/* Stage and remount the allocation fixture's successor in RAM. */
const char *scrin_check_successor(struct scrin_volume *v,
                                  const struct scrin_space *space,
                                  scrin_reader read, void *context);
#endif

#ifdef OPUS_TEST_SCRIN_PLAN
/* Run the read-only allocation diagnostic on a captured bitmap pair. */
const char *scrin_check_plan(const struct scrin_space *space);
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

/* Borrowed only during a mounted visit. No controller or DMA access. */
struct scrin_check_disk
{
    void *context;
    scrin_reader read;
    struct scrin_volume *volume;
#if defined(OPUS_TEST_SCRIN_PLAN) || defined(OPUS_TEST_SCRIN_PAYLOAD)
    struct scrin_space *space;
#endif
#ifdef OPUS_TEST_SCRIN_BOUNDARY
    unsigned visit;
    const unsigned *sector_count;
    unsigned sectors_per_block;
#endif
#ifdef OPUS_TEST_SCRIN_STORE
    const char *(*store)(void *context, const uint8_t *bytes);
#endif
#ifdef OPUS_TEST_SCRIN_PUBLISH
    scrin_writer write;
#endif
};

/* Run the selected check after target and mount validation. */
const char *scrin_checks_run(struct scrin_check_disk *disk);

#endif
