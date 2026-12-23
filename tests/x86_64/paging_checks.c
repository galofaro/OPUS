#include "paging_checks.h"
#include "paging_access.h"

/**
 * paging_checks_root_entry() - Inspect the root entry for the test address
 *
 * @buffer: Empty reply buffer
 *
 * Return: Formatted entry or an error message.
 */
const char *paging_checks_root_entry(struct format_buffer *buffer)
{
    uint64_t entry;

    if (!paging_read_root_entry(&entry))
    {
        return "PML4 ENTRY UNAVAILABLE";
    }

    char *reply = buffer->next;
    format_text(buffer, "PML4 ENTRY ");
    format_decimal(buffer, entry);
    return reply;
}

/**
 * paging_checks_map() - Attach the scratch page
 *
 * @buffer: Empty reply buffer
 *
 * Return: Physical address report or a mapping failure.
 */
const char *paging_checks_map(struct format_buffer *buffer)
{
    uint64_t data_phys = paging_map_scratch_page();

    if (data_phys == 0)
    {
        return "MAPTEST FAILED";
    }

    char *reply = buffer->next;
    format_text(buffer, "DATA FRAME PHYS ");
    format_decimal(buffer, data_phys);
    return reply;
}

/**
 * paging_checks_pattern() - Write and read two complementary patterns
 *
 * Return: Verification result, including refusal without an owned mapping.
 */
const char *paging_checks_pattern(void)
{
    uintptr_t address = paging_scratch_address();
    if (!address)
    {
        return "PATTERN UNVERIFIED";
    }

    volatile uint64_t *word = (volatile uint64_t *)address;
    const uint64_t pattern = UINT64_C(0x1122334455667788);

    *word = ~pattern;
    if (*word != ~pattern)
    {
        return "PATTERN UNVERIFIED";
    }

    *word = pattern;
    return *word == pattern ? "PATTERN VERIFIED" : "PATTERN UNVERIFIED";
}

/**
 * paging_checks_unmap() - Detach the scratch page and release its frames
 *
 * Return: Description of the cleanup result.
 */
const char *paging_checks_unmap(void)
{
    switch (paging_unmap_scratch_page())
    {
        case PAGING_UNMAP_OK:
            return "TEST PAGE UNMAPPED AND FRAMES RELEASED";
        case PAGING_UNMAP_INACTIVE:
            return "NO TEST FRAMES HELD";
        case PAGING_UNMAP_ROOT_CHANGED:
            return "DETACH FAILED - FRAMES RETAINED";
        case PAGING_UNMAP_RELEASE_FAILED:
            return "FRAME RELEASE INCOMPLETE";
    }
    return "UNMAPTEST FAILED";
}
