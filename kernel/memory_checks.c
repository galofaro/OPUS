#include "memory.h"

#ifdef OPUS_TEST_MEMMAP
enum
{
    REPLACEMENT_BYTES = 32,
    EXPECTED_ALIGNMENT = 16,
    FULL_POOL_SLOTS = 128,
    FULL_OBJECT_BYTES = 32,
    BACKING_PAGE_BYTES = 4096
};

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

/* Compare both allocator records with the expected state of one page. */
static int object_counts_match(unsigned live_slots)
{
    return memory_live_object_count() == live_slots &&
           memory_allocated_bytes() == BACKING_PAGE_BYTES;
}

/* Try one more valid request while all slots are occupied. */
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

/* Fill the object pool and verify that one more request fails cleanly. */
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

#endif
