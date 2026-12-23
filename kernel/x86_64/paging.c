#include "paging.h"
#ifdef OPUS_TEST_PAGING
#include "paging_access.h"
#endif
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
/**
 * paging_read_root_entry() - Inspect the temporary PML4 slot
 *
 * @result: Destination for the entry value
 *
 * Return: One on success, zero if the slot or destination is unavailable.
 */
int paging_read_root_entry(uint64_t *result)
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

/**
 * owns_root_entry() - Compare the installed entry with our table
 *
 * @entry:     Current PML4 entry
 * @pdpt_phys: Physical address of the table we attached
 *
 * Return: One for a match, ignoring the accessed bit set by a page walk.
 */
static int owns_root_entry(uint64_t entry, uint64_t pdpt_phys)
{
    const uint64_t accessed = UINT64_C(1) << 5;
    return (entry & ~accessed) == (pdpt_phys | table_flags);
}

/* Clear only our root entry, then invalidate the temporary address. */
static int detach_pdpt(uint64_t pdpt_phys)
{
    uint64_t *slot = temporary_root_slot();
    if (slot == 0)
    {
        return 0;
    }

    uint64_t expected = __atomic_load_n(slot, __ATOMIC_ACQUIRE);
    if (!owns_root_entry(expected, pdpt_phys))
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

/* Share one temporary slot between early device setup and scratch mappings.
 * Only the scratch mapping owns its leaf page. */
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
/* Keep ownership of the frames until the scratch mapping is released. */
static uint64_t scratch_frames[FRAME_COUNT];
static unsigned scratch_count;
static int scratch_attached;

/**
 * paging_map_scratch_page() - Attach a scratch page to the temporary slot
 *
 * Return: Physical data frame address, or zero on failure.
 */
uint64_t paging_map_scratch_page(void)
{
    uint64_t root_entry;
    uint64_t direct_map_offset;

    if (scratch_count != 0)
    {
        return 0;
    }

    if (!paging_read_root_entry(&root_entry) || root_entry != 0)
    {
        return 0;
    }

    if (!memory_read_direct_map_offset(&direct_map_offset))
    {
        return 0;
    }

    if (!prepare_tables(scratch_frames, &scratch_count, direct_map_offset, 0))
    {
        return 0;
    }

    if (!attach_pdpt(scratch_frames[PDPT_FRAME]))
    {
        scratch_count = release_frames(scratch_frames, scratch_count);
        return 0;
    }

    scratch_attached = 1;
    return scratch_frames[DATA_FRAME];
}

/**
 * paging_scratch_address() - Locate the attached scratch page
 *
 * Return: Virtual address while our root entry is installed, zero otherwise.
 */
uintptr_t paging_scratch_address(void)
{
    uint64_t entry;
    if (!scratch_attached || !paging_read_root_entry(&entry) ||
        !owns_root_entry(entry, scratch_frames[PDPT_FRAME]))
    {
        return 0;
    }
    return temporary_address;
}

/**
 * paging_unmap_scratch_page() - Detach before returning the frames
 *
 * Return: Cleanup status. Retain any unreleased frames for a retry.
 */
enum paging_unmap_result paging_unmap_scratch_page(void)
{
    if (scratch_count == 0)
    {
        return PAGING_UNMAP_INACTIVE;
    }

    if (scratch_attached && !detach_pdpt(scratch_frames[PDPT_FRAME]))
    {
        return PAGING_UNMAP_ROOT_CHANGED;
    }

    scratch_attached = 0;
    scratch_count = release_frames(scratch_frames, scratch_count);
    if (scratch_count != 0)
    {
        return PAGING_UNMAP_RELEASE_FAILED;
    }

    return PAGING_UNMAP_OK;
}
#endif
