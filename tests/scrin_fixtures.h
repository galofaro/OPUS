#ifndef OPUS_SCRIN_FIXTURES_H
#define OPUS_SCRIN_FIXTURES_H

#include "scrin.h"

/* Each diagnostic is compiled for exactly one inactive slot. */
enum
{
#if defined(OPUS_TEST_SCRIN_DELETE)
    SCRIN_NEXT_GENERATION = 8,
#elif defined(OPUS_TEST_SCRIN_UPDATE)
    SCRIN_NEXT_GENERATION = 7,
#elif defined(OPUS_TEST_SCRIN_EMPTY)
    SCRIN_NEXT_GENERATION = 6,
#else
    SCRIN_NEXT_GENERATION = 5,
#endif
    SCRIN_DELETE = SCRIN_NEXT_GENERATION == 8,
    SCRIN_REPLACE = SCRIN_NEXT_GENERATION == 7,
    SCRIN_CREATE_EMPTY = SCRIN_NEXT_GENERATION == 6,
    SCRIN_METADATA_ONLY = SCRIN_CREATE_EMPTY || SCRIN_DELETE,
    SCRIN_NEXT_SLOT = 1 - (SCRIN_NEXT_GENERATION & 1),
    SCRIN_BOUNDARY_START = (SCRIN_REPLACE || SCRIN_DELETE) ? 23 : 21,
    SCRIN_NEXT_HEADER = SCRIN_NEXT_SLOT ? SCRIN_BLOCKS - 1 : 0,
    SCRIN_NEXT_BITMAP = SCRIN_NEXT_SLOT ? SCRIN_BLOCKS - 2 : 1,
    SCRIN_NEXT_TABLE = SCRIN_NEXT_SLOT ? SCRIN_BLOCKS - SCRIN_RESERVED : 2,
    SCRIN_NEXT_METADATA = SCRIN_NEXT_SLOT ? SCRIN_NEXT_TABLE : 1
};

#ifdef OPUS_TEST_SCRIN_PAYLOAD
enum { PAYLOAD_BLOCK = SCRIN_DELETE ? 23 : 21 };

/* Generate one expected byte, including the two-block run's padding. */
uint8_t scrin_fixtures_byte(unsigned offset);

#if defined(OPUS_TEST_SCRIN_UPDATE) && !defined(OPUS_TEST_SCRIN_PUBLISHED)
/* Fill the editor's 4097-byte replacement. */
void scrin_fixtures_edit(uint8_t *edit);
#endif
#endif

#endif
