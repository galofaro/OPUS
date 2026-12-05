#include <limine.h>
#include "shell.h"
#include "display.h"
#include "memory.h"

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
    
    /* Show printable ASCII in six rows for visual verification 
    enum
    {
        CHART_LEFT = 16,
        CHART_TOP = 16,
        CHART_COLUMNS = 16,
        CHART_ROWS = 6,
        CHART_ROW_STEP = 20
    };

    if (display_width() < CHART_LEFT + CHART_COLUMNS * DISPLAY_CELL_WIDTH ||
            display_height() < CHART_TOP + CHART_ROWS * CHART_ROW_STEP)
    {
        return;
    }

    for (unsigned code = 0x20; code <= 0x7e; ++code)
    {
        unsigned index = code - 0x20;
        unsigned x = CHART_LEFT + (index % CHART_COLUMNS) * DISPLAY_CELL_WIDTH;
        unsigned y = CHART_TOP + (index / CHART_COLUMNS) * CHART_ROW_STEP;

        display_draw_char((unsigned char)code, x, y);
    }*/
}

/* The loader will enter here in x86-64 kernel mode with a usable stack. */
_Noreturn void kernel_entry(void)
{
    __asm__ volatile ("cli");
    start_console();

    for (;;) {
        __asm__ volatile ("hlt");
    }
}
