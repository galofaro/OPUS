#include <limine.h>
#include <stdint.h>
#include "memory.h"

enum
{
    MEMORY_PAGE_SIZE = 4096,
    KERNEL_STACK_SIZE = 64 * 1024
};

extern char kernel_image_start[];
extern char kernel_image_end[];

/* Ask Limine for a known stack reservation for memory accounting. */
__attribute__((used, section(".limine_requests")))
static volatile struct limine_stack_size_request stack_size_request = {
    .id = LIMINE_STACK_SIZE_REQUEST_ID,
    .revision = 0,
    .response = 0,
    .stack_size = KERNEL_STACK_SIZE,
};

#ifdef OPUS_TEST_MEMMAP
/* Ask Limine for the physical memory ranges used by the F2a inventory. */
__attribute__((used, section(".limine_requests")))
static volatile struct limine_memmap_request memmap_request = 
{
    .id = LIMINE_MEMMAP_REQUEST_ID,
    .revision = 0,
    .response = 0,
};
#endif

/* Check the boot responses required by this build. */
int memory_init(void)
{
#ifdef OPUS_TEST_MEMMAP
    const struct limine_memmap_response *map = memmap_request.response;

    if (map == 0 || map->entry_count == 0 || map->entries == 0)
    {
        return 0;
    }
#endif

    return stack_size_request.response != 0;
}

#ifdef OPUS_TEST_MEMMAP
/* Return the number of ranges in Limine's validated map response. */
uint64_t memory_map_entry_count(void)
{
    return memmap_request.response->entry_count;
}

/* Copy one boot memory range into the caller's results. */
int memory_read_range(uint64_t index, struct memory_range *range)
{
    const struct limine_memmap_response *map = memmap_request.response;

    if (range == 0 || index >= map->entry_count)
    {
        return 0;
    }

    const struct limine_memmap_entry *entry = map->entries[index];

    if (entry == 0)
    {
        return 0;
    }

    range->base = entry->base;
    range->length = entry->length;
    range->type = entry->type;
    return 1;
}

/* Count usable bytes and whole candidate pages in the boot map. */
int memory_count_inventory(struct memory_inventory *result)
{
    struct memory_inventory totals = {0};
    uint64_t count = memory_map_entry_count();

    if (result == 0)
    {
        return 0;
    }

    for (uint64_t index = 0; index < count; ++index)
    {
        struct memory_range range;

        if (!memory_read_range(index, &range))
        {
            return 0;
        }

        if (range.type != LIMINE_MEMMAP_USABLE)
        {
            continue;
        }

        if (range.base % MEMORY_PAGE_SIZE != 0 ||
                range.length % MEMORY_PAGE_SIZE != 0)
        {
            return 0;
        }

        if (range.length > UINT64_MAX - totals.usable_bytes)
        {
            return 0;
        }

        totals.usable_bytes += range.length;
        totals.candidate_pages += range.length / MEMORY_PAGE_SIZE;
    }

    *result = totals;
    return 1;
}
#endif

/* Return the page-rounded kernel image size in bytes. */
uint64_t memory_kernel_bytes(void)
{
    uint64_t byte_count =
        (uint64_t)(uintptr_t)kernel_image_end
        - (uint64_t)(uintptr_t)kernel_image_start;
    uint64_t page_mask = MEMORY_PAGE_SIZE - 1;

    return (byte_count + page_mask) & ~page_mask;
}

/* Return the reserved boot stack size in bytes. */
uint64_t memory_stack_bytes(void)
{
    return KERNEL_STACK_SIZE;
}
