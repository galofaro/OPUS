#ifndef OPUS_MEMORY_CHECKS_H
#define OPUS_MEMORY_CHECKS_H

#include <stdint.h>

/* Record an ALLOC claim and return its physical address or zero. */
uint64_t memory_checks_claim_page(void);

/* Release only a live ALLOC claim. */
int memory_checks_release_page(uint64_t address);

/* Fill the object pool and verify that one more request fails cleanly. */
int memory_check_object_exhaustion(void);

/* Check that two live objects are aligned and hold independent patterns. */
int memory_check_objects(void);

/* Check that the first two ALLOC-owned pool pages hold independent bytes. */
int memory_check_page_writes(void);

struct memory_inventory
{
    uint64_t usable_bytes;
    uint64_t candidate_pages;
};

/* Count usable bytes and whole candidate pages in the boot map. */
int memory_count_inventory(struct memory_inventory *result);

#endif
