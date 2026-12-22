#include "keyboard.h"
#include "x86_64/timer.h"

/* Read one byte from an x86 I/O port */
static uint8_t read_port_byte(uint16_t port)
{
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

/**
 * read_key() - Decode translated scan codes with shared held-key state
 *
 * @editor: Enable navigation and limited hardware repeat
 *
 * Return: One mapped key.
 */
static unsigned char read_key(int editor)
{
	/* Map translated keyboard scan codes to uppercase letters,
	 * space, and editing. */
	static const unsigned char keymap[256] = {
            [0x02] = '1', [0x03] = '2', [0x04] = '3', [0x05] = '4',
            [0x06] = '5', [0x07] = '6', [0x08] = '7', [0x09] = '8',
            [0x0a] = '9', [0x0b] = '0', [0x0c] = '-', [0x0d] = '=',
            [0x1a] = '[', [0x1b] = ']', [0x27] = ';', [0x28] = '\'',
            [0x29] = '`', [0x2b] = '\\', [0x33] = ',', [0x34] = '.',
            [0x35] = '/',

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

    /* US symbols produced while either Shift key is held. */
    static const unsigned char shifted_symbols[128] =
    {
        [0x02] = '!', [0x03] = '@', [0x04] = '#', [0x05] = '$',
        [0x06] = '%', [0x07] = '^', [0x08] = '&', [0x09] = '*',
        [0x0a] = '(', [0x0b] = ')', [0x0c] = '_', [0x0d] = '+',
        [0x1a] = '{', [0x1b] = '}', [0x27] = ':', [0x28] = '"',
        [0x29] = '~', [0x2b] = '|', [0x33] = '<', [0x34] = '>',
        [0x35] = '?',
    }; 

    enum
    {
        LEFT_SHIFT = 0x2a,
        RIGHT_SHIFT = 0x36
    };

    static const unsigned char navigation[128] =
    {
        [0x47] = KEY_HOME, [0x48] = KEY_UP, [0x4b] = KEY_LEFT,
        [0x4d] = KEY_RIGHT, [0x4f] = KEY_END, [0x50] = KEY_DOWN,
        [0x53] = KEY_DELETE
    };
    static uint8_t held[256];
    static uint64_t last_repeat;

    for (;;)
    {
        uint8_t byte = read_keyboard_byte();
        if (byte == 0xe1)
        {
            for (unsigned i = 0; i < 5; ++i)
            {
                (void)read_keyboard_byte();
            }
            continue;
        }
        int extended = byte == 0xe0;
        if (extended)
        {
            byte = read_keyboard_byte();
        }
        unsigned code = byte & 0x7f;
        unsigned index = code + extended * 128;
        int repeat = held[index];
        held[index] = !(byte & 0x80);
        if (!held[index])
        {
            continue;
        }
        unsigned char ch = extended ? navigation[code] : keymap[code];
        if (repeat)
        {
            if (!editor || (ch != '\b' && (!extended || !ch)) ||
                timer_ticks() - last_repeat < 5)
            {
                continue;
            }
            last_repeat = timer_ticks();
        }
        if (editor && (held[0x1d] || held[0x9d]))
        {
            continue;
        }
        if (extended)
        {
            if (editor && ch)
            {
                return ch;
            }
            continue;
        }
        if (editor && code == 0x3c)
        {
            return KEY_SAVE;
        }
        if (editor && (code == 1 || code == 15))
        {
            return code == 1 ? KEY_ESCAPE : '\t';
        }
        if (!ch)
        {
            continue;
        }
        int shifted = held[LEFT_SHIFT] || held[RIGHT_SHIFT];
        if (shifted && shifted_symbols[code])
        {
            return shifted_symbols[code];
        }
        if (!shifted && ch >= 'A' && ch <= 'Z')
        {
            return (unsigned char)(ch + 'a' - 'A');
        }
        return ch;
    }
}

/**
 * keyboard_read_char() - Wait for fresh shell input
 *
 * Return: One ASCII character.
 */
unsigned char keyboard_read_char(void)
{
    return read_key(0);
}

/**
 * keyboard_read_editor() - Wait for an editing key
 *
 * Return: ASCII or a keyboard_key value.
 */
unsigned char keyboard_read_editor(void)
{
    return read_key(1);
}
