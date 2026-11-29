#ifndef OPUS_KEYBOARD_H
#define OPUS_KEYBOARD_H

#include <stdint.h>

/* Wait for a fresh mapped keypress and return its character. */
unsigned char keyboard_read_char(void);

#endif
