#ifndef OPUS_MEMORY_H
#define OPUS_MEMORY_H

#include <stdint.h>

/* Initialize memory accounting when the boot request succeeded. */
int memory_init(void);

/* Return the page-rounded kernel image size in bytes. */
uint64_t memory_kernel_bytes(void);

/* Return the reserved boot stack size in bytes. */
uint64_t memory_stack_bytes(void);

#ifdef OPUS_TEST_MEMMAP
/* Return the number of ranges in Limine's validated map response. */
uint64_t memory_map_entry_count(void);
struct memory_range
{
    uint64_t base;
    uint64_t length;
    uint64_t type;
};
/* Copy one boot memory range into the caller's results. */
int memory_read_range(uint64_t index, struct memory_range *range);
struct memory_inventory
{
    uint64_t usable_bytes;
    uint64_t candidate_pages;
};
/* Count usable bytes and whole candidate pages in the boot map. */
int memory_count_inventory(struct memory_inventory *result);
#endif

#endif
