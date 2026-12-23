#include "scrin_checks.h"

/* Simulate a free run in one of two otherwise full in-memory maps. */
static void release_run(uint8_t *map, unsigned start, unsigned count)
{
    for (unsigned i = start; i < start + count; ++i)
    {
        map[i / 8] &= ~(1u << (i % 8));
    }
}

/* Exercise limits without changing the mounted fixture or either disk. */
static const char *check_limits(void)
{
    struct scrin_space s;
    struct scrin_plan p;
    const unsigned block = SCRIN_BLOCK_BYTES;
    s.generation = 2;
    for (unsigned i = 0; i < sizeof s.used[0]; ++i)
    {
        s.used[0][i] = s.used[1][i] = 0xff;
    }
    if (scrin_plan_file(&s, 0, &p) != SCRIN_FITS || p.count ||
        scrin_plan_file(&s, 1, &p) != SCRIN_FULL || p.count ||
        scrin_plan_file(&s, UINT64_MAX, &p) != SCRIN_FULL || p.count)
    {
        return "EMPTY OR FULL CHECK FAILED";
    }
    release_run(s.used[1], 18, 1);
    if (scrin_plan_file(&s, 1, &p) != SCRIN_CHECKPOINT_NEEDED || p.count)
    {
        return "CHECKPOINT CHECK FAILED";
    }
    s.generation = 3;
    if (scrin_plan_file(&s, 1, &p) != SCRIN_FULL || p.count)
    {
        return "CURRENT SLOT CHECK FAILED";
    }
    for (unsigned i = 0; i < 9; ++i)
    {
        release_run(s.used[0], 18 + 2 * i, 1);
        release_run(s.used[1], 18 + 2 * i, 1);
    }
    if (scrin_plan_file(&s, 8 * block, &p) != SCRIN_FITS || p.count != 8 ||
        p.runs[7].start != 32 ||
        scrin_plan_file(&s, 9 * block, &p) != SCRIN_FRAGMENTED || p.count)
    {
        return "EXTENT LIMIT CHECK FAILED";
    }
    /* A larger run at the end must displace the highest tied address. */
    unsigned last = SCRIN_BLOCKS - SCRIN_RESERVED - 3;
    release_run(s.used[0], last, 3);
    release_run(s.used[1], last, 3);
    if (scrin_plan_file(&s, block + 1, &p) != SCRIN_FITS || p.count != 1 ||
        p.runs[0].start != last || p.runs[0].count != 2 ||
        scrin_plan_file(&s, 10 * block, &p) != SCRIN_FITS || p.count != 8 ||
        p.runs[0].start != last || p.runs[0].count != 3 ||
        p.runs[1].start != 18 || p.runs[7].start != 30)
    {
        return "RUN ORDER CHECK FAILED";
    }
    s.generation = UINT64_MAX;
    if (scrin_plan_file(&s, 1, &p) != SCRIN_GENERATION_LIMIT || p.count)
    {
        return "GENERATION LIMIT CHECK FAILED";
    }
    return 0;
}

/* Require the actual complementary maps before testing synthetic limits. */
const char *scrin_check_plan(const struct scrin_space *space)
{
    struct scrin_plan p;
    if (!space->generation)
    {
        return scrin_plan_file(space, 1, &p) == SCRIN_READ_ONLY && !p.count
               ? "PLANNING REFUSED ON RECOVERY" : "RECOVERY CHECK FAILED";
    }
    /* Bits 2 through 5 of byte 2 represent blocks 18 through 21. */
    if (space->generation != 4 || (space->used[0][2] & 0x3c) != 0x0c ||
        (space->used[1][2] & 0x3c) != 0x14)
    {
        return "EXPECTED ALLOCATION FIXTURE";
    }
    if (scrin_plan_file(space, 1, &p) != SCRIN_FITS || p.count != 1 ||
        p.runs[0].start != 21 || p.runs[0].count != 1 ||
        scrin_plan_file(space, 4097, &p) != SCRIN_FITS || p.count != 1 ||
        p.runs[0].start != 21 || p.runs[0].count != 2)
    {
        return "PROTECTED BLOCK CHECK FAILED";
    }
    return check_limits();
}
