/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "clock.h"

#include "cpu.h"
#include "print.h"

enum { TIMER_HZ = 1193182, SAMPLE_MS = 10 };

static uint64_t ticks_per_ms;

void clock_init(void) {
    const uint16_t count = TIMER_HZ * SAMPLE_MS / 1000;
    out8(0x61, (uint8_t)((in8(0x61) & 0xfd) | 1)); /* channel 2 counts, speaker off */
    out8(0x43, 0xb0);                              /* channel 2, both bytes, once */
    out8(0x42, (uint8_t)count);
    out8(0x42, count >> 8);
    uint64_t begin = read_tsc();
    /* Reading a port takes more than 10 ns anywhere: 10 ms are over long before this. */
    for (unsigned reads = 0; !(in8(0x61) & 0x20); reads++)
        if (reads == 100000000)
            panic("the timer does not run");
    ticks_per_ms = (read_tsc() - begin) / SAMPLE_MS;
    if (ticks_per_ms == 0)
        panic("the time stamp counter does not run");
}

uint64_t clock_ticks_per_ms(void) { return ticks_per_ms; }

uint64_t clock_microseconds(uint64_t ticks) { return ticks * 1000 / ticks_per_ms; }

uint64_t clock_ticks(uint64_t microseconds) { return microseconds * ticks_per_ms / 1000; }

void clock_wait(uint64_t microseconds) {
    uint64_t begin = read_tsc(), length = clock_ticks(microseconds);
    while (read_tsc() - begin < length)
        pause();
}
