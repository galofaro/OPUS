#include <limine.h>
#include <stdint.h>
#include "memory.h"

enum
{
    MEMORY_PAGE_SIZE = 4096,
    MEMORY_POOL_PAGES = 8,
    MEMORY_POOL_BYTES = MEMORY_POOL_PAGES * MEMORY_PAGE_SIZE,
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

/* Each set bit marks one allocated page in the eight-page pool. */
static struct
{
    uint64_t base;
    uint8_t allocated;
} page_pool;

/* Ask Limine for the physical memory ranges used by the F2a inventory. */
__attribute__((used, section(".limine_requests")))
static volatile struct limine_memmap_request memmap_request = 
{
    .id = LIMINE_MEMMAP_REQUEST_ID,
    .revision = 0,
    .response = 0,
};

#if defined(OPUS_TEST_MEMMAP) || defined(OPUS_TEST_PAGING)
/* Ask Limine for the direct-map offset used to access physical RAM. */
__attribute__((used, section(".limine_requests")))
static volatile struct limine_hhdm_request hhdm_request = 
{
    .id = LIMINE_HHDM_REQUEST_ID,
    .revision = 0,
    .response = 0,
};
#endif

#ifdef OPUS_TEST_PAGING
/* Copy Limine's direct-map offset into the caller's result. */
int memory_read_direct_map_offset(uint64_t *result)
{
    const struct limine_hhdm_response *response = hhdm_request.response;

    if (result == 0 || response == 0)
    {
        return 0;
    }

    *result = response->offset;
    return 1;
}
#endif

/* Check the boot responses required by this build. */
int memory_init(void)
{
    const struct limine_memmap_response *map = memmap_request.response;

    if (map == 0 || map->entry_count == 0 || map->entries == 0)
    {
        return 0;
    }

    if (page_pool.base == 0)
    {
        (void)memory_find_pool_base(&page_pool.base);
    }
    return stack_size_request.response != 0;
}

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

/* Find eight consecutive usable pages for the first physical pool. */
int memory_find_pool_base(uint64_t *result)
{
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

        uint64_t skip = range.base == 0 ? MEMORY_PAGE_SIZE : 0;

        if (range.length < skip + MEMORY_POOL_BYTES)
        {
            continue;
        }

        *result = range.base + skip;
        return 1;
    }
    return 0;
}

#ifdef OPUS_TEST_MEMMAP
/* Report the selected pool's physical base and number of free pages. */
int memory_read_pool_status(struct memory_pool_status *result)
{
    unsigned free_pages = 0;

    if (result == 0 || page_pool.base == 0)
    {
         return 0;
    }

    for (unsigned slot = 0; slot < MEMORY_POOL_PAGES; ++slot)
    {
        unsigned mask = 1u << slot; //1 bit at a time

        if ((page_pool.allocated & mask) == 0)
        {
            ++free_pages;
        }
    }

    result->base = page_pool.base;
    result->free_pages = free_pages;
    return 1;
}
#endif

/* Claim the first free pool page, returning its physical address or zero. */
uint64_t memory_allocate_page(void)
{
    if (page_pool.base == 0)
    {
        return 0;
    }

    for (unsigned slot = 0; slot < MEMORY_POOL_PAGES; ++slot)
    {
        uint8_t mask = (uint8_t)(1u << slot);

        if ((page_pool.allocated & mask) != 0)
        {
            continue;
        }

        page_pool.allocated |= mask;
        return page_pool.base + (uint64_t)slot * MEMORY_PAGE_SIZE;
    }
    return 0;
}

/* Release an allocated pool page by its physical starting address. */
int memory_release_page(uint64_t address)
{
    if (page_pool.base == 0 || address < page_pool.base)
    {
        return 0;
    }

    uint64_t offset = address - page_pool.base;

    if (offset >= MEMORY_POOL_BYTES || offset % MEMORY_PAGE_SIZE != 0)
    {
        return 0;
    }

    unsigned slot = (unsigned)(offset / MEMORY_PAGE_SIZE);
    uint8_t mask = (uint8_t)(1u << slot);

    if ((page_pool.allocated & mask) == 0)
    {
        return 0;
    }

    page_pool.allocated &= (uint8_t)~mask;
    return 1;
}

#ifdef OPUS_TEST_MEMMAP
/* Check that the first two allocated pool pages hold independent bytes. */
int memory_check_page_writes(void)
{
    const struct limine_hhdm_response *map = hhdm_request.response;

    if (map == 0 || page_pool.base == 0 ||
        (page_pool.allocated & 0x03u) != 0x03u)
    {
        return 0;
    }

    uint64_t second_phys = page_pool.base + MEMORY_PAGE_SIZE;
    volatile uint8_t *first =
        (volatile uint8_t *)(uintptr_t)(map->offset + page_pool.base);
    volatile uint8_t *second =
        (volatile uint8_t *)(uintptr_t)(map->offset + second_phys);

    uint8_t saved_first = *first;
    uint8_t saved_second = *second;

    *first = 0x5a;
    *second = 0xa5;

    uint8_t observed_first = *first;
    uint8_t observed_second = *second;

    *first = saved_first;
    *second = saved_second;

    return observed_first == 0x5a && observed_second == 0xa5;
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

/* Return the number of bytes currently allocated from the pool. */
uint64_t memory_allocated_bytes(void)
{
    unsigned allocated_pages = 0;

    for (unsigned slot = 0; slot < MEMORY_POOL_PAGES; ++slot)
    {
        unsigned mask = 1u << slot;

        if ((page_pool.allocated & mask) != 0)
        {
            ++allocated_pages;
        }
    }

    return (uint64_t)allocated_pages * MEMORY_PAGE_SIZE;
}
