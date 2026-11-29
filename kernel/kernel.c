#include <limine.h>

__attribute__((used, section(".limine_requests_start")))
static volatile uint64_t requests_start[]= LIMINE_REQUESTS_START_MARKER;

__attribute__((used, section(".limine_requests")))
static volatile uint64_t base_revision[] = LIMINE_BASE_REVISION(6);

__attribute__((used, section(".limine_requests_end")))
static volatile uint64_t requests_end[] = LIMINE_REQUESTS_END_MARKER;

__attribute__((used, section(".limine_requests")))
static volatile struct limine_framebuffer_request framebuffer_request = {
	.id = LIMINE_FRAMEBUFFER_REQUEST_ID,
	.revision = 0,
	.response = 0,
};

static uint8_t read_port_byte(uint16_t port){
	uint8_t value;
	__asm__ volatile ("inb %w1, %0" : "=a"(value) : "Nd"(port));
	return value;
}

static void wait_for_a_press(void)
{
    for (;;) {
        uint8_t status = read_port_byte(0x64);

        if ((status & 0x01) == 0) {
            __asm__ volatile ("pause");
            continue;
        }

        uint8_t byte = read_port_byte(0x60);
        if ((status & 0x20) == 0 && byte == 0x1e) {
            return;
        }
    }
}

static void draw_glyph(const struct limine_framebuffer *fb,
		const uint8_t glyph[7], unsigned left,
		unsigned top, uint32_t color)
{
	volatile uint8_t *pixels = fb->address;

	for (unsigned y=0; y < 14; ++y){
		volatile uint32_t * row =
			(volatile uint32_t *)(pixels + (top + y) * fb->pitch);
		for (unsigned x = 0; x < 10; ++x){
			unsigned bit = 4 - x / 2;
			if (glyph[y / 2] & (1u << bit)) {
				row[left + x] = color;
			}
		}
	}
}

static void draw_boot_mark(void)
{
	if(!LIMINE_BASE_REVISION_SUPPORTED(base_revision)){
		return;
	}
	
	struct limine_framebuffer_response *response = framebuffer_request.response;
	if(response == 0 || response->framebuffer_count == 0) {
		return;
	}

	struct limine_framebuffer *fb = response->framebuffers[0];
	if(fb->memory_model != LIMINE_FRAMEBUFFER_RGB || fb->bpp != 32 ||
	   fb->red_mask_size != 8 || fb->green_mask_size != 8 ||
	   fb->blue_mask_size != 8 || fb->width < 80 || fb->height < 70){
		return;
	}

	uint32_t amber = (0xc0u << fb->red_mask_shift) 
			|(0x90u << fb->green_mask_shift)
			|(0x48u << fb->blue_mask_shift);

	volatile uint8_t *pixels = fb->address;

	for (unsigned y = 0; y < 14; ++y){
		volatile uint32_t *row = 
			(volatile uint32_t *)(pixels + (32 + y) * fb->pitch);
		for (unsigned x = 0; x < 10; ++x){
			if (x == 4 || x == 5 || y == 4 || y == 5){
				row[16+x] = amber;
			}
		}
	}

	static const uint8_t glyphs[128][7] = {
		['A'] = {0x0e, 0x11, 0x11, 0x1f, 0x11, 0x11, 0x11},
	        ['D'] = {0x1e, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1e},
	        ['G'] = {0x0e, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0e},
       	 	['M'] = {0x11, 0x1b, 0x15, 0x15, 0x11, 0x11, 0x11},
       		['a'] = {0x00, 0x00, 0x0e, 0x01, 0x0f, 0x11, 0x0f},
       		['d'] = {0x01, 0x01, 0x0f, 0x11, 0x11, 0x11, 0x0f},
	        ['e'] = {0x00, 0x00, 0x0e, 0x11, 0x1f, 0x10, 0x0e},
	        ['i'] = {0x04, 0x00, 0x0c, 0x04, 0x04, 0x04, 0x0e},
	        ['l'] = {0x0c, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0e},
	        ['m'] = {0x00, 0x00, 0x1a, 0x15, 0x15, 0x15, 0x15},
	        ['o'] = {0x00, 0x00, 0x0e, 0x11, 0x11, 0x11, 0x0e},
	        ['r'] = {0x00, 0x00, 0x16, 0x19, 0x10, 0x10, 0x10},
	        ['.'] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04},
	        ['O'] = {0x0e, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0e},
	        ['L'] = {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1f},
	        ['t'] = {0x00, 0x08, 0x1c, 0x08, 0x08, 0x09, 0x06},
	        ['b'] = {0x10, 0x10, 0x16, 0x19, 0x11, 0x11, 0x1e},
	};
	static const char invocation[]="Ora et Labora";

	const unsigned text_x = 32;
	const unsigned advance = 12;
	const unsigned length = sizeof(invocation) - 1;

	if (fb->width < text_x + length * advance){
		return;
	}

	for (unsigned i = 0; i < length; ++i) {
		unsigned char ch = (unsigned char)invocation[i];
/*		const uint8_t *glpyh = glyphs[ch];
		unsigned left = text_x + i * advance;

		for (unsigned y = 0; y < 14; ++y){
			volatile uint32_t *row =
				(volatile uint32_t *)(pixels + (32 + y) * fb->pitch);

			for (unsigned x = 0; x < 10; ++x){
				unsigned bit = 4 - x / 2;
				if (glpyh[y / 2] & (1u << bit)) {
					row[left + x] = amber;
				}
			}
		}
*/
		draw_glyph(fb, glyphs[ch], text_x + i * advance, 32, amber);
	}

	wait_for_a_press();
	draw_glyph(fb, glyphs['A'], text_x, 56, amber);
	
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
