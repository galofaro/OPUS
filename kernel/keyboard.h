#ifndef OPUS_KEYBOARD_H
#define OPUS_KEYBOARD_H

#include <stdint.h>

enum keyboard_key
{
    KEY_LEFT = 128, KEY_RIGHT, KEY_UP, KEY_DOWN, KEY_HOME, KEY_END,
    KEY_DELETE, KEY_SAVE, KEY_ESCAPE
};

unsigned char keyboard_read_editor(void);

/* Wait for a fresh mapped keypress and return its character. */
unsigned char keyboard_read_char(void);

#endif
