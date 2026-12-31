// Host test of fps60_phase.h: a loop and a screen at one rate, both a little uneven, from many starting distances.
//   cc -I src phase_test.c && ./a.out
#include "features/render/fps60_phase.h"
#include <stdio.h>
#include <stdlib.h>

static double uneven(double us) { return (rand() / (double)RAND_MAX - 0.5) * 2 * us; }

// Pictures without a step in the last 20 of 40 seconds, *after: those later than a second after the loop was last moved;
// *moves: how often it was.
static int run(double start, int help, int *moves, int *after) {
    const double frame = 16683.333;
    Fps60Phase p = {0};
    double due = start;
    uint32_t steps = 0, before = 0;
    int bad = 0, left = 0, quiet = 0;
    for (int f = 1; f <= 2400; f++) {
        const double seen = f * frame + uneven(150);
        while (due + 0 <= seen) {
            steps++;
            due += frame + (left > 0 ? 100 : 0);
            if (left > 0) left--;
        }
        due += 0;
        const double wobble = uneven(300); // the step's own unevenness, not kept
        uint32_t counted = steps;
        if (due + wobble <= seen) counted++;
        if (due - frame + wobble > seen) counted--;
        if (fps60_phase_flip(&p, f, counted) && help) left = 40, ++*moves, *after = 0, quiet = f + 60;
        if (f > 1200) bad += counted == before;
        if (*moves && f > quiet) *after += counted == before;
        before = counted;
    }
    return bad;
}

int main(void) {
    int worst_without = 0, worst_with = 0, worst_after = 0, most = 0, fail = 0;
    for (int i = 0; i < 334; i++) {
        int none = 0, moves = 0, x = 0, after = 0;
        const int a = run(i * 50.0, 0, &none, &x), b = run(i * 50.0, 1, &moves, &after);
        if (a > worst_without) worst_without = a;
        if (b > worst_with) worst_with = b;
        if (moves > most) most = moves;
        if (after > worst_after) worst_after = after;
    }
    printf("worst in 20 s: %d pictures without a step, %d with the help, %d of them after the move; moved at most %d times\n",
           worst_without, worst_with, worst_after, most);
    fail |= worst_without < 50 || worst_with > 5 || worst_after > 0 || most > 1;
    Fps60Phase p = {0}; // a level load (missed pictures) and one odd picture are no reason
    uint32_t s = 0;
    for (uint64_t f = 1; f < 1000; f++) {
        s += f % 200 == 0 ? 0 : f % 200 == 1 ? 2 : 1;
        fail |= fps60_phase_flip(&p, f * 2, s) || 0;
    }
    puts(fail ? "FAILED" : "ok");
    return fail;
}
