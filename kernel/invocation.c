#include "invocation.h"
#include "display.h"
#include "x86_64/timer.h"

static const char text[] = "Ora et Labora";

enum
{
    TEXT_X = 32,
    TEXT_Y = 32,
    LENGTH = sizeof(text) - 1,
    CHARACTER_TICKS = 10,
    VISIBLE_TICKS = 50,
    HIDDEN_TICKS = 25,
    FLASH_COUNT = 3,
    FALLBACK_ITERATIONS = 1000000,
    STALLED_READ_LIMIT = 16000000
};

_Static_assert((LENGTH - 1) * CHARACTER_TICKS + VISIBLE_TICKS +
               FLASH_COUNT * (HIDDEN_TICKS + VISIBLE_TICKS) == 395,
               "The invocation should last 395 ticks at 100 Hz");

struct invocation_clock
{
    uint64_t start;
    unsigned deadline;
    int enabled;
};

/* Preserve the original delay if interrupt delivery is unavailable. */
static void fallback_delay(unsigned repetitions)
{
    for (unsigned i = 0; i < repetitions * FALLBACK_ITERATIONS; ++i)
    {
        __asm__ volatile ("pause");
    }
}

/* Schedule from the first character. Bound polling if ticks stop. */
static void wait_interval(struct invocation_clock *clock, unsigned ticks,
                          unsigned fallback_repetitions)
{
    clock->deadline += ticks;
    uint64_t previous = timer_ticks();
    unsigned stalled = 0;

    while (clock->enabled)
    {
        uint64_t now = timer_ticks();
        if (now - clock->start >= clock->deadline)
        {
            return;
        }
        stalled = now == previous ? stalled + 1 : 0;
        if (stalled >= STALLED_READ_LIMIT)
        {
            clock->enabled = 0;
            break;
        }
        previous = now;
        __asm__ volatile ("pause");
    }
    fallback_delay(fallback_repetitions);
}

/* Reveal each letter, then flash only the text three times. */
void invocation_show(int timer_enabled)
{
    if (display_width() < TEXT_X + LENGTH * DISPLAY_CELL_WIDTH)
    {
        return;
    }

    display_draw_cross(16, TEXT_Y);
    struct invocation_clock clock = {timer_ticks(), 0, timer_enabled};
    for (unsigned i = 0; i < LENGTH; ++i)
    {
        if (i != 0)
        {
            wait_interval(&clock, CHARACTER_TICKS, 1);
        }
        display_draw_char(text[i], TEXT_X + i * DISPLAY_CELL_WIDTH, TEXT_Y);
    }
    wait_interval(&clock, VISIBLE_TICKS, 1);

    for (unsigned flash = 0; flash < FLASH_COUNT; ++flash)
    {
        for (unsigned i = 0; i < LENGTH; ++i)
        {
            display_clear_cell(TEXT_X + i * DISPLAY_CELL_WIDTH, TEXT_Y);
        }
        wait_interval(&clock, HIDDEN_TICKS, 1);
        for (unsigned i = 0; i < LENGTH; ++i)
        {
            unsigned x = TEXT_X + i * DISPLAY_CELL_WIDTH;
            display_draw_char(text[i], x, TEXT_Y);
        }
        wait_interval(&clock, VISIBLE_TICKS, 2);
    }
}
