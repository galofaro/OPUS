#include <limine.h>

/* The linker places out requests between these markers so Limine can find 
 * them at boot. */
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

/* Read one byte from an x86 I/O port */
static uint8_t read_port_byte(uint16_t port){
	uint8_t value;
	__asm__ volatile ("inb %w1, %0" : "=a"(value) : "Nd"(port));
	return value;
}

/* Poll status at 0x64 before reading data at 0x60. Bit 5 marks mouse data */
static uint8_t read_keyboard_byte(void)
{
    for (;;) {
        uint8_t status = read_port_byte(0x64);

        if ((status & 0x01) == 0) {
            __asm__ volatile ("pause");
            continue;
        }

        uint8_t byte = read_port_byte(0x60);
        if ((status & 0x20) == 0) {
            return byte;
        }
    }
}

/* Draw a 5x7 bitmap at double size. Framebuffer pitch gives the byte
 * distance between rows */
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
	/* Check the boot protocol and framebuffer format before writting
	 * any pixels */
	if(!LIMINE_BASE_REVISION_SUPPORTED(base_revision)){
		return;
	}
	
	struct limine_framebuffer_response *response = 
		framebuffer_request.response;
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

	/*Draw the cross to the left of the invocation, with its crosspiece
	 * above center */
	for (unsigned y = 0; y < 14; ++y){
		volatile uint32_t *row = 
			(volatile uint32_t *)(pixels + (32 + y) * fb->pitch);
		for (unsigned x = 0; x < 10; ++x){
			if (x == 4 || x == 5 || y == 4 || y == 5){
				row[16+x] = amber;
			}
		}
	}

	/* Each glyph has seven rows. The low five bits of each
	 * row select the lit pixels */
	static const uint8_t glyphs[128][7] = {
		['A'] = {0x0e, 0x11, 0x11, 0x1f, 0x11, 0x11, 0x11},
		['B'] = {0x1e, 0x11, 0x11, 0x1e, 0x11, 0x11, 0x1e},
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
	        ['C'] = {0x0e, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0e},
	        ['E'] = {0x1f, 0x10, 0x10, 0x1e, 0x10, 0x10, 0x1f},
	        ['F'] = {0x1f, 0x10, 0x10, 0x1e, 0x10, 0x10, 0x10},
	        ['H'] = {0x11, 0x11, 0x11, 0x1f, 0x11, 0x11, 0x11},
	        ['I'] = {0x0e, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0e},
	        ['J'] = {0x07, 0x02, 0x02, 0x02, 0x12, 0x12, 0x0c},
	        ['K'] = {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11},
	        ['N'] = {0x11, 0x19, 0x19, 0x15, 0x13, 0x13, 0x11},
	        ['P'] = {0x1e, 0x11, 0x11, 0x1e, 0x10, 0x10, 0x10},
	        ['Q'] = {0x0e, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0d},
	        ['R'] = {0x1e, 0x11, 0x11, 0x1e, 0x14, 0x12, 0x11},
	        ['S'] = {0x0f, 0x10, 0x10, 0x0e, 0x01, 0x01, 0x1e},
	        ['T'] = {0x1f, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04},
	        ['U'] = {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0e},
	        ['V'] = {0x11, 0x11, 0x11, 0x11, 0x11, 0x0a, 0x04},
	        ['W'] = {0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0a},
	        ['X'] = {0x11, 0x11, 0x0a, 0x04, 0x0a, 0x11, 0x11},
	        ['Y'] = {0x11, 0x11, 0x0a, 0x04, 0x04, 0x04, 0x04},
	        ['Z'] = {0x1f, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1f},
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
		draw_glyph(fb, glyphs[ch], text_x + i * advance, 32, amber);
	}

	/* Map translated keyboard scan codes to uppercase letters,
	 * space, and editing. */
	static const unsigned char keymap[256] = {
	        [0x10] = 'Q', [0x11] = 'W', [0x12] = 'E', [0x13] = 'R',
	        [0x14] = 'T', [0x15] = 'Y', [0x16] = 'U', [0x17] = 'I',
	        [0x18] = 'O', [0x19] = 'P',
	
	        [0x1e] = 'A', [0x1f] = 'S', [0x20] = 'D', [0x21] = 'F',
	        [0x22] = 'G', [0x23] = 'H', [0x24] = 'J', [0x25] = 'K',
	        [0x26] = 'L',
	
	        [0x2c] = 'Z', [0x2d] = 'X', [0x2e] = 'C', [0x2f] = 'V',
	        [0x30] = 'B', [0x31] = 'N', [0x32] = 'M',

        	[0x39] = ' ', [0x0e] = '\b', [0x1c] = '\n',
	};

	const unsigned columns = (fb->width - text_x) / advance;
	unsigned column = 0;
	/* Track each key independently so presses can overlap and 
	 * a held key prints only once. */
	static uint8_t key_down[128];

	for (;;) {
		uint8_t byte = read_keyboard_byte();

		/*Consume extended scan-code sequences before looking
		 * up ordinary keys */
		if (byte == 0xe0) {
			(void)read_keyboard_byte();
			continue;
		}
		if (byte == 0xe1) {
            /* The Pause key sends five more bytes after this prefix. */
            for (unsigned i = 0; i < 5; ++i) {
                (void)read_keyboard_byte();
            }
            continue;
        }

        uint8_t code = byte & 0x7f;
        unsigned char ch = keymap[code];
        if (ch == 0) {
            continue;
        }

        if (byte & 0x80) {
            key_down[code] = 0;
            continue;
        }
        if (key_down[code]) {
            continue;
        }
	
	        key_down[code] = 1;

        if (ch == '\n') { //finish line and return to halt loop
            return;
        }

        if (ch == '\b') { //move back one cell and erase its pixels
            if (column > 0) {
                --column;
                unsigned left = text_x + column * advance;

                for (unsigned y = 0; y < 14; ++y) {
                    volatile uint32_t *row =
                        (volatile uint32_t *)(pixels + (56 + y) * fb->pitch);

                    for (unsigned x = 0; x < advance; ++x) {
                        row[left + x] = 0;
                    }
                }
            }
            continue;
        }

	/* At the right edge, keep reading keys so Backspace and Enter 
	 * still work. */
        if (column < columns) {
            draw_glyph(fb, glyphs[ch], text_x + column * advance, 56, amber);
            ++column;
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
