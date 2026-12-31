// SPDX-License-Identifier: GPL-3.0-or-later
//
// With the game loop and the screen at the same rate, the time between a step and the next picture stays what it happened to be.
// If that is about nothing, a little unevenness gives pictures with no step of the game and pictures with two, for as long as it
// stays there. This sees it (2 of each within 10 seconds) and says so; the caller then moves the loop a few ms away.
// Host test: ps5/launcher/test/phase_test.c
#pragma once
#include <stdint.h>

typedef struct {
    uint64_t num;
    uint32_t steps, flips, none, twice, rest;
} Fps60Phase;

// One picture: its number and the game's steps so far. 1: move the loop.
static inline int fps60_phase_flip(Fps60Phase *p, uint64_t num, uint32_t steps) {
    const uint32_t more = steps - p->steps;
    const int next = num == p->num + 1;
    p->num = num, p->steps = steps;
    if (p->rest) { // just moved: let it settle
        p->rest--;
        return 0;
    }
    if (!next) { // a picture was missed (a load, a hitch): count again
        p->flips = p->none = p->twice = 0;
        return 0;
    }
    p->none += more == 0, p->twice += more == 2;
    if (p->none >= 2 && p->twice >= 2) {
        p->flips = p->none = p->twice = 0, p->rest = 120;
        return 1;
    }
    if (++p->flips >= 600)
        p->flips = p->none = p->twice = 0;
    return 0;
}
