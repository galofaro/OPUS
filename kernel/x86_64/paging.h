#ifndef OPUS_PAGING_H
#define OPUS_PAGING_H

#include <stdint.h>

/* Temporarily map a device page for a boot-time register operation. */
int paging_visit_device(uint64_t physical, int (*visit)(uintptr_t));

#ifdef OPUS_TEST_PAGING
/* Read the active PML4 entry for the temporary address */
int paging_read_root_entry(uint64_t *result);

/* Map the scratch page and return its physical address, or zero on failure. */
uint64_t paging_map_scratch_page(void);

/* Return the virtual address of the attached scratch page or zero. */
uintptr_t paging_scratch_address(void);

enum paging_unmap_result
{
    PAGING_UNMAP_OK,
    PAGING_UNMAP_INACTIVE,
    PAGING_UNMAP_ROOT_CHANGED,
    PAGING_UNMAP_RELEASE_FAILED
};

/* Detach the scratch mapping and return its frames to the physical pool. */
enum paging_unmap_result paging_unmap_scratch_page(void);
#endif

#endif
