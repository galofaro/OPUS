#ifndef OPUS_DISPLAY_H
#define OPUS_DISPLAY_H

#include <stdint.h>

enum
{
	DISPLAY_CELL_WIDTH = 12,
	DISPLAY_CELL_HEIGHT = 14
};

/* Return 1 on success and 0 if no supported framebuffer is available. */
int display_init(void);

/* Return dimensions, or zero before successful initialization. */
uint64_t display_width(void);
uint64_t display_height(void);

/* Return the active framebuffer span in bytes, including row padding. */
uint64_t display_framebuffer_bytes(void);

/* Call drawing functions after successful display initialization. */
void display_draw_char(unsigned char ch, unsigned left, unsigned top);
void display_invert_cell(unsigned left, unsigned top);
void display_draw_cross(unsigned left, unsigned top);
void display_clear_cell(unsigned left, unsigned top);
void display_clear_screen(void);
void display_scroll_up(unsigned top, unsigned distance);

#endif
