#include "paging.h"
#include "memory.h"

static const uint64_t temporary_address = UINT64_C(0xffffc00000000000);
static const uint64_t table_flags = UINT64_C(3); /* Present, writable. */

/* Locate the temporary slot in the active four-level root. */
static uint64_t *temporary_root_slot(void)
{
    uint64_t direct_map_offset;

    if (!memory_read_direct_map_offset(&direct_map_offset))
    {
        return 0;
    }

    const uint64_t la57_mask = UINT64_C(1) << 12;
    uint64_t cr4;

    __asm__ volatile ("mov %%cr4, %0" : "=r"(cr4));

    if ((cr4 & la57_mask) != 0)
    {
        return 0;
    }

    uint64_t cr3;

    __asm__ volatile ("mov %%cr3, %0" : "=r"(cr3));

    const uint64_t root_phys = cr3 & UINT64_C(0x000ffffffffff000);
    uint64_t *root = (uint64_t *)(uintptr_t)(direct_map_offset + root_phys);
    const uint64_t index = (temporary_address >> 39) & UINT64_C(0x1ff);

    return &root[index];
}

#ifdef OPUS_TEST_PAGING
/* Read the active PML4 entry for the F3a test address. */
int paging_read_test_root_entry(uint64_t *result)
{
    if (result == 0)
    {
        return 0;
    }

    uint64_t *slot = temporary_root_slot();
    if (slot == 0)
    {
        return 0;
    }

    *result = *slot;
    return 1;
}
#endif

enum
{
    PDPT_FRAME,
    PD_FRAME,
    PT_FRAME,
    TABLE_FRAME_COUNT,
    DATA_FRAME = TABLE_FRAME_COUNT,
    FRAME_COUNT
};

/* Store each claimed physical address and return how many were claimed. */
static unsigned claim_frames(uint64_t *frames, unsigned count)
{
    unsigned claimed = 0;

    while (claimed < count)
    {
        uint64_t address = memory_allocate_page();

        if (address == 0)
        {
            break;
        }

        frames[claimed] = address;
        ++claimed;
    }

    return claimed;
}

/* Release claimed frames in reverse order and return the remaining count. */
static unsigned release_frames(const uint64_t *frames, unsigned claimed)
{
    while (claimed > 0)
    {
        if (!memory_release_page(frames[claimed-1]))
        {
            break;
        }

        --claimed;
    }

    return claimed;
}

/* Clear every entry in a newly claimed, unlinked page-table frame. */
static void clear_page_table(uint64_t frame_phys, uint64_t direct_map_offset)
{
    uint64_t *table = (uint64_t *)(uintptr_t)(direct_map_offset + frame_phys);
    const unsigned entry_count = 4096 / sizeof(*table);

    for (unsigned i = 0; i < entry_count; ++i)
    {
        table[i] = 0;
    }
}

/* The temporary address has zero indices below the root. */
static void link_tables(const uint64_t *frames, uint64_t direct_map_offset,
                        uint64_t leaf)
{
    uint64_t *pt = (uint64_t *)(uintptr_t)
        (direct_map_offset + frames[PT_FRAME]);
    uint64_t *pd = (uint64_t *)(uintptr_t)
        (direct_map_offset + frames[PD_FRAME]);
    uint64_t *pdpt = (uint64_t *)(uintptr_t)
        (direct_map_offset + frames[PDPT_FRAME]);

    pt[0] = leaf;
    pd[0] = frames[PT_FRAME] | table_flags;
    pdpt[0] = frames[PD_FRAME] | table_flags;
}

/* Attach the prepared PDPT only if the active root slot is empty. */
static int attach_pdpt(uint64_t pdpt_phys)
{
    uint64_t *slot = temporary_root_slot();
    uint64_t expected = 0;
    const uint64_t entry = pdpt_phys | table_flags;

    if (slot == 0)
    {
        return 0;
    }

    if (!__atomic_compare_exchange_n(slot, &expected, entry, 0,
                                     __ATOMIC_RELEASE, __ATOMIC_RELAXED))
    {
        return 0;
    }

    __asm__ volatile ("invlpg (%0)" : : "r"(temporary_address) : "memory");
    return 1;
}

/* Clear only our root entry, then invalidate the temporary address. */
static int detach_pdpt(uint64_t pdpt_phys)
{
    uint64_t *slot = temporary_root_slot();
    if (slot == 0)
    {
        return 0;
    }

    /* A page walk can set the accessed bit in the PML4 entry we installed. */
    const uint64_t accessed = UINT64_C(1) << 5;
    const uint64_t owned_entry = pdpt_phys | table_flags;
    uint64_t expected = __atomic_load_n(slot, __ATOMIC_ACQUIRE);
    if ((expected & ~accessed) != owned_entry)
    {
        return 0;
    }

    if (!__atomic_compare_exchange_n(slot, &expected, 0, 0,
                                     __ATOMIC_ACQ_REL, __ATOMIC_RELAXED))
    {
        return 0;
    }

    __asm__ volatile ("invlpg (%0)" : : "r"(temporary_address) : "memory");
    return 1;
}

/* Share one temporary slot between early device setup and F3a.
 * Only the test mapping owns its leaf page. */
static int prepare_tables(uint64_t *frames, unsigned *held, uint64_t offset,
                          uint64_t device)
{
    unsigned count = device ? TABLE_FRAME_COUNT : FRAME_COUNT;
    *held = claim_frames(frames, count);
    if (*held != count)
    {
        *held = release_frames(frames, *held);
        return 0;
    }

    clear_page_table(frames[PDPT_FRAME], offset);
    clear_page_table(frames[PD_FRAME], offset);
    clear_page_table(frames[PT_FRAME], offset);

    /* PCD and PWT select the uncached entry in the standard x86 PAT. */
    const uint64_t uncached = (1u << 4) | (1u << 3);
    uint64_t leaf = device ? device | uncached : frames[DATA_FRAME];
    link_tables(frames, offset, leaf | table_flags);
    return 1;
}

/* Borrow three paging frames during single-CPU boot, with IF clear. */
int paging_visit_device(uint64_t physical, int (*visit)(uintptr_t))
{
    uint64_t offset;
    uint64_t frames[FRAME_COUNT];
    unsigned held;
    if (!physical || (physical & 0xfff) || !visit ||
        !memory_read_direct_map_offset(&offset) ||
        !prepare_tables(frames, &held, offset, physical))
    {
        return 0;
    }

    int result = 0;
    if (attach_pdpt(frames[PDPT_FRAME]))
    {
        result = visit(temporary_address);
        if (!detach_pdpt(frames[PDPT_FRAME]))
        {
            /* Never recycle tables that could still be attached. */
            return 0;
        }
    }
    return release_frames(frames, held) == 0 && result;
}

#ifdef OPUS_TEST_PAGING
/* Keep ownership of the frames across shell commands. */
static uint64_t test_frames[FRAME_COUNT];
static unsigned held_test_frames;
static int test_page_attached;

/* Map the test page and return its physical address, or zero on failure. */
uint64_t paging_map_test_page(void)
{
    uint64_t root_entry;
    uint64_t direct_map_offset;

    if (held_test_frames != 0)
    {
        return 0;
    }

    if (!paging_read_test_root_entry(&root_entry) || root_entry != 0)
    {
        return 0;
    }

    if (!memory_read_direct_map_offset(&direct_map_offset))
    {
        return 0;
    }

    if (!prepare_tables(test_frames, &held_test_frames, direct_map_offset, 0))
    {
        return 0;
    }

    if (!attach_pdpt(test_frames[PDPT_FRAME]))
    {
        held_test_frames = release_frames(test_frames, held_test_frames);
        return 0;
    }

    test_page_attached = 1;
    return test_frames[DATA_FRAME];
}

/* Write and read back two patterns through the attached test page. */
int paging_check_test_pattern(void)
{
    if (!test_page_attached)
    {
        return 0;
    }

    volatile uint64_t *word = (volatile uint64_t *)(uintptr_t)temporary_address;
    const uint64_t pattern = UINT64_C(0x1122334455667788);

    *word = ~pattern;
    if (*word != ~pattern)
    {
        return 0;
    }

    *word = pattern;
    return *word == pattern;
}

/* Detach the test mapping and return its frames to the physical pool. */
enum paging_unmap_result paging_unmap_test_page(void)
{
    if (held_test_frames == 0)
    {
        return PAGING_UNMAP_INACTIVE;
    }

    if (test_page_attached && !detach_pdpt(test_frames[PDPT_FRAME]))
    {
        return PAGING_UNMAP_ROOT_CHANGED;
    }

    test_page_attached = 0;
    held_test_frames = release_frames(test_frames, held_test_frames);
    if (held_test_frames != 0)
    {
        return PAGING_UNMAP_RELEASE_FAILED;
    }

    return PAGING_UNMAP_OK;
}
#endif
