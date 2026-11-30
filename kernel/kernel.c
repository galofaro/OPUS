#include <limine.h>
#include "keyboard.h"
#include "display.h"

/* The linker places out requests between these markers so Limine can find 
 * them at boot. */
__attribute__((used, section(".limine_requests_start")))
static volatile uint64_t requests_start[]= LIMINE_REQUESTS_START_MARKER;

__attribute__((used, section(".limine_requests")))
static volatile uint64_t base_revision[] = LIMINE_BASE_REVISION(6);

__attribute__((used, section(".limine_requests_end")))
static volatile uint64_t requests_end[] = LIMINE_REQUESTS_END_MARKER;

static void draw_boot_mark(void)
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
	const unsigned advance = 12;
	const unsigned length = sizeof(invocation) - 1;

	if (display_width() < text_x + length * advance) {
		return;
	}
	
	for (unsigned i = 0; i < length; ++i){
		unsigned char ch = (unsigned char)invocation[i];
		display_draw_char(ch, text_x + i * advance, 32);
	}

	display_draw_char('>', text_x, 56);

	/*reserve one cell for the prompt and one for the space after it */
	const unsigned input_x = text_x + 2 * advance;
	const unsigned columns = (display_width() - input_x) / advance;
	unsigned column = 0;
	
	char command[32]; //keep one byte free for the zero that marks
	command[0] = '\0'; //the end of a C string. 
	
	for (;;) {
		unsigned char ch = keyboard_read_char();

	/*Echo the stored line before adding command handling */
	if (ch == '\n')
	{
		if (display_height() >= 94){
			for (unsigned i = 0; command[i] != '\0'; ++i){
				unsigned char letter = 
					(unsigned char)command[i];
				display_draw_char(letter, 
						input_x + i * advance, 80);
			}
		}
		return;
	}

       if (ch == '\b')
       {
	       if (column > 0)
	       {
		       --column;
		       command[column] = '\0';
		       display_clear_cell(input_x + column * advance, 56);
	       }
	       continue;
       }

	/* At the right edge, keep reading keys so Backspace and Enter 
	 * still work. */
	if (column < columns && column < sizeof(command) - 1){
		command[column] = (char)ch;
		display_draw_char(ch, input_x + column * advance, 56);
		++column;
		command[column] = '\0';
	}
    }
	
}

/* The loader will enter here in x86-64 kernel mode with a usable stack. */
_Noreturn void kernel_entry(void)
{
    __asm__ volatile ("cli");
    draw_boot_mark();

    for (;;) {
        __asm__ volatile ("hlt");
    }
}
