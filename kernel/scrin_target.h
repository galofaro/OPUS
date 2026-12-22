#ifndef OPUS_SCRIN_TARGET_H
#define OPUS_SCRIN_TARGET_H

#include <stdint.h>

/* Fixed test identity shared by the fixture builder and Q35 preflight.
 * A relabelled reference image must fail even with the expected ATA serial. */
static const uint8_t scrin_rw_uuid[16] =
{
    0x17, 0x22, 0xa9, 0x66, 0x18, 0x09, 0x49, 0xcd,
    0xa7, 0x26, 0x43, 0xde, 0xd9, 0x9f, 0x57, 0x9d
};

#endif
