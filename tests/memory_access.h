#ifndef OPUS_MEMORY_ACCESS_H
#define OPUS_MEMORY_ACCESS_H

#include <stdint.h>

struct memory_pool_status
{
    uint64_t base;
    unsigned free_pages;
};

/* Report the selected pool's physical base and number of free pages. */
int memory_read_pool_status(struct memory_pool_status *result);

/* Count occupied object slots directly from the allocator's bitmap. */
unsigned memory_live_object_count(void);

#endif
