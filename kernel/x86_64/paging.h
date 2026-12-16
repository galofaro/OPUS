#ifndef OPUS_PAGING_H
#define OPUS_PAGING_H

#include <stdint.h>

/* Temporarily map a device page for a boot-time register operation. */
int paging_visit_device(uint64_t physical, int (*visit)(uintptr_t));

#ifdef OPUS_TEST_PAGING
/* Read the active PML4 entry for the F3a test address */
int paging_read_test_root_entry(uint64_t *result);

/* Map the test page and return its physical address, or zero on failure. */
uint64_t paging_map_test_page(void);

/* Write and read back two patterns through the attached test page. */
int paging_check_test_pattern(void);

enum paging_unmap_result
{
    PAGING_UNMAP_OK,
    PAGING_UNMAP_INACTIVE,
    PAGING_UNMAP_ROOT_CHANGED,
    PAGING_UNMAP_RELEASE_FAILED
};

/* Detach the test mapping and return its frames to the physical pool. */
enum paging_unmap_result paging_unmap_test_page(void);
#endif

#endif
