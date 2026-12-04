#include <limine.h>
#include <stdint.h>
#include "memory.h"

enum
{
    MEMORY_PAGE_SIZE = 4096,
    KERNEL_STACK_SIZE = 64 * 1024
};

extern char kernel_image_start[];
extern char kernel_image_end[];

/* Ask Limine for a known stack reservation for memory accounting. */
__attribute__((used, section(".limine_requests")))
static volatile struct limine_stack_size_request stack_size_request = {
    .id = LIMINE_STACK_SIZE_REQUEST_ID,
    .revision = 0,
    .response = 0,
    .stack_size = KERNEL_STACK_SIZE,
};

/* Initialize memory accounting when the boot request succeeded. */
int memory_init(void)
{
    return stack_size_request.response != 0;
}

/* Return the page-rounded kernel image size in bytes. */
uint64_t memory_kernel_bytes(void)
{
    uint64_t byte_count =
        (uint64_t)(uintptr_t)kernel_image_end
        - (uint64_t)(uintptr_t)kernel_image_start;
    uint64_t page_mask = MEMORY_PAGE_SIZE - 1;

    return (byte_count + page_mask) & ~page_mask;
}

/* Return the reserved boot stack size in bytes. */
uint64_t memory_stack_bytes(void)
{
    return KERNEL_STACK_SIZE;
}
