#ifndef OPUS_FORMAT_H
#define OPUS_FORMAT_H

#include <stddef.h>
#include <stdint.h>

/* With positive capacity, next points at the terminator and end is
 * one past the array. Check failed before displaying the result. */
struct format_buffer
{
    char *next;
    char *end;
    int failed;
};

/* Start an empty string. Zero capacity fails without writing. */
void format_init(struct format_buffer *buffer, char *output, size_t capacity);

/* Append terminated text. Failure stops all appends until reinitialized. */
void format_text(struct format_buffer *buffer, const char *text);

/* Append an unsigned integer in decimal. */
void format_decimal(struct format_buffer *buffer, uint64_t value);

/* Append the low 1–8 hex digits in uppercase, including leading zeros. */
void format_hex(struct format_buffer *buffer, uint32_t value, unsigned digits);

#endif
