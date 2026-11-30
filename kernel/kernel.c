#include <limine.h>
#include "shell.h"
#include "display.h"

/* The linker places out requests between these markers so Limine can find 
 * them at boot. */
__attribute__((used, section(".limine_requests_start")))
static volatile uint64_t requests_start[]= LIMINE_REQUESTS_START_MARKER;

__attribute__((used, section(".limine_requests")))
static volatile uint64_t base_revision[] = LIMINE_BASE_REVISION(6);

__attribute__((used, section(".limine_requests_end")))
static volatile uint64_t requests_end[] = LIMINE_REQUESTS_END_MARKER;

static void start_console(void)
{
	/* Check the boot protocol and framebuffer format before writting
	 * any pixels */
	if(!LIMINE_BASE_REVISION_SUPPORTED(base_revision)){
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
	}
	
	shell_run_once(text_x);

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
