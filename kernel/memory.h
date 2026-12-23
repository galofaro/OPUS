#ifndef OPUS_MEMORY_H
#define OPUS_MEMORY_H

#include <stddef.h>
#include <stdint.h>

enum
{
    MEMORY_PAGE_SIZE = 4096,
    MEMORY_POOL_PAGES = 8
};

/* Initialize memory accounting when the boot request succeeded. */
int memory_init(void);

/* Return the page-rounded kernel image size in bytes. */
uint64_t memory_kernel_bytes(void);

/* Return the reserved boot stack size in bytes. */
uint64_t memory_stack_bytes(void);

/* Return the number of bytes currently allocated from the pool. */
uint64_t memory_allocated_bytes(void);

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

/*Find eight consecutive usable pages for the first physical pool. */
int memory_find_pool_base(uint64_t *result);

#ifdef OPUS_TEST_MEMMAP
struct memory_pool_status
{
    uint64_t base;
    unsigned free_pages;
};

/* Report the selected pool's physical base and number of free pages. */
int memory_read_pool_status(struct memory_pool_status *result);
#endif

/* Claim the first free pool page, returning its physical address or zero. */
uint64_t memory_allocate_page(void);

/* Release an allocated pool page by its physical starting address. */
int memory_release_page(uint64_t address);

/* Allocate 1 to 32 bytes with 16-byte alignment, or return zero on failure. */
void *memory_allocate_object(size_t bytes);

/* Release a live object by its starting pointer and return 1 on success. */
int memory_release_object(void *object);

/* Copy Limine's direct-map offset into the caller's result. */
int memory_read_direct_map_offset(uint64_t *result);

#ifdef OPUS_TEST_MEMMAP
/* Count occupied object slots directly from the allocator's bitmap. */
unsigned memory_live_object_count(void);
#endif

#endif
