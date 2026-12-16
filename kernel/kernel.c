#include <limine.h>
#include "shell.h"
#include "display.h"
#include "memory.h"
#include "x86_64/exceptions.h"
#include "x86_64/pic.h"
#include "x86_64/pit.h"

enum
{
    INVOCATION_DELAY_ITERATIONS = 1000000
};

/* The linker places out requests between these markers so Limine can find 
 * them at boot. */
__attribute__((used, section(".limine_requests_start")))
static volatile uint64_t requests_start[]= LIMINE_REQUESTS_START_MARKER;

__attribute__((used, section(".limine_requests")))
static volatile uint64_t base_revision[] = LIMINE_BASE_REVISION(6);

__attribute__((used, section(".limine_requests_end")))
static volatile uint64_t requests_end[] = LIMINE_REQUESTS_END_MARKER;

static void invocation_delay(void)
{
    for (unsigned i = 0; i < INVOCATION_DELAY_ITERATIONS; ++i)
    {
        __asm__ volatile ("pause");
    }
}

static void start_console(void)
{
	/* Check the boot protocol and framebuffer format before writting
	 * any pixels */
	if(!LIMINE_BASE_REVISION_SUPPORTED(base_revision)){
		return;
	}

    if (!memory_init())
    {
        return;
    }

	if (!display_init())
	{
		return;
	}

    exceptions_init();
    pic_init();
    pit_init();
#ifdef OPUS_TEST_DF
    /* Reading the unmapped stack faults. Saving the page-fault frame
     * on that same page faults again, so the CPU must use IST1. */
    __asm__ volatile (
        "movabsq $0xffffc00000001000, %rsp\n\t"
        "opus_test_df_read:\n\t"
        "movb -8(%rsp), %al\n\t"
        "1: hlt\n\t"
        "jmp 1b"
    );
    __builtin_unreachable();
#endif
#ifdef OPUS_TEST_UNEXPECTED
    /* INT saves the address immediately after the instruction. */
    __asm__ volatile (
        "int $0xf0\n\t"
        "opus_test_unexpected_resume:\n\t"
        "nop"
        ::: "memory"
    );
#endif
#ifdef OPUS_TEST_UD2
    __asm__ volatile (
        "opus_test_ud2:\n\t"
        "ud2"
        ::: "memory"
    );
#endif

    /* Keep deliberate startup faults isolated from hardware interrupts. */
    if (pic_enable_timer())
    {
        __asm__ volatile ("sti" ::: "memory");
    }

    display_draw_cross(16, 32);

	static const char invocation[] = "Ora et Labora";
	const unsigned text_x = 32;
	const unsigned advance = DISPLAY_CELL_WIDTH;
	const unsigned length = sizeof(invocation) - 1;

	if (display_width() < text_x + length * advance) {
		return;
	}
	
	for (unsigned i = 0; i < length; ++i){
		unsigned char ch = (unsigned char)invocation[i];
		display_draw_char(ch, text_x + i * advance, 32);

        if (i + 1 < length)
        {
            invocation_delay();
        }
	}

    invocation_delay();

    for (unsigned flash = 0; flash < 3; ++flash)
    {
        for (unsigned i = 0; i < length; ++i)
        {
            display_clear_cell(text_x + i * advance, 32);
        }
        invocation_delay();

        for (unsigned i = 0; i< length; ++i)
        {
            unsigned char ch = (unsigned char)invocation[i];
            display_draw_char(ch, text_x + i * advance, 32);
        }

        invocation_delay();
        invocation_delay();
    }

    display_clear_screen();
    shell_run_once(16);
}

/* The loader will enter here in x86-64 kernel mode with a usable stack. */
_Noreturn void kernel_entry(void)
{
    __asm__ volatile ("cli");
    start_console();

    /* A failed console startup must not wake on every timer tick. */
    __asm__ volatile ("cli" ::: "memory");
    for (;;) {
        __asm__ volatile ("hlt");
    }
}
