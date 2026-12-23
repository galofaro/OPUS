#ifndef OPUS_PAGING_CHECKS_H
#define OPUS_PAGING_CHECKS_H

#include "format.h"

/* Report the temporary root entry. */
const char *paging_checks_root_entry(struct format_buffer *buffer);

/* Map a scratch page and report its physical address. */
const char *paging_checks_map(struct format_buffer *buffer);

/* Write and read two patterns through the mapping. */
const char *paging_checks_pattern(void);

/* Report detachment and frame release. */
const char *paging_checks_unmap(void);

#endif
