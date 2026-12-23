#ifndef OPUS_PAGING_H
#define OPUS_PAGING_H

#include <stdint.h>

/* Temporarily map a device page for a boot-time register operation. */
int paging_visit_device(uint64_t physical, int (*visit)(uintptr_t));

#endif
