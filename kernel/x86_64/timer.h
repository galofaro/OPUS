#ifndef OPUS_TIMER_H
#define OPUS_TIMER_H

#include <stdint.h>

/* Read the boot CPU's count of serviced timer interrupts. */
uint64_t timer_ticks(void);

#endif
