/* Pure controller transfer functions; raw axes use SDL's signed 16-bit range. */
#pragma once
#include <math.h>

static inline double controller_axis(int raw, double deadzone, double curve) {
    double x = raw < 0 ? raw / 32768.0 : raw / 32767.0;
    double magnitude = fabs(x);
    if (magnitude <= deadzone) return 0;
    magnitude = fmin(1.0, (magnitude - deadzone) / (1.0 - deadzone));
    return copysign(pow(magnitude, curve), x);
}

static inline double controller_trigger(int raw, double deadzone) {
    return fmax(0.0, controller_axis(raw, deadzone, 1.0));
}

/* The light gun's trigger and sight as the game gets them (Jurassic Park III). A reload is a new pull
 * of the trigger with the sight off the screen. The game runs at 30 frames a second, reads the
 * trigger's level once a frame and takes a pull a frame later (0x446f8: +0x14c, then +0x14b), with
 * the sight's position read in that later frame. So:
 * - every pull and every release lasts at least GUN_TRIGGER_MIN (a click under a frame was lost,
 *   and so was the release between a shot and a reload);
 * - after every pull the sight stays where it was, on the screen or off it, for GUN_SIGHT_HOLD:
 *   moved sooner, the game took the pull where the sight had gone (a reload right after a shot,
 *   a shot right after a reload: the one turned into the other, issue #35);
 * - a new pull (a press, or a reload) waits for a release that long, and for the sight to be
 *   where the pull wants it;
 * - back on the screen with the trigger still held from a reload, a new pull there. */
#define GUN_TRIGGER_MIN 0.05
#define GUN_SIGHT_HOLD 0.12
typedef struct {
    double since;                       /* seconds since the trigger the game gets last changed */
    double hold;                        /* seconds the sight stays as it was at the last pull */
    int fire;                           /* the trigger the game gets */
    int pull, pull_off;                 /* a new pull waiting (off the screen: a reload) */
    int pulled_off;                     /* the last pull was off the screen */
    int was_fire, was_off, was_off_out;
} GunTrigger;

/* fire: the player's trigger (left button, accelerator, right trigger); off: the reload (right
 * button, brake, left trigger); dt: seconds since the last call. Out: the trigger and whether the
 * sight is off the screen */
static inline void gun_trigger(GunTrigger *g, int fire, int off, double dt, int *fire_out, int *off_out) {
    g->since += dt;
    if (g->hold > 0) g->hold -= dt;
    if (off && !g->was_off) { g->pull = 1; g->pull_off = 1; }
    else if (fire && !g->was_fire && !(g->pull && g->pull_off)) { g->pull = 1; g->pull_off = off; }
    g->was_fire = fire;
    g->was_off = off;
    int off_now = g->hold > 0 ? g->pulled_off : off || (g->pull && g->pull_off);
    int want = g->pull ? !g->fire : (fire || off);
    if (g->pull && !g->fire && (g->hold > 0 || off_now != g->pull_off)) want = 0;   /* not there yet */
    if (want != g->fire && g->since >= GUN_TRIGGER_MIN) {
        g->fire = want;
        g->since = 0;
        if (want) {
            g->pulled_off = off_now;
            g->hold = GUN_SIGHT_HOLD;
            g->pull = 0;
        }
    }
    off_now = g->hold > 0 ? g->pulled_off : off || (g->pull && g->pull_off);
    if (g->was_off_out && !off_now && fire && g->fire && g->pulled_off && !g->pull) { g->pull = 1; g->pull_off = 0; }
    g->was_off_out = off_now;
    *fire_out = g->fire;
    *off_out = off_now;
}
