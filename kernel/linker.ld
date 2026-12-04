ENTRY(kernel_entry)

SECTIONS
{
    /* Virtual address in the upper 2 GiB, for our planned x86-64 loader. */
    . = 0xffffffff80000000;
    kernel_image_start = .;

    .text : { *(.text .text.*) }
    .limine_requests ALIGN(4096) : {
	KEEP(*(.limine_requests_start))
	KEEP(*(.limine_requests))
	KEEP(*(.limine_requests_end))
    }
    .rodata ALIGN(4096) : { *(.rodata .rodata.*) }
    .data ALIGN(4096) : { *(.data .data.*) }
    .bss ALIGN(4096) : { *(.bss .bss.*) *(COMMON) }

    kernel_image_end = .;
}
