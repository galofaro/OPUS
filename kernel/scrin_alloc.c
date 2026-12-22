#include "scrin.h"

/* Insert after equal-sized runs, which were seen at lower addresses. */
static void retain(struct scrin_run *best, struct scrin_run run)
{
    if (best[SCRIN_MAX_RUNS - 1].count >= run.count)
    {
        return;
    }
    unsigned i = SCRIN_MAX_RUNS - 1;
    while (i && best[i - 1].count < run.count)
    {
        best[i] = best[i - 1];
        --i;
    }
    best[i] = run;
}

/* The final metadata region acts as a sentinel for the last free run. */
static enum scrin_result search(const uint8_t *a, const uint8_t *b,
                                unsigned needed, struct scrin_plan *plan)
{
    struct scrin_run best[SCRIN_MAX_RUNS] = {0};
    unsigned end = SCRIN_BLOCKS - SCRIN_RESERVED;
    unsigned start = SCRIN_RESERVED;
    unsigned free_blocks = 0;
    for (unsigned i = start; i <= end; ++i)
    {
        unsigned used = a[i / 8] | b[i / 8];
        if (i < end && !(used & (1u << (i % 8))))
        {
            ++free_blocks;
            continue;
        }
        unsigned count = i - start;
        if (count >= needed)
        {
            plan->runs[0] = (struct scrin_run){start, needed};
            plan->count = 1;
            return SCRIN_FITS;
        }
        if (count)
        {
            retain(best, (struct scrin_run){start, count});
        }
        start = i + 1;
    }
    if (free_blocks < needed)
    {
        return SCRIN_FULL;
    }
    for (unsigned i = 0; i < SCRIN_MAX_RUNS; ++i)
    {
        unsigned take = best[i].count < needed ? best[i].count : needed;
        plan->runs[i] = (struct scrin_run){best[i].start, take};
        needed -= take;
        if (!needed)
        {
            plan->count = i + 1;
            return SCRIN_FITS;
        }
    }
    return SCRIN_FRAGMENTED;
}

/* Never expose a partial plan or runs from the current-only simulation. */
enum scrin_result scrin_plan_file(const struct scrin_space *space,
                                  uint64_t bytes, struct scrin_plan *plan)
{
    plan->count = 0;
    if (!space->generation)
    {
        return SCRIN_READ_ONLY;
    }
    if (space->generation == UINT64_MAX)
    {
        return SCRIN_GENERATION_LIMIT;
    }
    if (!bytes)
    {
        return SCRIN_FITS;
    }
    uint64_t blocks = 1 + (bytes - 1) / SCRIN_BLOCK_BYTES;
    if (blocks > SCRIN_BLOCKS - 2 * SCRIN_RESERVED)
    {
        return SCRIN_FULL;
    }
    struct scrin_plan trial;
    enum scrin_result result = search(space->used[0], space->used[1],
                                      blocks, &trial);
    if (result == SCRIN_FITS)
    {
        for (unsigned i = 0; i < trial.count; ++i)
        {
            plan->runs[i] = trial.runs[i];
        }
        plan->count = trial.count;
        return result;
    }
    /* A is odd and B is even. A checkpoint costs an extra generation. */
    const uint8_t *current = space->used[1 - (space->generation & 1)];
    result = search(current, current, blocks, &trial);
    if (result != SCRIN_FITS)
    {
        return result;
    }
    return space->generation == UINT64_MAX - 1 ? SCRIN_GENERATION_LIMIT
                                               : SCRIN_CHECKPOINT_NEEDED;
}
