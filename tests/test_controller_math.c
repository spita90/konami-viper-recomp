#include "controller_math.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>


/* the light gun: the player's presses (ms ranges of the left and right buttons), the frontend
 * called every 1 ms, the game as Jurassic Park III is: 30 frames a second from `phase` ms, each
 * reading the trigger's level and taking a pull a frame later, with the sight as it is then. The
 * pulls it takes, in order: 'o' on the screen (a shot), 'x' off it (a reload) */
typedef struct { int from, to; } Span;
static int held(const Span *s, int n, int t) {
    for (int i = 0; i < n; i++) if (t >= s[i].from && t < s[i].to) return 1;
    return 0;
}
static void gun_pulls(const Span *left, int nl, const Span *right, int nr, int phase, char *out) {
    GunTrigger g = {0};
    g.since = 1;
    int n = 0, before = 0, level = 0;
    double next = phase;
    for (int t = 0; t < 1200; t++) {
        int fire, off;
        gun_trigger(&g, held(left, nl, t), held(right, nr, t), 0.001, &fire, &off);
        if (t >= next) {
            if (level && !before) out[n++] = off ? 'x' : 'o';   /* the pull read last frame, the sight now */
            before = level;
            level = fire;
            next += 1000.0 / 30;
        }
    }
    out[n] = 0;
}
static void gun_case(const Span *left, int nl, const Span *right, int nr, const char *want) {
    for (int phase = 0; phase < 34; phase++) {
        char got[32];
        gun_pulls(left, nl, right, nr, phase, got);
        if (strcmp(got, want)) { printf("gun: phase %d saw \"%s\", wanted \"%s\"\n", phase, got, want); assert(0); }
    }
}

int main(void) {
    assert(controller_axis(-32768, .1, 3.0) == -1);
    assert(controller_axis(32767, .1, 3.0) == 1);
    assert(controller_axis(0, .1, 3.0) == 0);
    assert(controller_axis(3276, .1, 3.0) == 0);
    assert(controller_axis(-3276, .1, 3.0) == 0);
    assert(controller_axis(3277, .1, 3.0) < .00001);
    assert(controller_axis(16384, .1, 3.0) < controller_axis(16384, .1, 1));
    /* Half of the usable stick travel gives one eighth steering. */
    assert(fabs(controller_axis(18022, .1, 3.0) - .125) < .0001);
    assert(fabs(controller_axis(-18022, .1, 3.0) + .125) < .0001);
    double previous = -1;
    for (int raw = -32768; raw <= 32767; raw++) {
        double v = controller_axis(raw, .1, 3.0);
        assert(v >= previous && v >= -1 && v <= 1);
        previous = v;
    }
    assert(controller_trigger(-32768, .03) == 0);
    assert(controller_trigger(0, .03) == 0);
    assert(controller_trigger(983, .03) == 0);
    assert(controller_trigger(984, .03) < .0001);
    assert(controller_trigger(32767, .03) == 1);
    {   /* the light gun's trigger: each pull seen, whatever the frame's phase */
        Span click[] = {{100, 105}}, none[] = {{0, 0}};
        gun_case(click, 1, none, 0, "o");                                   /* a click under a frame */
        Span shot[] = {{100, 130}}, reload[] = {{135, 200}};
        gun_case(shot, 1, reload, 1, "ox");                                 /* a reload right after a shot */
        Span hold[] = {{100, 600}}, reload2[] = {{250, 280}};
        gun_case(hold, 1, reload2, 1, "oxo");                               /* a reload while firing, firing on */
        Span reload3[] = {{100, 120}}, shot2[] = {{125, 300}};
        gun_case(shot2, 1, reload3, 1, "xo");                               /* a shot right after a reload */
        Span held_long[] = {{100, 700}};
        gun_case(held_long, 1, none, 0, "o");                               /* held: one pull, as before */
        Span clicks[] = {{100, 110}, {200, 210}, {300, 310}};
        gun_case(clicks, 3, none, 0, "ooo");                                /* three quick clicks */
        Span quick_reload[] = {{100, 110}};
        gun_case(none, 0, quick_reload, 1, "x");                            /* a right click under a frame */
        Span l4[] = {{100, 130}, {400, 430}}, r4[] = {{250, 280}, {550, 580}};
        gun_case(l4, 2, r4, 2, "oxox");                                     /* shot, reload, shot, reload, fast */
        Span r5[] = {{100, 400}}, l5[] = {{200, 210}};
        gun_case(l5, 1, r5, 1, "xx");                                       /* left while the right is held: another pull off, a reload */
    }
    puts("controller transfer functions: passed");
}
