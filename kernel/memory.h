#ifndef OPUS_MEMORY_H
#define OPUS_MEMORY_H

#include <stdint.h>

/* Initialize memory accounting when the boot request succeeded. */
int memory_init(void);

/* Return the page-rounded kernel image size in bytes. */
uint64_t memory_kernel_bytes(void);

/* Return the reserved boot stack size in bytes. */
uint64_t memory_stack_bytes(void);

#endif
