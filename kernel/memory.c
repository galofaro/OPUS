#include <limine.h>
#include <stdint.h>
#include "memory.h"

enum
{
    MEMORY_PAGE_SIZE = 4096,
    OBJECT_SLOT_BYTES = 32,
    OBJECT_ALIGNMENT = 16,
    OBJECT_SLOTS_PER_PAGE = MEMORY_PAGE_SIZE / OBJECT_SLOT_BYTES,
    OBJECT_BITMAP_BYTES = (OBJECT_SLOTS_PER_PAGE + 7) / 8,
    MEMORY_POOL_PAGES = 8,
    MEMORY_POOL_BYTES = MEMORY_POOL_PAGES * MEMORY_PAGE_SIZE,
    KERNEL_STACK_SIZE = 64 * 1024
};

_Static_assert(OBJECT_SLOT_BYTES % OBJECT_ALIGNMENT == 0,
        "Object slot size must preserve alignment");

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

/* Each set bit marks one occupied 32-byte slot in the object page. */
static uint8_t object_slots_used[OBJECT_BITMAP_BYTES];

/* PHysical address of the object page, or zero before its first claim. */
static uint64_t object_page_phys;

/* Claim the first free slot, or OBJECT_SLOTS_PER_PAGE if all are used. */
static unsigned claim_free_object_slot(void)
{
    for (unsigned slot = 0; slot < OBJECT_SLOTS_PER_PAGE; ++slot)
    {
        unsigned byte_index = slot / 8;
        unsigned mask = 1u << (slot % 8);

        if ((object_slots_used[byte_index] & mask) == 0)
        {
            object_slots_used[byte_index] |= mask;
            return slot;
        }
    }

    return OBJECT_SLOTS_PER_PAGE;
}

/* Ask Limine for the physical memory ranges used by the F2a inventory. */
__attribute__((used, section(".limine_requests")))
static volatile struct limine_memmap_request memmap_request = 
{
    .id = LIMINE_MEMMAP_REQUEST_ID,
    .revision = 0,
    .response = 0,
};

/* Ask Limine for the direct-map offset used to access physical RAM. */
__attribute__((used, section(".limine_requests")))
static volatile struct limine_hhdm_request hhdm_request = 
{
    .id = LIMINE_HHDM_REQUEST_ID,
    .revision = 0,
    .response = 0,
};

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

/* Get the object page's kernel address, claiming the page on first use. */
static uint8_t *get_object_page(void)
{
    uint64_t offset;

    if (!memory_read_direct_map_offset(&offset))
    {
        return 0;
    }

    if (object_page_phys == 0)
    {
        object_page_phys = memory_allocate_page();
        if (object_page_phys == 0)
        {
            return 0;
        }
    }

    return (uint8_t *)(uintptr_t)(offset + object_page_phys);
}

/* Allocate 1 to 32 bytes with 16-byte alignment, or return zero on failure. */
void *memory_allocate_object(size_t bytes)
{
    if (bytes == 0 || bytes > OBJECT_SLOT_BYTES)
    {
        return 0;
    }

    uint8_t *page = get_object_page();
    if (page == 0)
    {
        return 0;
    }

    unsigned slot = claim_free_object_slot();
    if (slot == OBJECT_SLOTS_PER_PAGE)
    {
        return 0;
    }

    return page + slot * OBJECT_SLOT_BYTES;
}

/* Release a live object by its starting pointer and return 1 on success. */
int memory_release_object(void *object)
{
    if (object == 0 || object_page_phys == 0)
    {
        return 0;
    }

    uintptr_t base = (uintptr_t)get_object_page();
    uintptr_t address = (uintptr_t)object;
    if (base == 0 || address < base)
    {
        return 0;
    }

    uintptr_t offset = address - base;
    if (offset >= MEMORY_PAGE_SIZE || offset % OBJECT_SLOT_BYTES != 0)
    {
        return 0;
    }

    unsigned slot = (unsigned)(offset / OBJECT_SLOT_BYTES);
    unsigned byte_index = slot / 8;
    uint8_t mask = (uint8_t)(1u << (slot % 8));

    if ((object_slots_used[byte_index] & mask) == 0)
    {
        return 0;
    }

    object_slots_used[byte_index] &= (uint8_t)~mask;
    return 1;
}

/* Release an allocated pool page by its physical starting address. */
int memory_release_page(uint64_t address)
{
    if (page_pool.base == 0 || address < page_pool.base  || 
        address == object_page_phys)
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
/* Fill the requested bytes of a test object with one pattern. */
static void fill_object_pattern(volatile uint8_t *object, size_t bytes,
                                uint8_t pattern)
{
    for (size_t i = 0; i < bytes; ++i)
    {
        object[i] = pattern;
    }
}

/* Check that every requested byte still holds the expected pattern. */
static int object_pattern_matches(const volatile uint8_t *object,
                                  size_t bytes, uint8_t pattern)
{
    for (size_t i = 0; i < bytes; ++i)
    {
        if (object[i] != pattern)
        {
            return 0;
        }
    }

    return 1;
}

/* Reuse a released slot and verify the neighboring object stays intact. */
static int check_object_reuse(uintptr_t released_address, uint8_t *second,
                              size_t second_bytes)
{
    uint8_t *replacement = memory_allocate_object(OBJECT_SLOT_BYTES);
    if (replacement == 0 || replacement == second)
    {
        return 0;
    }

    int passed = (uintptr_t)replacement == released_address;
    if (passed)
    {
        fill_object_pattern(replacement, OBJECT_SLOT_BYTES, 0x3c);
        passed = object_pattern_matches(replacement, OBJECT_SLOT_BYTES, 0x3c)
              && object_pattern_matches(second, second_bytes, 0x5a);
    }

    int released = memory_release_object(replacement);
    return passed && released;
}

/* Check that two live objects are aligned and hold independent patterns. */
int memory_check_objects(void)
{
    enum
    {
        FIRST_BYTES = 12,
        SECOND_BYTES = 24
    };

    uint8_t *first = memory_allocate_object(FIRST_BYTES);
    if (first == 0)
    {
        return 0;
    }

    uint8_t *second = memory_allocate_object(SECOND_BYTES);
    if (second == 0 || second == first)
    {
        (void)memory_release_object(first);
        return 0;
    }

    int passed = (uintptr_t)first % OBJECT_ALIGNMENT == 0 &&
                 (uintptr_t)second % OBJECT_ALIGNMENT == 0;

    if (passed)
    {
        fill_object_pattern(first, FIRST_BYTES, 0xa5);
        fill_object_pattern(second, SECOND_BYTES, 0x5a);
        passed = object_pattern_matches(first, FIRST_BYTES, 0xa5) &&
                 object_pattern_matches(second, SECOND_BYTES, 0x5a);
    }

    uintptr_t first_address = (uintptr_t)first;
    int released_first = memory_release_object(first);
    int reused = passed && released_first &&
                 check_object_reuse(first_address, second, SECOND_BYTES);

    int released_second = memory_release_object(second);
    return reused && released_second;
}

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
