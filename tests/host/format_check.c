#include "format.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/**
 * main() - Check formatting, exact fits and sticky failure
 *
 * Return: Zero when every boundary and representation matches.
 */
int main(void)
{
    struct format_buffer buffer;
    char text[64];
    format_init(&buffer, text, sizeof text);
    format_decimal(&buffer, 0);
    format_text(&buffer, " ");
    format_decimal(&buffer, UINT64_MAX);
    format_text(&buffer, " ");
    format_hex(&buffer, 0xabcd, 8);
    format_hex(&buffer, 0x123, 1);
    assert(!buffer.failed && !strcmp(text, "0 18446744073709551615 0000ABCD3"));

    char small[] = "1234";
    format_init(&buffer, small, 0);
    format_text(&buffer, "X");
    assert(buffer.failed && small[0] == '1');
    format_init(&buffer, small, 1);
    format_decimal(&buffer, 0);
    assert(buffer.failed && !small[0] && small[1] == '2');
    format_init(&buffer, small, 3);
    format_hex(&buffer, 255, 2);
    assert(!buffer.failed && !strcmp(small, "FF"));
    format_text(&buffer, "X");
    assert(buffer.failed && !strcmp(small, "FF") && small[3] == '4');

    format_init(&buffer, small, 3);
    format_text(&buffer, "long");
    assert(buffer.failed && !strcmp(small, "lo") && small[3] == '4');
    format_init(&buffer, small, 3);
    format_hex(&buffer, 1, 9);
    format_text(&buffer, "X");
    assert(buffer.failed && !small[0]);
    format_init(&buffer, small, 3);
    format_hex(&buffer, 1, 0);
    assert(buffer.failed && !small[0]);
    puts("Bounded formatting passed");
    return 0;
}
