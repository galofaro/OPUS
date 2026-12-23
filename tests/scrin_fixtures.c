#include "scrin_fixtures.h"

/**
 * scrin_fixtures_byte() - Generate the Boundary.txt fixture including padding
 *
 * @offset:  Byte within the two-block run, 0 through 8191
 *
 * Return: Repeated alphabet, final punctuation or zero padding.
 */
uint8_t scrin_fixtures_byte(unsigned offset)
{
    if (offset < SCRIN_BLOCK_BYTES)
    {
        return (SCRIN_DELETE ? 'a' : 'A') + offset % 26;
    }
    return offset == SCRIN_BLOCK_BYTES ? (SCRIN_DELETE ? '?' : '!') : 0;
}

#if defined(OPUS_TEST_SCRIN_UPDATE) && !defined(OPUS_TEST_SCRIN_PUBLISHED)
/**
 * scrin_fixtures_edit() - Supply the replacement before allocation begins
 *
 * @edit: Destination for the full A7 edit including its final punctuation
 */
void scrin_fixtures_edit(uint8_t *edit)
{
    for (unsigned i = 0; i < SCRIN_BLOCK_BYTES; ++i)
    {
        edit[i] = 'a' + i % 26;
    }
    edit[SCRIN_BLOCK_BYTES] = '?';
}
#endif
