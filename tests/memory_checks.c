#include "memory_checks.h"
#include "memory.h"
#include "memory_access.h"
#include <limine.h>

/* Only ALLOC and FREE change this record. Zero marks an unused slot. */
static uint64_t claims[MEMORY_POOL_PAGES];

/**
 * find_claim() - Locate a diagnostic claim or an unused slot
 *
 * @address: Physical page address, or zero to find a free slot
 *
 * Return: Matching slot or null.
 */
static uint64_t *find_claim(uint64_t address)
{
    for (unsigned i = 0; i < MEMORY_POOL_PAGES; ++i)
    {
        if (claims[i] == address)
        {
            return &claims[i];
        }
    }
    return 0;
}

/**
 * memory_checks_claim_page() - Reserve one page for shell experiments
 *
 * Return: Physical page address, or zero on exhaustion.
 */
uint64_t memory_checks_claim_page(void)
{
    uint64_t *slot = find_claim(0);
    if (!slot)
    {
        return 0;
    }

    *slot = memory_allocate_page();
    return *slot;
}

/**
 * memory_checks_release_page() - Return one ALLOC page to the pool
 *
 * @address: Physical address supplied to FREE
 *
 * Return: One on successful release, zero with ownership unchanged otherwise.
 */
int memory_checks_release_page(uint64_t address)
{
    uint64_t *slot = find_claim(address);
    if (!address || !slot || !memory_release_page(address))
    {
        return 0;
    }

    *slot = 0;
    return 1;
}

/**
 * memory_check_page_writes() - Test the first two pool pages and restore them
 *
 * Return: One for independent writes, zero for missing claims or a mismatch.
 */
int memory_check_page_writes(void)
{
    struct memory_pool_status pool;
    uint64_t offset;

    if (!memory_read_pool_status(&pool) || !find_claim(pool.base) ||
        !find_claim(pool.base + MEMORY_PAGE_SIZE) ||
        !memory_read_direct_map_offset(&offset))
    {
        return 0;
    }

    uintptr_t base = (uintptr_t)(offset + pool.base);
    volatile uint8_t *first = (volatile uint8_t *)base;
    volatile uint8_t *second = (volatile uint8_t *)(base + MEMORY_PAGE_SIZE);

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

/**
 * memory_count_inventory() - Count usable bytes and whole candidate pages
 *
 * @result: Totals to fill after validating the complete boot map
 *
 * Return: One on success, zero for invalid input, ranges or overflow.
 */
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

enum
{
    REPLACEMENT_BYTES = 32,
    EXPECTED_ALIGNMENT = 16,
    FULL_POOL_SLOTS = 128,
    FULL_OBJECT_BYTES = 32,
    BACKING_PAGE_BYTES = 4096
};

/**
 * fill_object_pattern() - Fill a live object with one byte value
 *
 * @object:  Start of the allocated slot
 * @bytes:   Requested object length in bytes
 * @pattern: Value to write
 */
static void fill_object_pattern(volatile uint8_t *object, size_t bytes,
                                uint8_t pattern)
{
    for (size_t i = 0; i < bytes; ++i)
    {
        object[i] = pattern;
    }
}

/**
 * object_pattern_matches() - Check each byte of an object
 *
 * @object:  Start of the allocated slot
 * @bytes:   Requested object length in bytes
 * @pattern: Expected byte value
 *
 * Return: One if every byte matches, zero otherwise.
 */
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

/**
 * check_object_reuse() - Reuse a slot without disturbing its neighbor
 *
 * @released_address: Address of the slot just released
 * @second:           Neighbor that must retain its pattern
 * @second_bytes:     Length of the neighbor in bytes
 *
 * Return: One if reuse, both patterns and release succeed, zero otherwise.
 */
static int check_object_reuse(uintptr_t released_address, uint8_t *second,
                              size_t second_bytes)
{
    uint8_t *replacement = memory_allocate_object(REPLACEMENT_BYTES);
    if (replacement == 0 || replacement == second)
    {
        return 0;
    }

    int passed = (uintptr_t)replacement == released_address;
    if (passed)
    {
        fill_object_pattern(replacement, REPLACEMENT_BYTES, 0x3c);
        passed = object_pattern_matches(replacement, REPLACEMENT_BYTES, 0x3c)
              && object_pattern_matches(second, second_bytes, 0x5a);
    }

    int released = memory_release_object(replacement);
    return passed && released;
}

/**
 * memory_check_objects() - Check alignment, independent writes and reuse
 *
 * Return: One if the checks and both releases succeed, zero otherwise.
 */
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

    int passed = (uintptr_t)first % EXPECTED_ALIGNMENT == 0 &&
                 (uintptr_t)second % EXPECTED_ALIGNMENT == 0;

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

/**
 * object_counts_match() - Check occupancy and backing page accounting
 *
 * @live_slots: Number of slots expected to be in use
 *
 * Return: One if the count matches and only the object page is allocated.
 */
static int object_counts_match(unsigned live_slots)
{
    return memory_live_object_count() == live_slots &&
           memory_allocated_bytes() == BACKING_PAGE_BYTES;
}

/**
 * check_full_pool_request() - Attempt one allocation beyond capacity
 *
 * Return: One if the request fails and allocation counts stay unchanged.
 */
static int check_full_pool_request(void)
{
    if (!object_counts_match(FULL_POOL_SLOTS))
    {
        return 0;
    }

    uint8_t *extra = memory_allocate_object(FULL_OBJECT_BYTES);
    int counts_intact = object_counts_match(FULL_POOL_SLOTS);
    if (extra != 0)
    {
        (void)memory_release_object(extra);
        return 0;
    }

    return counts_intact;
}

/**
 * memory_check_object_exhaustion() - Fill and drain the object pool
 *
 * Run with no other pages in use. The allocator retains its backing page.
 *
 * Return: One for clean exhaustion, intact contents and successful cleanup.
 */
int memory_check_object_exhaustion(void)
{
    uint8_t *objects[FULL_POOL_SLOTS];
    unsigned count = 0;

    if (memory_live_object_count() != 0)
    {
        return 0;
    }

    while (count < FULL_POOL_SLOTS)
    {
        objects[count] = memory_allocate_object(FULL_OBJECT_BYTES);
        if (objects[count] == 0)
        {
            break;
        }

        fill_object_pattern(objects[count], FULL_OBJECT_BYTES, (uint8_t)count);
        ++count;
    }

    int passed = count == FULL_POOL_SLOTS && check_full_pool_request();
    for (unsigned i = 0; i < count; ++i)
    {
        if (!object_pattern_matches(objects[i], FULL_OBJECT_BYTES, (uint8_t)i))
        {
            passed = 0;
        }
    }

    for (unsigned i = 0; i < count; ++i)
    {
        if (!memory_release_object(objects[i]))
        {
            passed = 0;
        }
    }

    return passed && object_counts_match(0);
}
