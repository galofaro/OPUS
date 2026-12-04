#include "display.h"
#include <limine.h>

/* Pixel value in the channel layout supllied by framebuffer */
static uint32_t foreground_color;

/* set after the framebuffer passes init checks. */
static struct limine_framebuffer *active_framebuffer;

__attribute__((used, section(".limine_requests")))
static volatile struct limine_framebuffer_request framebuffer_request = {
    .id = LIMINE_FRAMEBUFFER_REQUEST_ID,
    .revision = 0,
    .response = 0,
};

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
    ['>'] = {0x00, 0x10, 0x08, 0x04, 0x08, 0x10, 0x00},
    ['0'] = {0x0e, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0e},
    ['1'] = {0x04, 0x0c, 0x04, 0x04, 0x04, 0x04, 0x0e},
    ['2'] = {0x0e, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1f},
    ['3'] = {0x1e, 0x01, 0x01, 0x0e, 0x01, 0x01, 0x1e},
    ['4'] = {0x02, 0x06, 0x0a, 0x12, 0x1f, 0x02, 0x02},
    ['5'] = {0x1f, 0x10, 0x10, 0x1e, 0x01, 0x01, 0x1e},
    ['6'] = {0x06, 0x08, 0x10, 0x1e, 0x11, 0x11, 0x0e},
    ['7'] = {0x1f, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08},
    ['8'] = {0x0e, 0x11, 0x11, 0x0e, 0x11, 0x11, 0x0e},
    ['9'] = {0x0e, 0x11, 0x11, 0x0f, 0x01, 0x02, 0x0c},
};

/* Draw a 5x7 bitmap at double size. Framebuffer pitch gives the byte
 * distance between rows */
static void draw_glyph(const struct limine_framebuffer *fb,
		const uint8_t glyph[7], unsigned left,
		unsigned top, uint32_t color)
{
	volatile uint8_t *pixels = fb->address;

	for (unsigned y=0; y < DISPLAY_CELL_HEIGHT; ++y){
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

/* Choose the character's bitmap before passing it to the pixel renderer. */
void display_draw_char(unsigned char ch, unsigned left, unsigned top)
{
    if (ch >= 128) {
        return;
    }

    draw_glyph(active_framebuffer, glyphs[ch], left, top, foreground_color);
}

void display_draw_cross(unsigned left, unsigned top)
{
	const struct limine_framebuffer *fb = active_framebuffer;
	volatile uint8_t *pixels = fb->address;

	/* two columns form the upright, two form the crosspiece */
	for (unsigned y = 0; y < 14; ++y)
	{
		volatile uint32_t *row =
			(volatile uint32_t *)(pixels + (top + y) * fb->pitch);

		for (unsigned x = 0; x < 10; ++x)
		{
			if (x == 4 || x == 5 || y == 4 || y == 5)
			{
				row[left + x] = foreground_color;
			}
		}
	}
}

void display_clear_cell(unsigned left, unsigned top)
{
	const struct limine_framebuffer *fb = active_framebuffer;
	volatile uint8_t *pixels = fb->address;

	/* clear both the glyph and the spacing pixels */
	for (unsigned y = 0; y < DISPLAY_CELL_HEIGHT; ++y)
	{
		volatile uint32_t *row = 
			(volatile uint32_t *)(pixels + (top + y) * fb->pitch);

		for(unsigned x = 0; x < DISPLAY_CELL_WIDTH; ++x)
		{
			row[left + x] = 0;
		}
	}
}

void display_clear_screen(void)
{
    const struct limine_framebuffer *fb = active_framebuffer;
    volatile uint8_t *pixels = fb->address;

    for (uint64_t y = 0; y < fb->height; ++y)
    {
        volatile uint32_t *row = (volatile uint32_t*)(pixels + y * fb->pitch);

        for (uint64_t x = 0; x < fb->width; ++x)
        {
            row[x] = 0;
        }
    }
}

void display_scroll_up(unsigned top, unsigned distance)
{
    const struct limine_framebuffer *fb = active_framebuffer;
    volatile uint8_t *pixels = fb->address;

    for (uint64_t y = top; y < fb->height; ++y)
    {
        volatile uint32_t *dst =
            (volatile uint32_t *)(pixels + y * fb->pitch);
        uint64_t source_y = y + distance;

        if (source_y < fb->height)
        {
            const volatile uint32_t *src =
                (const volatile uint32_t *)(pixels + source_y * fb->pitch);

            for (uint64_t x = 0; x < fb->width; ++x)
            {
                dst[x] = src[x];
            }
        }
        else
        {
            for (uint64_t x = 0; x < fb->width; ++x)
            {
                dst[x] = 0;
            }
        }
    }
}

int display_init(void)
{
	struct limine_framebuffer_response *response =
		framebuffer_request.response;

	if(response == 0 || response->framebuffer_count == 0)
	{
		return 0;
	}

	struct limine_framebuffer *fb = response->framebuffers[0];

	//Pixel routines currently require 32-bit RGB with 8-bit channels
	if (fb->memory_model != LIMINE_FRAMEBUFFER_RGB || fb->bpp != 32 ||
			fb->red_mask_size != 8 || fb->green_mask_size != 8 ||
			fb->blue_mask_size != 8 || fb->width < 80 ||
			fb->height < 70)
	{
		return 0;
	}

	foreground_color = (0xc0u << fb->red_mask_shift)
		| (0x90u << fb->green_mask_shift)
		| (0x48u << fb->blue_mask_shift);

	active_framebuffer = fb;
	return 1;
}

uint64_t display_width(void)
{
	if (active_framebuffer == 0)
	{
		return 0;
	}
	return active_framebuffer->width;
}

uint64_t display_height(void)
{
	if (active_framebuffer == 0)
	{
		return 0;
	}
	return active_framebuffer->height;
}

uint64_t display_framebuffer_bytes(void)
{
    if (active_framebuffer == 0)
    {
        return 0;
    }

    return active_framebuffer->pitch * active_framebuffer->height;
}
