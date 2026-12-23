#include "format.h"

/**
 * format_init() - Reset the cursor and clear any previous failure
 *
 * @buffer:   State for this string
 * @output:   Caller-owned storage, valid for the life of the buffer
 * @capacity: Available bytes including the terminator
 */
void format_init(struct format_buffer *buffer, char *output, size_t capacity)
{
    buffer->next = output;
    buffer->end = output;
    buffer->failed = capacity == 0;
    if (capacity)
    {
        buffer->end = output + capacity;
        *output = '\0';
    }
}

/**
 * format_text() - Append text while reserving one byte for the terminator
 *
 * @buffer: Initialized destination
 * @text:   Terminated string separate from the output
 *
 * On overflow the prefix stays terminated and failed remains set.
 */
void format_text(struct format_buffer *buffer, const char *text)
{
    if (buffer->failed)
    {
        return;
    }
    while (*text)
    {
        if (buffer->next + 1 == buffer->end)
        {
            buffer->failed = 1;
            break;
        }
        *buffer->next++ = *text++;
    }
    *buffer->next = '\0';
}

/**
 * format_decimal() - Generate decimal digits from right to left
 *
 * @buffer: Initialized destination
 * @value:  Unsigned value up to 20 digits
 */
void format_decimal(struct format_buffer *buffer, uint64_t value)
{
    char digits[21];
    unsigned i = sizeof digits - 1;
    digits[i] = '\0';
    do
    {
        digits[--i] = (char)('0' + value % 10);
        value /= 10;
    }
    while (value);
    format_text(buffer, digits + i);
}

/**
 * format_hex() - Append a fixed-width hexadecimal field
 *
 * @buffer: Initialized destination
 * @value:  Source register or field, using only its low digits
 * @digits: Output width from 1 to 8, other widths set failed
 */
void format_hex(struct format_buffer *buffer, uint32_t value, unsigned digits)
{
    static const char hex[] = "0123456789ABCDEF";
    char field[9];
    if (!digits || digits > 8)
    {
        buffer->failed = 1;
        return;
    }
    field[digits] = '\0';
    while (digits)
    {
        field[--digits] = hex[value & 0xfu];
        value >>= 4;
    }
    format_text(buffer, field);
}
