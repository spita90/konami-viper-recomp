/*
 * Enhanced ("conversion") mode: additions on top of the faithful port, the default mode (--classic
 * turns it off). The original mode is never affected: everything here is gated on g_enhanced, and
 * the enhanced mode keeps its own NVRAM (<binary>_enhanced_nvram.bin).
 *
 * What the game data needs (addresses, scripts) comes from the "enhanced" section of
 * games/<id>/game.json, through game_config.h:
 *   - setup: a scripted TEST MODE pass run on first launch after the calibration (free play);
 *   - blank_strings: game strings emptied in RAM, e.g. the "FREE PLAY" and "PRESS START BUTTON"
 *     captions. The game module is loaded by the kernel at runtime, so the strings are checked
 *     every frame and emptied whenever their original text is found (also after a reload);
 *   - hooks: addresses where the recompiled code calls rt_hook(). "attract" is the free-play
 *     branch of the credit display (a Konami library routine shared by the games): the game
 *     draws it only while no game is in progress, so it tells the attract mode apart.
 *     "projection" and "viewport" follow the gl library's writes of its projection slots and
 *     viewport, for the widescreen option; "name_index" and "name_confirm" sit in the rankings'
 *     name entry, typed on the keyboard (see name_entry); the wheel selects' hooks (named in
 *     the profile, e.g. "course_select") run every frame of their screen (see wheel selects);
 *   - widescreen: where the gl library keeps that state.
 */
#include "runtime.h"
#include "game_config.h"
#include "modes.h"
#include "wheel.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>

int g_enhanced;

/* attract detection: the frame at which the "attract" hook last ran */
#define ATTRACT_GRACE_FRAMES 30
static uint64_t g_frame, g_attract_frame;
static int g_attract, g_enh_log = -1;

int enh_in_attract(void) { return g_attract; }

/* port settings (<binary>_enhanced_settings.ini, see below); scale: 0 = AUTO, 1-6 = 1X-6X */
static struct { int fullscreen, show_fps, scale, aspect, filtering, renderer, frame_rate, shot_flash, win[4]; } g_set = { 0, 0, 0, 0, 0, 0, 0, 1, { 0 } };
#ifdef VIPER_MOBILE
#define DEFAULT_ASPECT 2                     /* a phone's screen: 16:9 until chosen otherwise */
#endif

/* FRAME RATE: frames a second at most (0 = the game's own); those above the fastest screen
 * connected are not offered */
static const int k_frame_rates[] = { 0, 60, 120 };
#define N_FRAME_RATES (int)(sizeof k_frame_rates / sizeof k_frame_rates[0])
static int g_refresh;
void enh_set_refresh(int hz) { g_refresh = hz; }
static int frame_rate_offered(int v) { return v == 0 || g_refresh <= 0 || v <= g_refresh + 1; }
static const char *frame_rate_text(char *buf, size_t n) {
    if (g_set.frame_rate == 0) return "ORIGINAL";
    snprintf(buf, n, "%d FPS", g_set.frame_rate);
    return buf;
}

/* ================================================================== draw distance */
/* GTI Club 2 keeps a course's scenery as blocks of groups of objects, each group with the distance
 * it is drawn to and, per level of detail, the distance up to which that level is used (the
 * format: games/gticlub2/game.json, draw_distance; docs/ARCHITECTURE.md). The game reads them
 * from the course data in RAM at every frame, so the enhanced mode multiplies them there by
 * DRAW_DISTANCE once the data is loaded: the detailed models up to farther, and the groups drawn
 * farther. Blocks of another kind (drawn distance 0) stay as they are. Fixed, no option (user,
 * 2026-11-19); the classic mode keeps the game's. */
#define DRAW_DISTANCE 2.0f

static uint32_t g_dd_hdr, g_dd_mark, g_dd_mark_word;   /* the data scaled, and a word of it as left */
static int g_dd_done;                                   /* that data is scaled */

/* the course data's blocks are where its header says, its groups within them: anything else is
 * not (yet) a loaded course */
static int course_valid(uint32_t hdr) {
    uint32_t size = LD32(hdr), n = LD32(hdr + 4);
    if (hdr < 0x1000 || hdr >= RAM_SIZE - 16 || size < 16 || size > 0x100000 || hdr + size > RAM_SIZE) return 0;
    if (n == 0 || n > 1024 || 8 + 4 * n > size) return 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t b = LD32(hdr + 8 + 4 * i);
        if (b < hdr || b + 20 > hdr + size) return 0;
    }
    return 1;
}

/* multiplies the course's distances by k; returns a word scaled. The low 16 bits are counts (the
 * distances are round numbers, their low mantissa bits 0): kept, so the distance keeps 7 bits of
 * mantissa (1.5X and 3X change those; with them lost, the game walked the data askew) */
static uint32_t course_scale(uint32_t hdr, float k) {
    uint32_t size = LD32(hdr), n = LD32(hdr + 4), mark = 0;
#define DD_SCALE(a) do { uint32_t w_ = LD32(a), v_; float f_; memcpy(&f_, &w_, 4); f_ *= k; memcpy(&v_, &f_, 4); \
                         ST32(a, (v_ & ~0xffffu) | (w_ & 0xffffu)); } while (0)
    for (uint32_t i = 0; i < n; i++) {
        uint32_t b = LD32(hdr + 8 + 4 * i), ng = LD16(b + 16);
        if (LD32(b + 12) == 0 || b + 18 + 2 * ng > hdr + size) continue;
        DD_SCALE(b + 12);
        if (!mark) mark = b + 12;
        for (uint32_t g = 0; g < ng; g++) {
            uint32_t a = b + 16 + 2 * LD16(b + 18 + 2 * g), nl = LD32(a) & 0xf;
            if (a + 16 + 4 * nl > hdr + size) continue;
            DD_SCALE(a);
            for (uint32_t l = 0; l < nl; l++) DD_SCALE(a + 16 + 4 * l);
        }
    }
#undef DD_SCALE
    return mark;
}

/* every frame: new course data comes as the game has it, and is then scaled once */
static void draw_distance_tick(void) {
    if (!GAME_ENH_DRAW_TABLE) return;
    uint32_t hdr = LD32(GAME_ENH_DRAW_TABLE);
    if (hdr != g_dd_hdr || (g_dd_mark && LD32(g_dd_mark) != g_dd_mark_word)) {
        g_dd_hdr = hdr;                      /* another course, or the same loaded again */
        g_dd_mark = 0;
        g_dd_done = 0;
    }
    if (g_dd_done || !course_valid(hdr)) return;
    uint32_t mark = course_scale(hdr, DRAW_DISTANCE);
    g_dd_done = 1;
    g_dd_mark = mark;
    g_dd_mark_word = mark ? LD32(mark) : 0;
    if (g_enh_log) rt_log("enhanced: draw distance x%.1f on the course data at %06x\n", (double)DRAW_DISTANCE, hdr);
}

/* ================================================================== widescreen */
/* The games draw a 512x384 picture through Konami's gl library, which keeps its state at fixed
 * addresses: two projection slots (perspective for the 3D, orthographic for the 2D), each with
 * six matrix terms (row 0 first) and the frustum they come from (left, right, bottom, top, near,
 * far), and the viewport (x scale, x centre, y scale, y centre). The library culls objects
 * against that frustum and clips to it.
 * A picture k times wider (Hor+: same vertical field of view) keeps every pixel where it was:
 * row 0 of each projection is divided by k and the viewport x scale multiplied by k, which
 * cancel out on screen, while the frustum is widened k times around its centre. The game then
 * draws the same picture plus what lies left and right of it, at x from -M to 512 + M; the
 * Voodoo core renders the displayed buffers with a margin of M pixels on each side
 * (voodoo_set_wide). The HUD stays where it was, in the 4:3 centre.
 * The hooks follow every write of that state, so a new value is widened once; a change of the
 * option rescales what is already there. */
static const int k_wide_margin[] = { 0, 51, 85, 199 };      /* 4:3, 16:10, 16:9, 21:9 at 384 lines */
#define N_ASPECTS 4
void voodoo_set_wide(int margin);
static double g_wide_k = 1.0;                /* wanted: picture width / 512 */
static double g_slot_k[2], g_vp_k;           /* applied to each projection slot / the viewport (0: unseen) */

static void widen_slot(int s, double f) {    /* f: new factor / applied factor */
    uint32_t m = GAME_ENH_WIDE_PROJ_MATRIX + 24 * s, fr = GAME_ENH_WIDE_PROJ_FRUSTUM + 24 * s;
    double l = LDF32(fr), r = LDF32(fr + 4), mid = (l + r) / 2, half = (r - l) / 2;
    STF32(m, LDF32(m) / f);
    STF32(m + 4, LDF32(m + 4) / f);
    STF32(fr, mid - half * f);
    STF32(fr + 4, mid + half * f);
}

void voodoo_add_black_fill(unsigned rgb);
void voodoo_set_shot_flash(int on);
static const unsigned k_black_fills[] = GAME_ENH_WIDE_BLACK_FILLS;

static void set_aspect(int a) {              /* the Voodoo margin follows from the next frame */
    if (GAME_ENH_WIDE_VIEWPORT) voodoo_set_wide(k_wide_margin[a]);
}

/* floats of the game scaled by k (profile widescreen.scale_x): Jurassic Park III's gun position x
 * scale and on-screen limits, so that the whole widened picture is the gun's range and a shot in
 * the margins hits there (its ray uses the game's own 4:3 frustum). Written only over the module's
 * value or the one written before: not before the module is loaded, again if it is reloaded */
static const struct { uint32_t addr; float orig; } k_wide_scale_x[] = GAME_ENH_WIDE_SCALE_X;
static float g_scale_x_set[8];

static void wide_tick(int aspect) {         /* guest thread, every frame: follow the option */
    if (!GAME_ENH_WIDE_VIEWPORT) return;
    g_wide_k = (512.0 + 2 * k_wide_margin[aspect]) / 512.0;
    for (int i = 0; k_wide_scale_x[i].addr && i < 8; i++) {
        float v = LDF32(k_wide_scale_x[i].addr), want = (float)(k_wide_scale_x[i].orig * g_wide_k);
        if (v != want && (v == k_wide_scale_x[i].orig || (g_scale_x_set[i] != 0 && v == g_scale_x_set[i]))) {
            STF32(k_wide_scale_x[i].addr, want);
            g_scale_x_set[i] = want;
        }
    }
    for (int s = 0; s < 2; s++)
        if (g_slot_k[s] && g_slot_k[s] != g_wide_k) { widen_slot(s, g_wide_k / g_slot_k[s]); g_slot_k[s] = g_wide_k; }
    if (g_vp_k && g_vp_k != g_wide_k) {
        STF32(GAME_ENH_WIDE_VIEWPORT, LDF32(GAME_ENH_WIDE_VIEWPORT) * g_wide_k / g_vp_k);
        g_vp_k = g_wide_k;
    }
}

/* ================================================================== name entry */
/* The rankings' name entry picks each letter with the steering wheel: the game turns the wheel
 * position into an index on its wheel of characters (the profile's chars, then DEL and END), and
 * a pedal confirms it. In the enhanced mode the keyboard types the letters instead: the
 * "name_index" hook replaces the index the game took from the wheel with the chosen one, and the
 * "name_confirm" hook makes the confirmation check succeed once for each typed key (DEL and END
 * included: Backspace and Enter). Left/Right step through the wheel, and the game's own
 * confirmation (a pedal) still accepts the letter shown, for a gamepad.
 * The frontend queues the keys; the guest thread takes them at the hooks, one per call. */
#define NAME_GRACE_FRAMES 10
#define NAME_QUEUE 32
enum { NAME_STEP_LEFT = -1, NAME_STEP_RIGHT = -2 };
static volatile uint64_t g_name_frame;       /* the frame at which the "name_index" hook last ran */
static int g_name_idx, g_name_confirm;       /* guest thread: the index shown, a typed key to confirm */
static volatile int g_name_queue[NAME_QUEUE];
static _Atomic unsigned g_name_w, g_name_r;  /* written by the frontend / by the guest thread */

static int name_count(void) { return GAME_ENH_NAME_CHARS ? (int)strlen(GAME_ENH_NAME_CHARS) + 2 : 0; }

int enh_name_entry_active(void) {
    return g_enhanced && g_name_frame && g_frame - g_name_frame <= NAME_GRACE_FRAMES;
}

static void name_push(int v) {
    unsigned w = g_name_w;
    if (w - g_name_r >= NAME_QUEUE) return;          /* full: drop the key */
    g_name_queue[w % NAME_QUEUE] = v;
    g_name_w = w + 1;
}

/* a typed character ('\b' DEL, '\r' END): 1 if the wheel has it */
int enh_name_type(int ch) {
    if (!enh_name_entry_active()) return 0;
    const char *chars = GAME_ENH_NAME_CHARS;
    int n = name_count();
    if (ch >= 'a' && ch <= 'z') ch -= 'a' - 'A';
    int idx = ch == '\b' ? n - 2 : ch == '\r' ? n - 1 : -1;
    const char *p = ch > 0 && idx < 0 ? strchr(chars, ch) : NULL;
    if (p) idx = (int)(p - chars);
    if (idx < 0) return 0;
    name_push(idx);
    return 1;
}

void enh_name_step(int dir) {
    if (enh_name_entry_active()) name_push(dir < 0 ? NAME_STEP_LEFT : NAME_STEP_RIGHT);
}

static void name_index_hook(PPCContext *c) {
    int n = name_count();
    if (!n) return;
    if (!enh_name_entry_active()) {             /* a new name entry: start from the game's letter */
        uint32_t v = c->r[GAME_ENH_NAME_INDEX_REG];
        g_name_idx = v < (uint32_t)n ? (int)v : 0;
        g_name_confirm = 0;
        g_name_r = g_name_w;
        if (g_enh_log) rt_log("enhanced: name entry\n");
    }
    g_name_frame = g_frame;
    while (!g_name_confirm && g_name_r != g_name_w) {
        unsigned r = g_name_r;
        int v = g_name_queue[r % NAME_QUEUE];
        g_name_r = r + 1;
        if (v == NAME_STEP_LEFT) g_name_idx = (g_name_idx + n - 1) % n;
        else if (v == NAME_STEP_RIGHT) g_name_idx = (g_name_idx + 1) % n;
        else { g_name_idx = v; g_name_confirm = 1; }
    }
    c->r[GAME_ENH_NAME_INDEX_REG] = (uint32_t)g_name_idx;
    if (GAME_ENH_NAME_FIELD_REG >= 0) ST16(c->r[GAME_ENH_NAME_FIELD_REG] + GAME_ENH_NAME_FIELD_OFF, (uint32_t)g_name_idx);
}

static void name_confirm_hook(PPCContext *c) {
    if (!g_name_confirm) return;
    c->r[GAME_ENH_NAME_CONFIRM_REG] = 1;
    g_name_confirm = 0;
}

/* ================================================================== wheel selects */
/* Some selection screens take the choice from the wheel position (zones of the steering range):
 * the course select, and GTI Club 2's transmission select. With a key the choice springs back as
 * soon as it is released. In the enhanced mode, while such a screen's hook runs, Left/Right step
 * through the profile's wheel positions (one inside each choice's zone, from left to right) and
 * the frontend holds the wheel there: the game itself still makes the choice, with its sounds
 * and animations. Each screen starts at the position nearest the centre, as the wheel at rest. */
typedef struct { const char *hook; int count; double pos[16]; } WheelSelect;   /* tools/game.py: up to 16 */
static const WheelSelect k_wsel[] = GAME_ENH_WHEEL_SELECTS;
static volatile uint64_t g_wsel_frame;      /* the frame at which a wheel select's hook last ran */
static volatile int g_wsel, g_wsel_idx;     /* which one (k_wsel), the chosen position */

int enh_wheel_select_active(void) {
    return g_enhanced && g_wsel_frame && g_frame - g_wsel_frame <= NAME_GRACE_FRAMES;
}

void enh_wheel_select_step(int dir) {
    int i = g_wsel_idx + (dir < 0 ? -1 : 1);
    if (enh_wheel_select_active() && i >= 0 && i < k_wsel[g_wsel].count) g_wsel_idx = i;
}

double enh_wheel_select_pos(void) { return k_wsel[g_wsel].pos[g_wsel_idx]; }

static void wheel_select_hook(int w) {
    if (!enh_wheel_select_active() || g_wsel != w) {      /* a new screen: the wheel at rest */
        const WheelSelect *s = &k_wsel[w];
        int c = 0;
        for (int i = 1; i < s->count; i++)
            if (fabs(s->pos[i]) < fabs(s->pos[c])) c = i;
        g_wsel_idx = c;
        g_wsel = w;
        if (g_enh_log) rt_log("enhanced: %s\n", s->hook);
    }
    g_wsel_frame = g_frame;
}

/* ================================================================== live NETWORK ID change */
/* Link play (net.c) gives a node its NETWORK ID, and takes it back to 1, without a restart, the
 * way the game's own TEST MODE item does: the ID bits of the NVRAM option block change, in the
 * NVRAM and in the game's RAM copy of it (both checksums fixed: GTI Club 2 compares them in the
 * attract mode), then the game's set-ID routine (network.hot.set_id, argument ID - 1) updates
 * its copy and has the link task recompute its slot. It runs from the net_set_id hook, at the
 * entry of the per-frame packet send (a game task, between calls), in the attract mode only;
 * the registers are kept as they were. */
static void menu_to_main(void);

static void options_ram_fix(uint32_t base) {
    uint32_t sum = 0;
    for (int o = GAME_NVRAM_OPT_START; o < GAME_NVRAM_OPT_CSUM; o += 2) sum += LD16(base + (uint32_t)o);
    uint16_t cs = (uint16_t)(0xffff - sum);
    ST8(base + GAME_NVRAM_OPT_CSUM, cs >> 8);
    ST8(base + GAME_NVRAM_OPT_CSUM + 1, cs & 0xff);
}

static void net_set_id_hook(PPCContext *c) {
    int id = net_hot_target();
    if (!id || !GAME_NET_HOT_SET_ID || !GAME_NETWORK_ID_ADDR || !enh_lobby_ready()) return;
    uint8_t *nv = hw_nvram();
    uint32_t ram = GAME_NET_HOT_OPTIONS_RAM + GAME_NETWORK_ID_ADDR;
    nv[GAME_NETWORK_ID_ADDR] = (uint8_t)((nv[GAME_NETWORK_ID_ADDR] & 0x3f) | (id - 1) << 6);
    hw_nvram_options_fix(nv);
    ST8(ram, (LD8(ram) & 0x3f) | (uint32_t)(id - 1) << 6);
    options_ram_fix(GAME_NET_HOT_OPTIONS_RAM);
    PPCContext saved = *c;
    c->r[3] = (uint32_t)(id - 1);
    rt_call(c, GAME_NET_HOT_SET_ID);
    *c = saved;
    rt_log("enhanced: NETWORK ID %d set live\n", id);
    net_hot_switched(id);
    if (id == 1) menu_to_main();                 /* out of the session: the main menu */
}

typedef struct { uint32_t addr; const char *name; } Hook;
static const Hook k_hooks[] = GAME_ENH_HOOKS;
enum { HOOK_NONE, HOOK_ATTRACT, HOOK_PROJECTION, HOOK_VIEWPORT, HOOK_NAME_INDEX, HOOK_NAME_CONFIRM, HOOK_WHEEL_SELECT, HOOK_NET_SET_ID,
       HOOK_CAR_MARKER, HOOK_CAR_SELECT, HOOK_CAR_DRAW, HOOK_CAR_EFFECT, HOOK_START_STAGE, HOOK_SOUND_CMD };
#define NHOOKS (sizeof k_hooks / sizeof k_hooks[0])

/* the kind of the hook at pc, and for a wheel select its entry in k_wsel (*arg); the names are
 * resolved once, so a call only compares addresses */
static int hook_kind(uint32_t pc, int *arg) {
    static signed char kind[NHOOKS], karg[NHOOKS];
    static int resolved;
    if (!resolved) {
        static const char *const names[] = { "", "attract", "projection", "viewport", "name_index", "name_confirm",
                                             "", "net_set_id", "car_marker", "car_select", "car_draw", "car_effect",
                                             "start_stage", "sound_cmd" };
        for (size_t i = 0; k_hooks[i].name; i++) {
            for (int k = 1; k < (int)(sizeof names / sizeof names[0]); k++)
                if (!strcmp(k_hooks[i].name, names[k])) kind[i] = (signed char)k;
            for (int w = 0; k_wsel[w].hook; w++)
                if (!strcmp(k_hooks[i].name, k_wsel[w].hook)) { kind[i] = HOOK_WHEEL_SELECT; karg[i] = (signed char)w; }
        }
        resolved = 1;
    }
    for (size_t i = 0; k_hooks[i].name; i++)
        if (k_hooks[i].addr == pc) { *arg = karg[i]; return kind[i]; }
    return HOOK_NONE;
}


#ifndef GAME_ENH_START_AREA                 /* a game_config.h from before (make recomp) */
#define GAME_ENH_START_AREA 0u
#define GAME_ENH_START_STAGE 0u
#endif
/* debugging: RT_START_AREA=n (RT_START_STAGE=m, default 1) starts each new game there, both
 * modes; the hook runs where the game has just set both to the first (profile start_stage) */
static void start_stage_hook(void) {
    static int area = -1, stage;
    if (area < 0) {
        const char *a = getenv("RT_START_AREA"), *s = getenv("RT_START_STAGE");
        area = a ? atoi(a) : 0;
        stage = s ? atoi(s) : 1;
    }
    if (area < 1 || !GAME_ENH_START_AREA) return;
    ST16(GAME_ENH_START_AREA, (uint32_t)(area - 1));
    ST16(GAME_ENH_START_STAGE, (uint32_t)(stage > 0 ? stage - 1 : 0));
    rt_log("start: AREA %d STAGE %d (RT_START_AREA)\n", area, stage > 0 ? stage : 1);
}

#ifndef GAME_ENH_MUTE_CMD                   /* a game_config.h from before (make recomp) */
#define GAME_ENH_MUTE_CMD 0u
#define GAME_ENH_MUTE_NVRAM 0u
#define GAME_ENH_MUTE_BIT 0
#endif
/* a sound command muted while its NVRAM bit is clear (profile sound_mute: Thrill Drive 2's scream,
 * whose TEST MODE switch the game reads only in the attract, issue #37). The hook is where the sound
 * module's queue (0x9a0208) has stored the command at r4 + r5 and is about to store the next index,
 * r0: left at this one, the command is never read */
static void sound_cmd_hook(PPCContext *c) {
    if (GAME_ENH_MUTE_CMD && LD32(c->r[4] + c->r[5]) == GAME_ENH_MUTE_CMD &&
        !(hw_nvram()[GAME_ENH_MUTE_NVRAM] >> GAME_ENH_MUTE_BIT & 1))
        c->r[0] = c->r[5] >> 2;
}

void rt_hook(PPCContext *c, uint32_t pc) {
    if (interp_hook(c, pc)) return;          /* frames in between (interp.c) */
    int arg = 0;
    switch (hook_kind(pc, &arg)) {
    case HOOK_NAME_INDEX: if (g_enhanced) name_index_hook(c); break;
    case HOOK_NAME_CONFIRM: if (g_enhanced) name_confirm_hook(c); break;
    case HOOK_WHEEL_SELECT: if (g_enhanced) wheel_select_hook(arg); break;
    case HOOK_NET_SET_ID: if (g_enhanced) net_set_id_hook(c); break;
    case HOOK_CAR_MARKER: if (g_enhanced) modes_car_marker(c); break;
    case HOOK_CAR_SELECT: if (g_enhanced) modes_car_select(c); break;
    case HOOK_CAR_DRAW: if (g_enhanced) modes_car_draw(c); break;
    case HOOK_CAR_EFFECT: if (g_enhanced) modes_car_effect(c); break;
    case HOOK_ATTRACT: g_attract_frame = g_frame ? g_frame : 1; break;
    case HOOK_START_STAGE: start_stage_hook(); break;
    case HOOK_SOUND_CMD: if (g_enhanced) sound_cmd_hook(c); break;
    case HOOK_PROJECTION: {                  /* the current slot has just been written */
        uint32_t s = LD8(GAME_ENH_WIDE_PROJ_SLOT);
        if (!g_enhanced || s > 1) break;
        g_slot_k[s] = 1.0;
        if (g_wide_k != 1.0) { widen_slot((int)s, g_wide_k); g_slot_k[s] = g_wide_k; }
        break;
    }
    case HOOK_VIEWPORT:
        if (!g_enhanced) break;
        g_vp_k = g_wide_k;
        if (g_wide_k != 1.0) STF32(GAME_ENH_WIDE_VIEWPORT, LDF32(GAME_ENH_WIDE_VIEWPORT) * g_wide_k);
        break;
    default: break;
    }
}

typedef struct { uint32_t addr; const char *text; } BlankString;
static const BlankString k_blank[] = GAME_ENH_BLANK_STRINGS;

/* RT_ENH_BLANK="addr:text,addr:text" adds strings at run time (for finding new ones) */
static BlankString g_extra[16];
static int g_nextra = -1;

static void parse_extra(void) {
    g_nextra = 0;
    const char *e = getenv("RT_ENH_BLANK");
    while (e && *e && g_nextra < 16) {
        char *colon;
        uint32_t addr = (uint32_t)strtoul(e, &colon, 16);
        if (*colon != ':') break;
        const char *text = colon + 1, *end = strchr(text, ',');
        size_t n = end ? (size_t)(end - text) : strlen(text);
        char *copy = malloc(n + 1);
        memcpy(copy, text, n);
        copy[n] = 0;
        g_extra[g_nextra++] = (BlankString){ addr, copy };
        e = end ? end + 1 : text + n;
    }
}

static void blank(const BlankString *b) {
    size_t n = strlen(b->text);
    uint32_t a = b->addr & RAM_MASK;      /* Xtrial's strings are in the RAM mirror (0x01xxxxxx) */
    if (!n || b->addr >= RAM_LIMIT || a + n >= RAM_SIZE) return;
    if (memcmp(g_ram + a, b->text, n) == 0) g_ram[a] = 0;
}

/* Text textures with typos (Thrill Drive 2's Italian "per Tasmissone Maniale"): the profile's
 * text_fixes rebuild a band of rows of the texture in VRAM from columns of the same band (and an
 * n turned upside down for a u). A band is recognised by the CRC-32 of its original pixels,
 * checked every 16 frames: the textures are loaded once, at boot, and a patched band no longer
 * matches. Only in the enhanced mode. */
typedef struct { int16_t x0, x1, y0, y1; } FixSpan;     /* y0 < 0: plain columns x0..x1 */
typedef struct { uint32_t addr, stride; int y0, y1; uint32_t crc; int fit0, fit1, nspans; FixSpan span[24]; } TextFix;
static const TextFix k_text_fix[] = GAME_ENH_TEXT_FIXES;

static uint32_t crc32_buf(const uint8_t *p, size_t n) {
    static uint32_t table[256];
    if (!table[1])
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
    uint32_t c = 0xffffffffu;
    while (n--) c = table[(c ^ *p++) & 0xff] ^ (c >> 8);
    return ~c;
}

static void text_fix_tick(void) {
    if (!k_text_fix[0].addr || g_frame % 16) return;
    uint32_t size;
    const uint8_t *vram = voodoo_vram(&size);
    for (const TextFix *f = k_text_fix; f->addr; f++) {
        size_t band = (size_t)(f->y1 - f->y0) * f->stride;
        if (!vram || f->addr + (size_t)f->y1 * f->stride > size) continue;
        if (crc32_buf(vram + f->addr + (size_t)f->y0 * f->stride, band) != f->crc) continue;
        enum { MAXW = 512, MAXH = 64 };
        static uint8_t src[MAXH * 256], line[MAXH * MAXW];
        if (f->stride > 256 || f->y1 - f->y0 > MAXH) continue;
        uint8_t *dst = voodoo_vram_for_write() + f->addr + (size_t)f->y0 * f->stride;
        memcpy(src, dst, band);
        memset(line, 0, sizeof line);
        int x = 0;                               /* the new line, left to right */
        for (int i = 0; i < f->nspans; i++) {
            const FixSpan *s = &f->span[i];
            int w = s->x1 - s->x0;
            if (x + w > MAXW) break;
            for (int y = 0; y < f->y1 - f->y0; y++) {
                uint8_t *d = line + (size_t)y * MAXW + x;
                if (s->y0 < 0) memcpy(d, src + (size_t)y * f->stride + s->x0, (size_t)w);
                else if (y + f->y0 >= s->y0 && y + f->y0 < s->y1)   /* turned by 180 degrees in its rectangle */
                    for (int k = 0; k < w; k++)
                        d[k] = src[(size_t)(s->y1 - 1 - (y + f->y0) + s->y0 - f->y0) * f->stride + s->x1 - 1 - k];
            }
            x += w;
        }
        /* into columns fit0..fit1, where the game draws the line from: squeezed (linearly) if wider */
        int fw = f->fit1 - f->fit0;
        memset(dst, 0, band);
        for (int j = 0; j < fw && j < x; j++)
            for (int y = 0; y < f->y1 - f->y0; y++) {
                const uint8_t *l = line + (size_t)y * MAXW;
                uint8_t *d = dst + (size_t)y * f->stride + f->fit0 + j;
                if (x <= fw) { *d = l[j]; continue; }
                int p = (int)(((2 * j + 1) * x - fw) * 128 / fw);      /* source position, 1/256 column */
                int c = p < 0 ? 0 : p >> 8, t = p < 0 ? 0 : p & 255;
                *d = (uint8_t)((l[c] * (256 - t) + (c + 1 < x ? l[c + 1] : 0) * t) >> 8);
            }
        if (g_enh_log) rt_log("enhanced: text texture fixed at %06x\n", f->addr);
    }
}

/* RT_NVRAM_POKE="seconds:addr=value,..." writes NVRAM bytes (and fixes the checksum) at run time */
static void nvram_poke_tick(void) {
    static const char *next = (const char *)-1;
    if (next == (const char *)-1) next = getenv("RT_NVRAM_POKE");
    while (next && *next) {
        char *p;
        double t = strtod(next, &p);
        if (*p != ':' || (double)rt_now() / CPU_HZ < t) return;
        uint32_t addr = (uint32_t)strtoul(p + 1, &p, 16);
        uint32_t val = *p == '=' ? (uint32_t)strtoul(p + 1, &p, 16) : 0;
        if (addr < 0x1ff0) { hw_nvram()[addr] = (uint8_t)val; hw_nvram_options_fix(hw_nvram()); rt_log("enhanced: NVRAM %04x = %02x\n", addr, val); }
        next = *p == ',' ? p + 1 : NULL;
    }
}

static void font_from_vram(void);

static void menu_tick(void);
static void net_tick(void);
static void scripted_menu(void);
static void fps_tick(const uint32_t *buf, int w, int h);
static int count_game_options(void);

/* called at every published frame, on the guest thread */
void enh_on_frame(const uint32_t *buf, int w, int h) {
    if (!g_enhanced) return;
    g_frame++;
    fps_tick(buf, w, h);
    if (g_enh_log < 0) g_enh_log = getenv("RT_ENH_LOG") != NULL;
    int attract = g_attract_frame && g_frame - g_attract_frame <= ATTRACT_GRACE_FRAMES;
    if (attract != g_attract && g_enh_log) rt_log("enhanced: %s\n", attract ? "attract mode" : "game in progress");
    g_attract = attract;
    modes_tick(attract);
    wide_tick(g_set.aspect);
    draw_distance_tick();
    menu_tick();
    net_tick();
    scripted_menu();
    nvram_poke_tick();
    text_fix_tick();
    if (GAME_ENH_FONT_VRAM && !(g_frame & 15)) font_from_vram();     /* until it is there */
    if (g_nextra < 0) parse_extra();
    for (const BlankString *b = k_blank; b->text; b++) blank(b);
    for (int i = 0; i < g_nextra; i++) blank(&g_extra[i]);
}

/* ================================================================== game font (A8 texture) */
/* The pages (A8 textures of one game file) are stacked into one atlas. Each size is a grid of
 * fixed cells with one entry per row of characters (a space marks an unused cell); the glyphs
 * themselves are proportional, so each one gets its ink width. Sizes are drawn at their scale,
 * sampling the atlas bilinearly (Thrill Drive 2 has a single size, drawn at three scales). */
typedef struct { int cw, ch; float scale; } FontSize;
typedef struct { int size, y; const char *chars; } FontRow;
static const FontSize k_font_sizes[] = GAME_ENH_FONT_SIZES;
static const FontRow k_font_rows[] = GAME_ENH_FONT_ROWS;
static const uint32_t k_font_pages[] = GAME_ENH_FONT_PAGES;
enum { FONT_LARGE, FONT_MEDIUM, FONT_SMALL, FONT_NSIZES };

typedef struct { int16_t x, y, w, h, twin; } Glyph;  /* ink bounds in the atlas; w = 0: missing;
                                                       twin: drawn again that many cell rows higher */
static uint8_t *g_font;                             /* GAME_ENH_FONT_W x (pages * PAGE_H) alpha */
static int g_font_h;
static Glyph g_glyph[FONT_NSIZES][128];

/* ================================================================== port settings */
/* <binary>_enhanced_settings.ini next to the executable (classic mode: <binary>_settings.ini,
 * the window only): options of the port itself (not of the game, which keeps its own in the
 * NVRAM). One "key = value" per line. */
void voodoo_set_scale(int n);
void voodoo_set_filtering(int mode);
static char g_settings_path[1024];

/* the render scale: the option, or for AUTO the smallest N whose 384·N lines cover the picture's
 * height on screen (a few lines short still count: a slight enlargement costs less than N + 1),
 * at most MAX_AUTO_SCALE. The frontend reports that height and the largest scale its renderer
 * takes (software: 2X). */
#define MAX_SCALE 6
#ifdef VIPER_MOBILE
#define MAX_AUTO_SCALE 2                     /* a phone: its battery and its heat before sharpness */
#else
#define MAX_AUTO_SCALE 3
#endif
#define AUTO_SCALE_STR(n) #n
#define AUTO_SCALE_TEXT_(n) AUTO_SCALE_STR(n)
#define AUTO_SCALE_TEXT AUTO_SCALE_TEXT_(MAX_AUTO_SCALE)      /* the settings file's comment */
static int g_disp_h, g_max_scale = 2, g_scale_applied;
static int effective_scale(void) {
    int n = g_set.scale ? g_set.scale : g_disp_h > 0 ? (g_disp_h + 384 - 1 - 16) / 384 : 1;
    if (!g_set.scale && n > MAX_AUTO_SCALE) n = MAX_AUTO_SCALE;
    return n < 1 ? 1 : n > g_max_scale ? g_max_scale : n;
}
static void apply_scale(void) {             /* the only place the render scale is set */
    int n = effective_scale();
    if (n != g_scale_applied) { g_scale_applied = n; voodoo_set_scale(n); }
}
void enh_set_display(int picture_h, int max_scale) {
    if (!g_enhanced) return;
    g_disp_h = picture_h;
    g_max_scale = max_scale < 1 ? 1 : max_scale > MAX_SCALE ? MAX_SCALE : max_scale;
    apply_scale();
}
static const char *const k_win_key[4] = { "window_x", "window_y", "window_width", "window_height" };

static void settings_load(void) {
    FILE *f = fopen(g_settings_path, "r");
    if (!f) return;
    char line[256], key[64];
    int v;
    while (fgets(line, sizeof line, f))
        if (sscanf(line, " %63[a-z_] = %d", key, &v) == 2) {
            if (!strcmp(key, "fullscreen")) g_set.fullscreen = v != 0;
            else if (!strcmp(key, "stick_response")) frontend_set_stick_response(v);
            else if (!strcmp(key, "crosshair")) frontend_set_crosshair(v, frontend_crosshair_size());
            else if (!strcmp(key, "crosshair_size")) frontend_set_crosshair(frontend_crosshair_color(), v);
            else if (!strcmp(key, "shot_flash")) g_set.shot_flash = v != 0;
            else if (!strcmp(key, "filtering")) g_set.filtering = v == 1;
            else if (!strcmp(key, "renderer")) g_set.renderer = v == 1;
            else if (!strcmp(key, "frame_rate"))
                for (int i = 0; i < N_FRAME_RATES; i++) { if (v == k_frame_rates[i]) g_set.frame_rate = v; }
            else if (!strcmp(key, "show_fps")) g_set.show_fps = v != 0;
            else if (!strcmp(key, "resolution")) g_set.scale = v < 0 || v > MAX_SCALE ? 0 : v;
            /* before AUTO: 1X was the default, so only a 2X is a choice to keep */
            else if (!strcmp(key, "render_scale")) g_set.scale = v == 2 ? 2 : 0;
            else if (!strcmp(key, "rumble_multiplier")) frontend_set_rumble_multiplier(v);
#ifdef VIPER_MOBILE
            else if (!strcmp(key, "steering")) frontend_set_steering_mode(v);
#endif
            else if (!strcmp(key, "aspect")) g_set.aspect = v < 0 || v >= N_ASPECTS ? 0 : v;
            else for (int i = 0; i < 4; i++) if (!strcmp(key, k_win_key[i])) g_set.win[i] = v;
        }
    fclose(f);
}

static void settings_save(void) {
    FILE *f = fopen(g_settings_path, "w");
    if (!f) { rt_log("enhanced: cannot write %s\n", g_settings_path); return; }
    fprintf(f, "# " GAME_TITLE "%s: port settings\n", g_enhanced ? ", enhanced mode" : "");
    if (g_enhanced) {
        fprintf(f, "fullscreen = %d\nshow_fps = %d\n", g_set.fullscreen, g_set.show_fps);
        fprintf(f, "# 0 = AUTO (from the window's height, up to " AUTO_SCALE_TEXT "X), 1-6 = 1X-6X; the software renderer stops at 2X\nresolution = %d\n", g_set.scale);
        fprintf(f, "# 0 = 4:3, 1 = 16:10, 2 = 16:9, 3 = 21:9\naspect = %d\n", g_set.aspect);
        fprintf(f, "stick_response = %d\n", frontend_stick_response());
        if (GAME_LIGHTGUN)
            fprintf(f, "# the gun's sight: 0 = the system's pointer, 1-6 = white, red, green, yellow, cyan, magenta, 7 = none\n"
                       "crosshair = %d\n# 0-2 = small, medium, large\ncrosshair_size = %d\n",
                    frontend_crosshair_color(), frontend_crosshair_size());
        if (GAME_LIGHTGUN)
            fprintf(f, "# the screen's flash at each shot (the optical gun's): 1 = on, as the original, 0 = off\n"
                       "shot_flash = %d\n", g_set.shot_flash);
        fprintf(f, "rumble_multiplier = %d\n", frontend_rumble_multiplier());
#ifdef VIPER_MOBILE
        if (frontend_tilt_available()) fprintf(f, "# touch controls: 0 = the steering stick, 1 = tilt the device\nsteering = %d\n", frontend_steering_mode());
#endif
        fprintf(f, "# 0 = original (the game's smoothing), 1 = disabled (enlarged textures and the picture not smoothed)\nfiltering = %d\n", g_set.filtering);
        fprintf(f, "# 0 = hardware (GPU, when this computer has OpenGL 3.3), 1 = software\nrenderer = %d\n", g_set.renderer);
        if (interp_supported())
            fprintf(f, "# frames in between (hardware renderer): 0 = original, 60 or 120 = at most that many a second\n"
                       "frame_rate = %d\n", g_set.frame_rate);
    }
    if (g_set.win[2])
        for (int i = 0; i < 4; i++) fprintf(f, "%s = %d\n", k_win_key[i], g_set.win[i]);
    fclose(f);
}

int enh_filtering(void) { return g_enhanced ? g_set.filtering : 0; }
int enh_want_gpu(void) { return g_enhanced && g_set.renderer == 0; }
/* the GPU renderer failed to start (the frontend's guard, iOS): SOFTWARE from now on, as chosen */
#ifdef VIPER_MOBILE
void enh_renderer_software(void) { if (g_enhanced && !g_set.renderer) { g_set.renderer = 1; settings_save(); } }
#endif
int enh_frame_rate(void) { return g_enhanced ? g_set.frame_rate : 0; }
int enh_want_fullscreen(void) { return g_enhanced && g_set.fullscreen; }
void enh_set_fullscreen(int on) { if (g_enhanced && g_set.fullscreen != !!on) { g_set.fullscreen = !!on; settings_save(); } }

/* the window (both modes): x, y, width, height of the last normal window, 0 if none saved */
int enh_want_window(int *r) {
    const int *v = g_set.win;
    if (v[2] < 320 || v[3] < 240 || v[2] > 16384 || v[3] > 16384 ||
        abs(v[0]) > 1000000 || abs(v[1]) > 1000000) return 0;
    memcpy(r, v, sizeof g_set.win);
    return 1;
}
void enh_set_window(const int *r) {
    if (!memcmp(g_set.win, r, sizeof g_set.win)) return;
    memcpy(g_set.win, r, sizeof g_set.win);
    settings_save();
}

static void font_build(uint8_t *atlas, int npages);

void enh_init(const char *work, const char *settings) {
    snprintf(g_settings_path, sizeof g_settings_path, "%s", settings);
#ifdef VIPER_MOBILE
    g_set.aspect = DEFAULT_ASPECT;
#endif
    settings_load();                     /* also in classic mode: its own file, the window */
    /* classic mode has no menu to choose the gun's sight: the white one, medium (issue #35: the
     * system's black pointer was hard to see in the dark stages) */
    if (!g_enhanced && GAME_LIGHTGUN) frontend_set_crosshair(1, 1);
    if (!g_enhanced) return;
    count_game_options();
    apply_scale();
    set_aspect(g_set.aspect);
    for (int i = 0; k_black_fills[i]; i++) voodoo_add_black_fill(k_black_fills[i]);
    voodoo_set_filtering(enh_filtering());
    if (GAME_LIGHTGUN) voodoo_set_shot_flash(g_set.shot_flash);
    const char *file = GAME_ENH_FONT_FILE;
    if (!file) return;                      /* none, or one taken from the VRAM (font_from_vram) */
    char path[1024];
    snprintf(path, sizeof path, "%s/fs/%s", work, file);
    int npages = (int)(sizeof k_font_pages / sizeof k_font_pages[0]);
    size_t page = (size_t)GAME_ENH_FONT_W * GAME_ENH_FONT_PAGE_H;
    uint8_t *atlas = malloc(page * npages);
    FILE *f = fopen(path, "rb");
    int ok = f != NULL;
    for (int i = 0; ok && i < npages; i++)
        ok = !fseek(f, (long)k_font_pages[i], SEEK_SET) && fread(atlas + page * i, 1, page, f) == page;
    if (f) fclose(f);
    if (!ok) { rt_log("enhanced: cannot read the menu font from %s\n", path); free(atlas); return; }
#if GAME_ENH_FONT_FLIP
    for (int i = 0; i < npages; i++)           /* pages stored bottom row first: turn them upright */
        for (int y = 0; y < GAME_ENH_FONT_PAGE_H / 2; y++) {
            uint8_t *a = atlas + page * i + (size_t)y * GAME_ENH_FONT_W;
            uint8_t *b = atlas + page * i + (size_t)(GAME_ENH_FONT_PAGE_H - 1 - y) * GAME_ENH_FONT_W;
            for (int x = 0; x < GAME_ENH_FONT_W; x++) { uint8_t t = a[x]; a[x] = b[x]; b[x] = t; }
        }
#endif
    font_build(atlas, npages);
}

/* the glyphs of each size from the atlas, then the font is there (g_font, last: the frontend's
 * thread draws with it) */
static void font_build(uint8_t *atlas, int npages) {
    g_font_h = GAME_ENH_FONT_PAGE_H * npages;
    for (const FontRow *r = k_font_rows; r->size >= 0; r++) {
        const FontSize *fs = &k_font_sizes[r->size];
        int col = 0;
        for (const char *p = r->chars; *p; p++, col++) {
            if (*p == ' ' || (unsigned char)*p >= 128) continue;
            int cx = col * fs->cw, lo = fs->cw, hi = -1;
            for (int x = 0; x < fs->cw && cx + x < GAME_ENH_FONT_W; x++)
                for (int y = 0; y < fs->ch && r->y + y < g_font_h; y++)
                    if (atlas[(r->y + y) * GAME_ENH_FONT_W + cx + x] > 40) { if (x < lo) lo = x; if (x > hi) hi = x; break; }
            if (hi >= lo) g_glyph[r->size][(unsigned char)*p] = (Glyph){ (int16_t)(cx + lo), (int16_t)r->y, (int16_t)(hi - lo + 1), (int16_t)fs->ch, 0 };
        }
    }
    for (int z = 0; z < FONT_NSIZES; z++)      /* no colon (Thrill Drive 2): two full stops */
        if (!g_glyph[z][':'].w && g_glyph[z]['.'].w) {
            g_glyph[z][':'] = g_glyph[z]['.'];
            g_glyph[z][':'].twin = (int16_t)(k_font_sizes[z].ch * 3 / 8);
        }
    g_font = atlas;
}

/* A font the game keeps in the VRAM, not in a file it can be read from (Code One Dispatch: AI44,
 * the alpha in the high nibble): copied once the game has loaded it, the texture's CRC-32 telling */
static void font_from_vram(void) {
    if (g_font) return;
    uint32_t size;
    const uint8_t *vram = voodoo_vram(&size);
    size_t n = (size_t)GAME_ENH_FONT_W * GAME_ENH_FONT_PAGE_H;
    if (!vram || GAME_ENH_FONT_VRAM + n > size || crc32_buf(vram + GAME_ENH_FONT_VRAM, n) != GAME_ENH_FONT_VRAM_CRC) return;
    uint8_t *atlas = malloc(n);
    if (!atlas) return;
    for (size_t i = 0; i < n; i++) atlas[i] = (uint8_t)((vram[GAME_ENH_FONT_VRAM + i] >> 4) * 17);
    font_build(atlas, 1);
    if (g_enh_log) rt_log("enhanced: menu font from the VRAM at %06x\n", GAME_ENH_FONT_VRAM);
}


static int font_px(int z, int v) { return (int)(v * k_font_sizes[z].scale + 0.5f); }
static int font_height(int z) { return font_px(z, k_font_sizes[z].ch); }
static int glyph_space(int z) { return font_px(z, k_font_sizes[z].cw / 2); }
static int glyph_gap(int z) { return font_px(z, k_font_sizes[z].cw / 8 + 1); }
static int glyph_width(int z, const Glyph *g) { return font_px(z, g->w); }

static int text_width(int z, const char *s) {
    int w = 0;
    for (; *s; s++) {
        const Glyph *g = &g_glyph[z][(unsigned char)*s & 127];
        w += g->w ? glyph_width(z, g) + glyph_gap(z) : glyph_space(z);
    }
    return w;
}

/* the GPU renderer draws the overlay on a layer of its own, transparent where nothing is drawn:
 * premultiplied alpha, so the same "over" gives its colour and its alpha grows */
static int g_layer, g_layer_drawn;

static void blend(uint32_t *px, uint32_t rgb, int a) {
    uint32_t d = *px;
    int r = (((rgb >> 16) & 255) * a + ((d >> 16) & 255) * (255 - a)) / 255;
    int g = (((rgb >> 8) & 255) * a + ((d >> 8) & 255) * (255 - a)) / 255;
    int b = ((rgb & 255) * a + (d & 255) * (255 - a)) / 255;
    uint32_t alpha = 0xff;
    if (g_layer) {
        alpha = (uint32_t)(a + (int)(d >> 24) * (255 - a) / 255);
        g_layer_drawn = 1;
    }
    *px = (alpha << 24) | (uint32_t)(r << 16) | (uint32_t)(g << 8) | (uint32_t)b;
}

/* alpha of glyph g at (u, v) in glyph pixels, bilinear */
static int glyph_alpha(const Glyph *g, float u, float v) {
    int x0 = (int)floorf(u), y0 = (int)floorf(v);   /* floor: u, v start at -1/4 at 2X */
    float fx = u - x0, fy = v - y0;
    int a[4];
    for (int k = 0; k < 4; k++) {
        int x = x0 + (k & 1), y = y0 + (k >> 1);
        a[k] = (x < 0 || y < 0 || x >= g->w || y >= g->h) ? 0 : g_font[(g->y + y) * GAME_ENH_FONT_W + g->x + x];
    }
    return (int)((a[0] * (1 - fx) + a[1] * fx) * (1 - fy) + (a[2] * (1 - fx) + a[3] * fx) * fy + 0.5f);
}

/* The overlay is laid out in logical units, 384 lines high (512 wide, or wider in widescreen);
 * on a scaled frame (resolution option) the primitives map them to the real pixels, g_ui real
 * pixels per logical one. */
static float g_ui = 1.0f;
static int g_fbw, g_fbh;

static void draw_text(uint32_t *fb, int w, int h, int z, int x, int y, const char *s, uint32_t rgb) {
    (void)w; (void)h;
    float inv = 1.0f / (k_font_sizes[z].scale * g_ui);
    float fx = x * g_ui;
    int py0 = (int)(y * g_ui + 0.5f);
    for (; *s; s++) {
        const Glyph *g = &g_glyph[z][(unsigned char)*s & 127];
        if (!g->w) { fx += glyph_space(z) * g_ui; continue; }
        int gw = (int)(glyph_width(z, g) * g_ui + 0.5f), gh = (int)(font_px(z, g->h) * g_ui + 0.5f);
        int px0 = (int)(fx + 0.5f), off0 = (int)(2 * g_ui + 0.5f);
        for (int pass = 0; pass < 4; pass++) {      /* drop shadow, then the glyph (and its twin) */
            int off = pass & 1 ? 0 : off0, up = pass & 2 ? (int)(font_px(z, g->twin) * g_ui + 0.5f) : 0;
            uint32_t col = pass & 1 ? rgb : 0x000000;
            if (up == 0 && pass >= 2) continue;
            for (int gy = 0; gy < gh; gy++) {
                int py = py0 + gy + off - up;
                if (py < 0 || py >= g_fbh) continue;
                for (int gx = 0; gx < gw; gx++) {
                    int px = px0 + gx + off;
                    if (px < 0 || px >= g_fbw) continue;
                    int a = inv == 1.0f ? g_font[(g->y + gy) * GAME_ENH_FONT_W + g->x + gx]
                                        : glyph_alpha(g, (gx + 0.5f) * inv - 0.5f, (gy + 0.5f) * inv - 0.5f);
                    if (!(pass & 1)) a = a * 3 / 5;
                    if (a) blend(&fb[py * g_fbw + px], col, a);
                }
            }
        }
        fx += (glyph_width(z, g) + glyph_gap(z)) * g_ui;
    }
}

static void draw_centered(uint32_t *fb, int w, int h, int z, int y, const char *s, uint32_t rgb) {
    draw_text(fb, w, h, z, (w - text_width(z, s)) / 2, y, s, rgb);
}

static void fill_rect(uint32_t *fb, int w, int h, int x0, int y0, int x1, int y1, int a, uint32_t rgb) {
    (void)w; (void)h;
    int X0 = (int)(x0 * g_ui), Y0 = (int)(y0 * g_ui), X1 = (int)(x1 * g_ui), Y1 = (int)(y1 * g_ui);
    for (int y = Y0 < 0 ? 0 : Y0; y < Y1 && y < g_fbh; y++)
        for (int x = X0 < 0 ? 0 : X0; x < X1 && x < g_fbw; x++) blend(&fb[y * g_fbw + x], rgb, a);
}

static void dim_rect(uint32_t *fb, int w, int h, int x0, int y0, int x1, int y1, int a) {
    fill_rect(fb, w, h, x0, y0, x1, y1, a, 0x000000);
}

/* a small triangle, centred on cx, its tip at the top (up) or at the bottom: the fonts have no
 * arrows */
#define ARROW_H 6
static void draw_arrow(uint32_t *fb, int w, int h, int cx, int y, int up, uint32_t rgb) {
    for (int r = 0; r < ARROW_H; r++) {
        int half = up ? r : ARROW_H - 1 - r;
        fill_rect(fb, w, h, cx - half - 1, y + r, cx + half + 1, y + r + 1, 255, rgb);
    }
}

/* the primitives for the EXTRA modes' HUD (modes.c), called from enh_draw_overlay */
void enh_hud_text(uint32_t *fb, int w, int h, int size, int x, int y, const char *s, uint32_t rgb) {
    if (!g_font) return;
    if (x < 0) draw_centered(fb, w, h, size, y, s, rgb);
    else draw_text(fb, w, h, size, x, y, s, rgb);
}
int enh_hud_text_width(int size, const char *s) { return text_width(size, s); }
int enh_hud_font_height(int size) { return font_height(size); }
void enh_hud_dim(uint32_t *fb, int w, int h, int x0, int y0, int x1, int y1, int a, uint32_t rgb) {
    fill_rect(fb, w, h, x0, y0, x1, y1, a, rgb);
}

#ifdef VIPER_MOBILE
/* the touch controls' labels (touch.c): text in the large game font, px_h pixels high with its
 * shadow; the width it takes in *w, 0 if there is no font (classic mode) */
int enh_label_width(const char *s, int px_h, int *w) {
    if (!g_font || px_h <= 0) return 0;
    float ui = (float)px_h / (float)(font_height(FONT_LARGE) + 2);
    *w = (int)((text_width(FONT_LARGE, s) + 2) * ui + 1.5f);
    return 1;
}

/* drawn premultiplied into a cleared w x h buffer, centred (the overlay's primitives, borrowed:
 * the same thread draws the overlay) */
void enh_label_draw(uint32_t *fb, int w, int h, const char *s, uint32_t rgb) {
    if (!g_font) return;
    float ui = g_ui;
    int fbw = g_fbw, fbh = g_fbh, layer = g_layer, drawn = g_layer_drawn;
    g_fbw = w;
    g_fbh = h;
    g_ui = (float)h / (float)(font_height(FONT_LARGE) + 2);
    g_layer = 1;
    int lw = (int)(w / g_ui + 0.5f);
    draw_text(fb, lw, h, FONT_LARGE, (lw - text_width(FONT_LARGE, s)) / 2, 0, s, rgb);
    g_ui = ui;
    g_fbw = fbw;
    g_fbh = fbh;
    g_layer = layer;
    g_layer_drawn = drawn;
}
#endif

/* ================================================================== fps counter */
/* frames the game drew (Voodoo buffer swaps) per real second: 30 on these games at full speed,
 * fewer on a host too slow for it (per emulated second it would always read 30). Distinct
 * pictures would undercount static screens and slow fades. With FRAME RATE, the frames in
 * between (the only ones shown then). */
static volatile int g_fps;
unsigned long long voodoo_swap_count(void);

static void fps_tick(const uint32_t *buf, int w, int h) {
    (void)buf; (void)w; (void)h;
    static unsigned long long last_swaps, last_between;
    static double t0 = -1, prev;
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    double t = ts.tv_sec + ts.tv_nsec * 1e-9;
    if (t0 < 0 || t - prev > 1.0) {                 /* start, or no frame for a second (pause) */
        t0 = t;
        last_swaps = voodoo_swap_count();
        last_between = interp_frames();
    } else if (t - t0 >= 1.0) {
        unsigned long long n = voodoo_swap_count(), b = interp_frames();
        /* with frames in between, those are the pictures shown */
        g_fps = (int)((double)(b != last_between ? b - last_between : n - last_swaps) / (t - t0) + 0.5);
        last_swaps = n;
        last_between = b;
        t0 = t;
    }
    prev = t;
}

/* ================================================================== game options (NVRAM fields) */
/* The TEST MODE settings the OPTIONS pages edit: a field of `bits` at `shift` in the byte (size 1)
 * or big-endian word (size 2) at `addr` of the option block. Values run from min to max by `step`
 * (0: 1); `values` holds "english|italian" labels, one per line (NULL: shown as numbers). */
typedef struct {
    int page; const char *label_en, *label_it; uint32_t addr; int size, shift, bits, min, max, language;
    const char *values;
    int step;
} GameOption;
static const GameOption k_game_options[] = GAME_ENH_GAME_OPTIONS;
#define MAX_GAME_OPTIONS 16
static int g_n_game_options;
static volatile int g_opt_value[MAX_GAME_OPTIONS];   /* staged values, edited by the menu */
static volatile int g_opt_dirty;

static int count_game_options(void) {
    while (g_n_game_options < MAX_GAME_OPTIONS && k_game_options[g_n_game_options].page >= 0) g_n_game_options++;
    return g_n_game_options;
}

static uint32_t field_get(const uint8_t *nv, const GameOption *o) {
    uint32_t v = o->size == 2 ? (uint32_t)(nv[o->addr] << 8 | nv[o->addr + 1]) : nv[o->addr];
    return (v >> o->shift) & ((1u << o->bits) - 1);
}

static void field_set(uint8_t *nv, const GameOption *o, uint32_t val) {
    uint32_t mask = ((1u << o->bits) - 1) << o->shift;
    uint32_t v = o->size == 2 ? (uint32_t)(nv[o->addr] << 8 | nv[o->addr + 1]) : nv[o->addr];
    v = (v & ~mask) | ((val << o->shift) & mask);
    if (o->size == 2) { nv[o->addr] = (uint8_t)(v >> 8); nv[o->addr + 1] = (uint8_t)v; }
    else nv[o->addr] = (uint8_t)v;
}

/* the label of value v in language lang (0 English, 1 Italian) */
static const char *option_value_text(const GameOption *o, int v, int lang, char *buf, size_t n) {
    if (!o->values) { snprintf(buf, n, "%d", v); return buf; }
    const char *p = o->values;
    for (int i = o->min; i < v && p; i++) { p = strchr(p, '\n'); if (p) p++; }
    if (!p) { snprintf(buf, n, "%d", v); return buf; }
    const char *bar = strchr(p, '|'), *end = strchr(p, '\n');
    if (!end) end = p + strlen(p);
    const char *s0 = lang && bar && bar < end ? bar + 1 : p, *s1 = lang || !bar || bar > end ? end : bar;
    snprintf(buf, n, "%.*s", (int)(s1 - s0), s0);
    return buf;
}

static void options_read(void) {
    const uint8_t *nv = hw_nvram();
    for (int i = 0; i < g_n_game_options; i++) {
        const GameOption *o = &k_game_options[i];
        int v = (int)field_get(nv, o), step = o->step > 0 ? o->step : 1;
        if (v < o->min || v > o->max || (v - o->min) % step) v = o->min;
        g_opt_value[i] = v;
    }
    g_opt_dirty = 0;
}

/* ================================================================== texts (English / Italian) */
/* The menus follow the game's language option (value 2 = Italian). The fonts have no accented
 * letters, so the Italian texts avoid them. */
enum { T_START, T_OPTIONS, T_CREDITS, T_QUIT, T_GAME, T_SOUND, T_DISPLAY, T_BACK, T_WINDOW, T_FULLSCREEN,
       T_SHOW_FPS, T_OFF, T_ON, T_LOADING, T_APPLYING, T_ORIGINAL_GAME, T_RECOMPILATION, T_VOODOO,
       T_PAUSE, T_RESUME, T_MAIN_MENU, T_RESOLUTION, T_ASPECT, T_FILTERING, T_RENDERER,
       T_MULTIPLAYER, T_HOST, T_JOIN, T_CLOSE_SESSION, T_LEAVE_SESSION, T_SESSION_CODE, T_SHARE, T_OPENING,
       T_PORT_FAIL, T_PORT_HAND, T_BEHIND_NAT, T_ENTER_CODE, T_TO_JOIN, T_TO_PASTE, T_JOINING, T_FULL,
       T_NO_ANSWER, T_CLOSED, T_BAD_CODE, T_PLAYER, T_YOU, T_FREE, T_LINKED, T_LOST, T_ARRIVING, T_IN_SESSION,
       T_OTHER_VERSION, T_EXTRA, T_OTHER_GAME, T_STICK_RESPONSE, T_CONTROLS, T_RUMBLE, T_FRAME_RATE, T_SUPPORT,
       T_STEERING, T_TOUCH, T_TILT, T_NEARBY_HOST, T_NEARBY_LOOKING, T_GAMES_NEARBY,
       T_LOCAL_DENIED, T_LOCAL_DENIED_HOW, T_GAME_GONE, T_LEAVE, T_CLOSE, T_STAY,
       T_DISCONNECTED, T_PASTE, T_JOIN_CODE,
       T_FFB, T_FFB_DEVICE, T_FFB_DIRECTION, T_FFB_TEST, T_FFB_DETECT, T_WHEEL_RANGE, T_WHEEL_DEADZONE, T_MAPPING,
       T_AUTO, T_NORMAL, T_INVERTED, T_RESET, T_BIND_PRESS, T_BIND_TURN, T_BIND_HINT, T_NO_DEVICES, T_NOT_MOVED,
       T_DONE, T_PEDAL_CAL, T_PEDALS_NOT_MOVED, T_PCAL_REST, T_PCAL_REST2, T_PCAL_PRESS,
       T_PCAL_PRESS2, T_PCAL_PRESS3, T_PCAL_TAKEN, T_PCAL_KEYS, T_PCAL_NO_AXIS, T_PCAL_NONE,
       T_CROSSHAIR, T_CROSSHAIR_SIZE, T_SHOT_FLASH, T_COUNT };
static const char *const k_text[T_COUNT][2] = {
    { "START GAME", "INIZIA PARTITA" }, { "OPTIONS", "OPZIONI" }, { "CREDITS", "RICONOSCIMENTI" },
    { "QUIT", "ESCI" }, { "GAME", "GIOCO" }, { "SOUND", "AUDIO" }, { "DISPLAY", "SCHERMO" },
    { "BACK", "INDIETRO" }, { "WINDOW", "FINESTRA" }, { "FULLSCREEN", "SCHERMO INTERO" },
    { "SHOW FPS", "MOSTRA FPS" }, { "OFF", "NO" }, { "ON", "SI" }, { "LOADING", "CARICAMENTO" },
    { "APPLYING SETTINGS", "APPLICAZIONE IMPOSTAZIONI" }, { "ORIGINAL GAME", "GIOCO ORIGINALE" },
    { "STATIC RECOMPILATION", "RICOMPILAZIONE STATICA" }, { "VOODOO GRAPHICS CORE", "GRAFICA VOODOO" },
    { "PAUSE", "PAUSA" },
    { "RESUME", "RIPRENDI" }, { "MAIN MENU", "MENU PRINCIPALE" }, { "RESOLUTION", "RISOLUZIONE" },
    { "ASPECT RATIO", "FORMATO" },
    { "FILTERING", "FILTRO" }, { "RENDERER", "RENDERING" },
    { "MULTIPLAYER", "MULTIGIOCATORE" }, { "HOST A GAME", "OSPITA UNA PARTITA" },
    { "JOIN A GAME", "UNISCITI A UNA PARTITA" }, { "CLOSE THE SESSION", "CHIUDI LA SESSIONE" },
    { "LEAVE THE SESSION", "ESCI DALLA SESSIONE" }, { "SESSION CODE", "CODICE DELLA SESSIONE" },
    { "SEND IT TO THE OTHER PLAYERS", "MANDALO AGLI ALTRI GIOCATORI" },
    { "OPENING THE PORT ON THE ROUTER", "APERTURA DELLA PORTA SUL ROUTER" },
    { "THE ROUTER DID NOT OPEN THE PORT", "IL ROUTER NON HA APERTO LA PORTA" },
    { "OPEN UDP PORT 24700 BY HAND", "APRI A MANO LA PORTA UDP 24700" },
    { "ANOTHER ROUTER OR THE PROVIDER IS IN BETWEEN", "IN MEZZO CI SONO UN ALTRO ROUTER O IL PROVIDER" },
    { "ENTER THE SESSION CODE", "INSERISCI IL CODICE DELLA SESSIONE" },
    { "ENTER TO JOIN", "INVIO PER UNIRTI" }, { "CTRL V OR CMD V TO PASTE", "CTRL V O CMD V PER INCOLLARE" },
    { "JOINING", "CONNESSIONE IN CORSO" }, { "THE SESSION IS FULL", "LA SESSIONE E COMPLETA" },
    { "NO ANSWER FROM THE HOST", "NESSUNA RISPOSTA DALL HOST" },
    { "THE HOST CLOSED THE SESSION", "LA SESSIONE E STATA CHIUSA" },
    { "INVALID CODE", "CODICE NON VALIDO" }, { "PLAYER", "GIOCATORE" }, { "YOU", "TU" },
    { "FREE", "LIBERO" }, { "LINKED", "COLLEGATO" }, { "LOST", "PERSO" }, { "JOINING", "IN ARRIVO" },
    { "IN THE SESSION AS PLAYER", "IN SESSIONE COME GIOCATORE" },
    { "THE HOST HAS ANOTHER VERSION", "L HOST HA UN ALTRA VERSIONE" },
    { "EXTRA", "EXTRA" },
    { "THE HOST PLAYS ANOTHER GAME VERSION", "L HOST GIOCA UN ALTRA VERSIONE DEL GIOCO" },
    { "STICK RESPONSE", "RISPOSTA STICK" }, { "CONTROLS", "COMANDI" },
    { "RUMBLE STRENGTH", "VIBRAZIONE" }, { "FRAME RATE", "FRAME RATE" },
    { "SUPPORT", "SOSTIENI" },
    { "STEERING", "STERZO" }, { "TOUCH", "TOUCH" }, { "TILT", "INCLINAZIONE" },
    { "PHONES NEARBY: GAME", "TELEFONI VICINI: PARTITA" },
    { "LOOKING FOR GAMES NEARBY (WI-FI ON)", "RICERCA DI PARTITE VICINE (WI-FI ATTIVO)" },
    { "OR A GAME NEARBY", "O UNA PARTITA VICINA" },
    { "LOCAL NETWORK ACCESS IS OFF", "ACCESSO ALLA RETE LOCALE NEGATO" },
    { "SETTINGS, PRIVACY, LOCAL NETWORK", "IMPOSTAZIONI, PRIVACY, RETE LOCALE" },
    { "THE GAME IS NO LONGER NEARBY", "LA PARTITA NON E PIU VICINA" },
    { "LEAVE", "ESCI" }, { "CLOSE", "CHIUDI" }, { "STAY", "RESTA" },
    { "DISCONNECTED", "DISCONNESSO" }, { "PASTE", "INCOLLA" }, { "JOIN", "UNISCITI" },
    { "WHEEL FORCE FEEDBACK", "FORCE FEEDBACK VOLANTE" }, { "FFB DEVICE", "DISPOSITIVO FFB" },
    { "FFB DIRECTION", "DIREZIONE FFB" }, { "TEST FFB", "PROVA FFB" },
    { "DETECT FFB DIRECTION", "RILEVA DIREZIONE FFB" }, { "WHEEL RANGE", "CORSA VOLANTE" },
    { "WHEEL DEAD ZONE", "ZONA MORTA VOLANTE" }, { "INPUT MAPPING", "MAPPATURA COMANDI" },
    { "AUTO", "AUTO" }, { "NORMAL", "NORMALE" }, { "INVERTED", "INVERTITA" },
    { "RESET TO DEFAULTS", "RIPRISTINA PREDEFINITI" },
    { "PRESS A KEY OR BUTTON, OR MOVE AN AXIS", "PREMI UN TASTO O MUOVI UN ASSE" },
    { "TURN THE WHEEL TO THE RIGHT", "GIRA IL VOLANTE A DESTRA" },
    { "ENTER ADDS A BINDING, LEFT REMOVES THE LAST", "INVIO AGGIUNGE, SINISTRA TOGLIE L ULTIMO" },
    { "NO GAME DEVICE CONNECTED", "NESSUN DISPOSITIVO COLLEGATO" },
    { "THE WHEEL DID NOT MOVE", "IL VOLANTE NON SI E MOSSO" }, { "DONE", "FATTO" },
    { "PEDAL CALIBRATION", "CALIBRAZIONE PEDALI" }, { "NO PEDAL PRESSED", "NESSUN PEDALE PREMUTO" },
    { "TAKE YOUR FEET OFF THE PEDALS,", "TOGLI I PIEDI DAI PEDALI," },
    { "THEN PRESS OK.", "POI PREMI OK." },
    { "PRESS EACH PEDAL, ONE AT A TIME,", "PREMI OGNI PEDALE, UNO ALLA VOLTA," },
    { "AS FAR AS IN YOUR HARDEST BRAKING,", "COME NELLA FRENATA PIU FORTE," },
    { "THEN LET IT GO.", "POI RILASCIALO." },
    { "TAKEN", "PRESO" }, { "OK SAVES.  BACK CANCELS.", "OK SALVA.  INDIETRO ANNULLA." },
    { "NO AXIS BOUND", "NESSUN ASSE ASSEGNATO" },
    { "NO PEDAL HAS AN AXIS BOUND.", "NESSUN PEDALE HA UN ASSE." },
    { "CROSSHAIR", "MIRINO" }, { "CROSSHAIR SIZE", "DIMENSIONE MIRINO" }, { "SHOT FLASH", "LAMPO DELLO SPARO" },
};
static const char *const k_stick_response_name[] = { "LINEAR", "SOFT", "EXTRA SOFT" };
static const char *const k_crosshair_name[FRONTEND_CROSSHAIR_COLORS] = { "SYSTEM", "WHITE", "RED", "GREEN", "YELLOW", "CYAN", "MAGENTA", "OFF" };
static const char *const k_crosshair_size_name[FRONTEND_CROSSHAIR_SIZES] = { "SMALL", "MEDIUM", "LARGE" };
static const char *const k_filtering_name[] = { "ORIGINAL", "DISABLED" };
static const char *const k_renderer_name[] = { "HARDWARE", "SOFTWARE" };

static const char *const k_aspect_name[N_ASPECTS] = { "4:3", "16:10", "16:9", "21:9" };

static int menu_language(void) {
    for (int i = 0; i < g_n_game_options; i++)
        if (k_game_options[i].language) return g_opt_value[i] == 2;
    return 0;
}
#define T(id) k_text[id][menu_language()]
int enh_lang(void) { return menu_language(); }

/* ================================================================== attract menu */
/* Shown over the attract mode. The frontend (host main thread) sends the actions and draws
 * the overlay; the guest thread updates the attract state. Plain ints are enough: each field
 * has a single writer. */
enum { SCREEN_MAIN, SCREEN_OPTIONS, SCREEN_PAGE, SCREEN_SUPPORT, SCREEN_NET, SCREEN_NET_JOIN, SCREEN_EXTRA };
enum { PAGE_GAME, PAGE_SOUND, PAGE_DISPLAY, PAGE_CONTROLS, N_PAGES };
/* the main menu: EXTRA only where the game has modes (modes.c) */
#define MAX_MAIN_ITEMS 6
static int main_items(int *items) {
    const int *ids;
    int n = 0;
    items[n++] = T_START;
    if (modes_list(&ids)) items[n++] = T_EXTRA;
    if (GAME_NET_HOT_SET_ID) items[n++] = T_MULTIPLAYER;   /* where link play is known (network.hot) */
    items[n++] = T_OPTIONS;
    items[n++] = T_SUPPORT;
#ifndef VIPER_MOBILE                           /* an iOS app is not quit by itself */
    items[n++] = T_QUIT;
#endif
    return n;
}
static volatile int g_extra_cursor;
/* the menu stays up this long without the attract hook (the profile's menu_grace_frames, 300 by
 * default: Thrill Drive 2's Konami logo gap lasts about 4 s) */
#define MENU_GRACE_FRAMES GAME_ENH_MENU_GRACE_FRAMES
#define START_HOLD_FRAMES 12

static volatile int g_screen, g_cursor, g_quit;
#define SUPPORT_URL "https://github.com/sponsors/spita90"
static const char *g_open_url;
static volatile int g_support_cursor;
static volatile int g_opt_cursor, g_page, g_page_cursor;
static volatile int g_start_hold;          /* frames START is still held for the game */
static volatile int g_starting;            /* START GAME chosen, waiting for the game to begin */
static volatile uint64_t g_starting_frame;
static volatile int g_apply;               /* 1: write the staged options, 2: written, restart */
static volatile int g_paused, g_pause_cursor;
#ifdef VIPER_P2P
/* a linked race cannot pause (as linked cabinets). With the nearby link (VIPER_P2P: the iOS app,
 * which has no window to close) Esc (the touch controls' exit button) asks instead whether to
 * leave the session (the host: close it for everyone), in a small panel at the bottom while the
 * race and its controls go on: STAY (the cursor's start, 0) or LEAVE (1); it goes away by itself
 * after LINK_ASK_SECONDS, as a touch by mistake should cost nothing */
#define LINK_ASK_SECONDS 5
static volatile int g_link_menu, g_link_cursor, g_link_left;   /* left: of the time, per mille */
/* a player of the session gone in the middle of a game (its car stops, then leaves the race):
 * said over the game for a few seconds */
#define DROP_NOTICE_FRAMES 240
static volatile int g_drop_id, g_drop_frames;
#endif
static int g_pause_controls, g_controls_cursor;
/* CONTROLS, INPUT MAPPING (wheel.c): the actions with their bindings, over the options page or the
 * pause menu's CONTROLS; rows: the driving actions, the pause, the menus' OK and BACK (issue #37: a
 * wheel other than a G920/G923 had them on the keyboard only), RESET TO DEFAULTS, BACK. COIN, TEST,
 * SERVICE and the menus' moves keep their defaults (keys, a wheel's D-pad) */
static int g_bind_open;
static volatile int g_bind_cursor;
static int g_detect_result;                 /* DETECT FFB DIRECTION: 0 not run, 1 done, 2 the wheel did not move */
static int g_pcal_result;                   /* PEDAL CALIBRATION: 0 not run, 1 done, 2 no pedal pressed */
static volatile int g_pcal_open;            /* its screen: 1 feet off the pedals, 2 pressing them (wheel.c watching) */
static void pcal_close(int keep);
#if GAME_LIGHTGUN
/* a gun game (frontend_sdl.c, gun_inputs): the accelerator's bindings pull the trigger, the brake's
 * reload, the steering's are the ESCAPE buttons; the mouse and a pad's stick aim */
static const int k_bind_act[] = { ACT_GAS, ACT_BRAKE, ACT_STEER_LEFT, ACT_STEER_RIGHT, ACT_START, ACT_PAUSE,
                                   ACT_MENU_OK, ACT_MENU_BACK };
#else
static const int k_bind_act[] = { ACT_STEER, ACT_STEER_LEFT, ACT_STEER_RIGHT, ACT_GAS, ACT_BRAKE, ACT_HANDBRAKE,
                                   ACT_SHIFT_UP, ACT_SHIFT_DOWN, ACT_GEAR_1, ACT_GEAR_2, ACT_GEAR_3, ACT_GEAR_4,
                                   ACT_GEAR_5, ACT_GEAR_6, ACT_START, ACT_PAUSE, ACT_MENU_OK, ACT_MENU_BACK };
#endif
/* an action's name in INPUT MAPPING: a gun game's own for the actions it uses differently */
static const char *bind_action_name(int act, int lang) {
    if (GAME_LIGHTGUN) {
        static const struct { int act; const char *name[2]; } k_gun[] = {
            { ACT_GAS, { "TRIGGER", "GRILLETTO" } }, { ACT_BRAKE, { "RELOAD", "RICARICA" } },
            { ACT_STEER_LEFT, { "ESCAPE LEFT", "SCHIVA A SINISTRA" } },
            { ACT_STEER_RIGHT, { "ESCAPE RIGHT", "SCHIVA A DESTRA" } }, { ACT_START, { "START", "START" } } };
        for (size_t i = 0; i < sizeof k_gun / sizeof *k_gun; i++)
            if (k_gun[i].act == act) return k_gun[i].name[lang != 0];
    }
    return wheel_action_name(act, lang);
}
#define BIND_ACTS ((int)(sizeof k_bind_act / sizeof *k_bind_act))
#define BIND_ROWS (BIND_ACTS + 2)
static volatile int g_returning;           /* MAIN MENU from the pause: back to the attract */
/* link play: why the session ended, when the player did not leave it (host closed or gone),
 * shown over the menu for a few seconds once the game is back in the attract mode */
#define NOTICE_FRAMES 300
static volatile int g_notice, g_notice_frames;
static int g_notice_taken;
static uint64_t g_return_t0;
static volatile int g_booted;              /* the attract hook has run once since the start */
static int g_headless;

void enh_set_headless(int on) { g_headless = on; }

/* until the game reaches the attract mode, and while applying settings, the frontend runs the
 * emulation unpaced and muted behind a LOADING screen */
#define BOOT_TURBO_LIMIT 60          /* emulated seconds: never keep a LOADING screen forever */
int enh_turbo(void) {
    if (GAME_MOTOR_CHECK && hw_boot_check_active()) return 1;     /* both modes */
#ifdef GAME_ENH_HAS_HOOK_ATTRACT          /* not GAME_ENH_HOOK_ATTRACT: Code One Dispatch has two */
    if (!g_enhanced || !g_font) return 0;
    if (g_apply || g_returning) return 1;
    return !g_booted && rt_now() < (uint64_t)BOOT_TURBO_LIMIT * CPU_HZ;
#else
    return 0;
#endif
}
int enh_restart_requested(void) { return g_apply == 2; }

/* ------------------------------------------------------------------ pause (Esc in play) */
int enh_paused(void) { return g_paused; }
int enh_inputs_owned(void) { return g_returning; }   /* the return script drives IN3/IN4 */

/* Esc from the frontend: 1 if the enhanced mode handled it (pause, or back in a submenu) */
int enh_escape(void) {
    if (!g_enhanced || !g_font || g_apply || g_returning || !g_booted) return 0;
    if (g_bind_open && (g_paused || enh_menu_active())) { g_bind_open = 0; return 1; }
    g_bind_open = 0;
    if (g_pcal_open && enh_menu_active()) { pcal_close(0); return 1; }
    if (g_pcal_open) pcal_close(0);
    if (g_paused) { if (g_pause_controls) g_pause_controls=0; else g_paused=0; return 1; }
    if (enh_menu_active()) {
        if (g_screen == SCREEN_MAIN) return 0;      /* the main menu: Esc quits, as before */
        enh_menu_action(ENH_BACK);
        return 1;
    }
    if (enh_turbo() || g_starting) return 1;
    if (net_active() && !net_session_over()) {       /* link play: no pause, as on linked cabinets */
#ifdef VIPER_P2P
        g_link_menu = !g_link_menu;                  /* leave the session? */
        g_link_cursor = 0;
#endif
        return 1;
    }
    g_paused = 1;
    g_pause_cursor = 0;
    g_pause_controls = 0;
    return 1;
}

/* a sight drawn here, which has a size: not the system's, not none */
static int xh_drawn(void) { return frontend_crosshair_color() > 0 && frontend_crosshair_color() != FRONTEND_CROSSHAIR_OFF; }
static void change_crosshair(int dir) {
    frontend_set_crosshair((frontend_crosshair_color() + dir + FRONTEND_CROSSHAIR_COLORS) % FRONTEND_CROSSHAIR_COLORS,
                           frontend_crosshair_size());
    settings_save();
}
/* the screen's flash at each shot: the optical gun read the screen during it; here the sight comes
 * from the mouse, so it can go (issue #35: it hurt some players' eyes) */
static void change_shot_flash(void) {
    g_set.shot_flash = !g_set.shot_flash;
    voodoo_set_shot_flash(g_set.shot_flash);
    settings_save();
}

static void change_crosshair_size(int dir) {
    frontend_set_crosshair(frontend_crosshair_color(),
                           (frontend_crosshair_size() + dir + FRONTEND_CROSSHAIR_SIZES) % FRONTEND_CROSSHAIR_SIZES);
    settings_save();
}
static void change_stick_response(int dir) {
    frontend_set_stick_response((frontend_stick_response() + dir + 3) % 3);
    settings_save();
}
static void change_rumble(int dir) {
    frontend_set_rumble_multiplier(frontend_rumble_multiplier() + dir * 50);
    settings_save();
}

static void change_steering(void) {
#ifdef VIPER_MOBILE
    frontend_set_steering_mode(!frontend_steering_mode());
    settings_save();
#endif
}

static void bind_action(int action) {
    switch (action) {
    case ENH_UP: g_bind_cursor = (g_bind_cursor + BIND_ROWS - 1) % BIND_ROWS; break;
    case ENH_DOWN: g_bind_cursor = (g_bind_cursor + 1) % BIND_ROWS; break;
    case ENH_BACK: g_bind_open = 0; break;
    case ENH_LEFT: if (g_bind_cursor < BIND_ACTS) wheel_bind_remove_last(k_bind_act[g_bind_cursor]); break;
    case ENH_OK:
        if (g_bind_cursor < BIND_ACTS) wheel_capture_begin(k_bind_act[g_bind_cursor]);
        else if (g_bind_cursor == BIND_ACTS) wheel_bind_defaults();
        else g_bind_open = 0;
        break;
    default: break;
    }
}

static void change_ffb(int dir) { wheel_set_ffb_strength(wheel_ffb_strength() + dir * 10); }

/* PEDAL CALIBRATION's screen: OK with the feet off the pedals starts it, OK again saves, BACK
 * (or Esc) cancels */
static void pcal_close(int keep) {
    if (wheel_pedal_cal_active()) {
        int n = wheel_pedal_cal_end(keep);
        if (keep) g_pcal_result = n ? 1 : 2;
    }
    g_pcal_open = 0;
}

static void pcal_action(int action) {
    if (action == ENH_BACK) pcal_close(0);
    else if (action != ENH_OK) return;
    else if (g_pcal_open == 1) { wheel_pedal_cal_begin(); g_pcal_open = 2; }
    else pcal_close(1);
}

/* the pause menu's CONTROLS: STICK RESPONSE, RUMBLE STRENGTH, the wheel's force feedback, INPUT
 * MAPPING, STEERING (touch controls with tilt), then BACK */
enum { PC_STICK, PC_RUMBLE, PC_STEERING, PC_FFB, PC_MAPPING, PC_CROSSHAIR, PC_CROSSHAIR_SIZE };
static int pause_controls_items(int *items) {
    int n = 0;
    items[n++] = PC_STICK;
#ifndef VIPER_MOBILE                            /* the gun's sight: the mouse pointer */
    if (GAME_LIGHTGUN) {
        items[n++] = PC_CROSSHAIR;
        if (xh_drawn()) items[n++] = PC_CROSSHAIR_SIZE;     /* the system's has its own, none has none */
    }
#endif
    if (!GAME_LIGHTGUN) items[n++] = PC_RUMBLE;     /* Jurassic Park III drives no motor */
#ifndef VIPER_MOBILE
    if (!GAME_LIGHTGUN) items[n++] = PC_FFB;
    items[n++] = PC_MAPPING;
#endif
#ifdef VIPER_MOBILE
    if (frontend_tilt_available()) items[n++] = PC_STEERING;
#endif
    return n;
}

static void pause_action(int action) {
    if (g_pause_controls) {
        int items[8], n = pause_controls_items(items), k = n + 1;
        switch (action) {
        case ENH_UP: g_controls_cursor = (g_controls_cursor + k - 1) % k; break;
        case ENH_DOWN: g_controls_cursor = (g_controls_cursor + 1) % k; break;
        case ENH_BACK: g_pause_controls = 0; break;
        case ENH_OK: case ENH_LEFT: case ENH_RIGHT:
            if (g_controls_cursor >= n) { if (action == ENH_OK) g_pause_controls = 0; }
            else if (items[g_controls_cursor] == PC_STICK) change_stick_response(action == ENH_LEFT ? -1 : 1);
            else if (items[g_controls_cursor] == PC_CROSSHAIR) change_crosshair(action == ENH_LEFT ? -1 : 1);
            else if (items[g_controls_cursor] == PC_CROSSHAIR_SIZE) change_crosshair_size(action == ENH_LEFT ? -1 : 1);
            else if (items[g_controls_cursor] == PC_RUMBLE) change_rumble(action == ENH_LEFT ? -1 : 1);
            else if (items[g_controls_cursor] == PC_FFB) change_ffb(action == ENH_LEFT ? -1 : 1);
            else if (items[g_controls_cursor] == PC_MAPPING) { if (action == ENH_OK) { g_bind_open = 1; g_bind_cursor = 0; } }
            else change_steering();
            break;
        default: break;
        }
        return;
    }
    switch (action) {
    case ENH_UP: g_pause_cursor = (g_pause_cursor + 2) % 3; break;
    case ENH_DOWN: g_pause_cursor = (g_pause_cursor + 1) % 3; break;
    case ENH_BACK: g_paused = 0; break;
    case ENH_OK:
        if (g_pause_cursor == 0) g_paused = 0;
        else if (g_pause_cursor == 1) { g_pause_controls=1; g_controls_cursor=0; }
        else if (GAME_ENH_TEST_GAME_MODE >= 0) { g_returning = 1; g_return_t0 = 0; g_paused = 0; }
        else { g_apply = 2; g_paused = 0; }            /* no known route: reboot the game */
        break;
    default: break;
    }
}

int enh_menu_active(void) {
    if (!g_enhanced || !g_font || g_starting || g_apply || g_returning || g_paused || net_game_halted()) return 0;
    return g_attract_frame && g_frame - g_attract_frame <= MENU_GRACE_FRAMES;
}

int enh_start_held(void) { return g_start_hold > 0; }

/* link play: this game can take a START from the lobby (the menu would be up: the attract mode,
 * with the menu's grace over its gaps, not starting, applying or paused) */
int enh_lobby_ready(void) { return g_booted && enh_menu_active(); }
int enh_quit_requested(void) { return g_quit; }
/* SUPPORT: the page the frontend opens in the browser (both set and taken on the main thread) */
const char *enh_take_url(void) { const char *u = g_open_url; g_open_url = NULL; return u; }

/* the rows of an options page: game options of that page, or the port options (DISPLAY) */
static int page_rows(int page, int *rows) {
    int n = 0;
    if (page == PAGE_CONTROLS) {
        rows[n++] = -9;
#ifndef VIPER_MOBILE                           /* the gun's sight: the mouse pointer */
        if (GAME_LIGHTGUN) {
            rows[n++] = -30;
            if (xh_drawn()) rows[n++] = -31;   /* the system's has its own size, none has none */
        }
#endif
        if (!GAME_LIGHTGUN) rows[n++] = -5;        /* Jurassic Park III drives no motor */
#ifndef VIPER_MOBILE                           /* wheels and the bindings (wheel.c) */
        if (!GAME_LIGHTGUN) {                      /* a gun game has no wheel, pedals or force feedback */
            rows[n++] = -20;
            rows[n++] = -21;
            rows[n++] = -22;
            rows[n++] = -27;
            rows[n++] = -23;
            rows[n++] = -24;
            rows[n++] = -25;
            rows[n++] = -28;
        }
        rows[n++] = -26;
#endif
#ifdef VIPER_MOBILE
        if (frontend_tilt_available()) rows[n++] = -13;
#endif
        return n;
    }
    if (page == PAGE_DISPLAY) {
#ifndef VIPER_MOBILE                           /* always full screen */
        rows[n++] = -1;
#endif
        rows[n++] = -3;
        if (GAME_ENH_WIDE_VIEWPORT) rows[n++] = -4;
        rows[n++] = -10;
        if (interp_supported()) rows[n++] = -12;
        rows[n++] = -11;
        rows[n++] = -2;
        return n;
    }
    if (page == PAGE_GAME && GAME_LIGHTGUN) rows[n++] = -32;     /* the port's, before the game's */
    for (int i = 0; i < g_n_game_options; i++)
        if (k_game_options[i].page == page) rows[n++] = i;
    return n;
}

static void page_change(int row, int dir) {
    if (row == -9) { change_stick_response(dir); return; }
    if (row == -30) { change_crosshair(dir); return; }
    if (row == -31) { change_crosshair_size(dir); return; }
    if (row == -32) { change_shot_flash(); return; }
    if (row == -5) { change_rumble(dir); return; }
    if (row == -20) { change_ffb(dir); return; }
    if (row == -21) { wheel_ffb_device_step(dir); return; }
    if (row == -22) { wheel_set_ffb_invert(!wheel_ffb_invert()); return; }
    if (row == -23) { wheel_ffb_test(); return; }
    if (row == -24) { wheel_set_range(wheel_range() + dir * 5); return; }
    if (row == -25) { wheel_set_deadzone(wheel_deadzone() + dir); return; }
    if (row == -26) { g_bind_open = 1; g_bind_cursor = 0; return; }
    if (row == -27) { g_detect_result = wheel_ffb_detect() ? 1 : 2; return; }
    if (row == -28) { g_pcal_open = 1; return; }
    if (row == -13) { change_steering(); return; }
    if (row == -10) { g_set.filtering = !g_set.filtering; voodoo_set_filtering(g_set.filtering); settings_save(); return; }
    /* the renderer changes with the window's kind: applied by the restart on leaving OPTIONS */
    if (row == -11) { g_set.renderer = !g_set.renderer; settings_save(); g_opt_dirty = 1; return; }
    if (row == -12) {                        /* the next rate offered */
        int i = 0;
        while (i < N_FRAME_RATES - 1 && k_frame_rates[i] != g_set.frame_rate) i++;
        do i = (i + dir + N_FRAME_RATES) % N_FRAME_RATES; while (!frame_rate_offered(k_frame_rates[i]));
        g_set.frame_rate = k_frame_rates[i];
        settings_save();
        return;
    }
    if (row == -1) { g_set.fullscreen = !g_set.fullscreen; settings_save(); return; }
    if (row == -2) { g_set.show_fps = !g_set.show_fps; settings_save(); return; }
    if (row == -3) {                         /* AUTO, 1X ... the renderer's largest */
        int k = g_max_scale + 1, v = g_set.scale > g_max_scale ? g_max_scale : g_set.scale;
        g_set.scale = ((v + dir) % k + k) % k;
        apply_scale(); settings_save(); return;
    }
    if (row == -4) { g_set.aspect = (g_set.aspect + dir + N_ASPECTS) % N_ASPECTS; set_aspect(g_set.aspect); settings_save(); return; }
    const GameOption *o = &k_game_options[row];
    int step = o->step > 0 ? o->step : 1, n = (o->max - o->min) / step + 1;
    int k = (g_opt_value[row] - o->min) / step + dir;
    g_opt_value[row] = o->min + (k % n + n) % n * step;
    g_opt_dirty = 1;
}

static void leave_options(void) {
    g_screen = SCREEN_MAIN;
    if (g_opt_dirty) g_apply = 1;            /* the guest thread writes them and restarts */
}

/* ------------------------------------------------------------------ MULTIPLAYER (net.c) */
/* MULTIPLAYER: host a session (its code to send to the others, the players), join one with its
 * code (typed or pasted; the game then restarts with the ID the host gives). While a session is
 * open this lobby replaces the main menu: START GAME (the race the others join, as on linked
 * cabinets: the host only, with one other player at least; the others' games then press START
 * by themselves) and CLOSE / LEAVE THE SESSION; leaving the lobby (Esc, back) closes or leaves it
 * (a member then restarts with ID 1, back to the main menu).
 * The menu only files requests; the guest thread carries them out (net_tick). */
static volatile int g_net_cursor, g_code_bad;
static char g_code[12];                     /* the code being typed, without spaces */
static volatile int g_code_len;

/* the items of the MULTIPLAYER screen for the state st */
static int net_items(const NetStatus *st, int *items) {
    int n = 0;
    if (st->role == NET_HOST) { items[n++] = T_START; items[n++] = T_CLOSE_SESSION; return n; }   /* the lobby */
    if (st->role == NET_MEMBER) { items[n++] = T_LEAVE_SESSION; return n; }
    if (st->role == NET_OFF) { items[n++] = T_HOST; items[n++] = T_JOIN; }
    items[n++] = T_BACK;
    return n;
}

#if defined(VIPER_MOBILE) || defined(VIPER_P2P)
#define JOIN_LIST 1                                     /* JOIN as a list of rows, to tap */
#endif
#ifdef JOIN_LIST
/* JOIN in the phone apps: the session code, as everywhere (typed with the on-screen keyboard, which
 * a tap on the code brings up, or pasted), and on iOS the games nearby (net_p2p.m), picked from a
 * list as drawn (the frontend's thread); while the screen is up, the link looks for them. The rows: */
enum { JI_CODE = 100, JI_PASTE, JI_JOIN, JI_BACK };     /* (0-7: a game nearby) */
static char g_join_tags[8][8];
static int g_join_n, g_join_drawn, g_join_nearby;      /* nearby: the last join asked was a game nearby */
static volatile int g_join_cursor, g_join_request;      /* request for the frontend: 1 keyboard, 2 paste */

#ifdef VIPER_P2P
static void join_list(void) { g_join_n = net_nearby(g_join_tags, 8); }
#else
static void join_list(void) { g_join_n = 0; }   /* no transport to the phones nearby */
#define net_browse(on) ((void)0)
#define net_link_problem() 0
#endif

static int join_items(int *items) {
    int n = 0;
    items[n++] = JI_CODE;
    items[n++] = JI_PASTE;
    items[n++] = JI_JOIN;
    for (int i = 0; i < g_join_n; i++) items[n++] = i;
    items[n++] = JI_BACK;
    return n;
}

int enh_join_request(void) { int r = g_join_request; g_join_request = 0; return r; }

/* back: no longer looking; a game picked: still looking until the host takes us in (net.c), as
 * iOS keeps the phone-to-phone link up only while something looks or advertises */
static void join_leave(int joining) { if (!joining) net_browse(0); g_screen = SCREEN_NET; g_net_cursor = 0; }
#endif

static void net_menu_action(int action) {
    if (g_screen == SCREEN_NET_JOIN) {
#ifdef JOIN_LIST
        if (!g_join_drawn) join_list();          /* not drawn (headless tests): as it is now */
        int items[16], n = join_items(items);
        if (g_join_cursor >= n) g_join_cursor = n - 1;
        switch (action) {
        case ENH_UP: g_join_cursor = (g_join_cursor + n - 1) % n; break;
        case ENH_DOWN: g_join_cursor = (g_join_cursor + 1) % n; break;
        case ENH_BACK: join_leave(0); break;
        case ENH_OK: {
            int it = items[g_join_cursor];
            if (it == JI_CODE) g_join_request = 1;
            else if (it == JI_PASTE) g_join_request = 2;
            else if (it == JI_JOIN) enh_code_key('\r');
            else if (it == JI_BACK) join_leave(0);
            else {
                g_join_nearby = 1;
                net_request_join(g_join_tags[it]);
                join_leave(1);
            }
            break;
        }
        default: break;
        }
#else
        if (action == ENH_BACK) g_screen = SCREEN_NET;
#endif
        return;                                  /* the keys come through enh_code_key */
    }
    NetStatus st;
    net_status(&st);
    int items[4], n = net_items(&st, items);
    if (g_net_cursor >= n) g_net_cursor = 0;
    switch (action) {
    case ENH_UP: g_net_cursor = (g_net_cursor + n - 1) % n; break;
    case ENH_DOWN: g_net_cursor = (g_net_cursor + 1) % n; break;
    case ENH_BACK:
        if (st.role == NET_HOST || st.role == NET_MEMBER) { net_request_stop(); g_net_cursor = 0; }   /* out of the lobby */
        else g_screen = SCREEN_MAIN;
        break;
    case ENH_OK:
        switch (items[g_net_cursor]) {
        case T_START:                           /* the host, with one player linked at least */
            if (net_linked_count() < 1) break;
            net_request_start();
            g_starting = 1; g_starting_frame = g_frame; g_start_hold = START_HOLD_FRAMES;
            break;
        case T_HOST: net_request_host(); g_net_cursor = 0; break;
        case T_JOIN:
            g_code_len = 0; g_code[0] = 0; g_code_bad = 0; g_screen = SCREEN_NET_JOIN;
#ifdef JOIN_LIST
            g_join_n = g_join_drawn = g_join_cursor = 0;
            net_browse(1);
#endif
            break;
        case T_CLOSE_SESSION: case T_LEAVE_SESSION: net_request_stop(); g_net_cursor = 0; break;
        default: g_screen = SCREEN_MAIN; break;
        }
        break;
    default: break;
    }
}

static void menu_to_main(void) { g_screen = SCREEN_MAIN; g_cursor = 0; }

int enh_code_entry_active(void) { return enh_menu_active() && g_screen == SCREEN_NET_JOIN; }
int enh_text_input_active(void) { return enh_name_entry_active() || enh_code_entry_active(); }

/* a key of the code entry: a character (typed or pasted), '\b' delete, '\r' join */
/* Ctrl/Cmd+V: the clipboard replaces what was typed */
void enh_code_paste(const char *text) {
    if (!enh_code_entry_active()) return;
    g_code_len = 0; g_code[0] = 0; g_code_bad = 0;
    for (const char *p = text; p && *p; p++) if (*p != '\r' && *p != '\b') enh_code_key((unsigned char)*p);
}

void enh_code_key(int ch) {
    if (!enh_code_entry_active()) return;
    if (ch == '\b') { if (g_code_len) g_code[--g_code_len] = 0; g_code_bad = 0; return; }
    if (ch == '\r') {
        char hp[40];
        if (g_code_len != 7 && g_code_len != 10) return;            /* not typed in full yet */
        if (net_code_decode(g_code, hp, sizeof hp)) { g_code_bad = 1; return; }
        net_request_join(g_code);
#ifdef VIPER_P2P
        g_join_nearby = 0;
        net_browse(0);
#endif
        g_screen = SCREEN_NET;
        g_net_cursor = 0;
        return;
    }
    if (ch >= 'a' && ch <= 'z') ch -= 32;
    if (!((ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'Z')) || g_code_len >= 10) return;   /* spaces, dashes: skipped */
    g_code[g_code_len] = (char)ch;
    g_code[++g_code_len] = 0;
    g_code_bad = 0;
}

#ifdef VIPER_P2P
int enh_link_menu_active(void) { return g_link_menu && net_active() && !net_session_over(); }

/* LEAVE / CLOSE THE SESSION from the race: out of the link, and back to the attract mode as MAIN
 * MENU from the pause (members whose host closed it go back there too, net_tick) */
static void link_leave(void) {
    rt_log("enhanced: left the linked race\n");
    net_request_stop();
    if (g_attract) return;
    if (GAME_ENH_TEST_GAME_MODE >= 0) { g_returning = 1; g_return_t0 = 0; }
    else g_apply = 2;
}

/* the answer from a key or a button (Enter, a gamepad's Y): leave (1) or stay (0) */
void enh_link_answer(int leave) {
    if (!enh_link_menu_active()) return;
    g_link_menu = 0;
    if (leave) link_leave();
}

static void link_action(int action) {          /* a tap on STAY or LEAVE (ENH_OK), scripted menus */
    switch (action) {
    case ENH_UP: case ENH_DOWN: case ENH_LEFT: case ENH_RIGHT: g_link_cursor ^= 1; break;
    case ENH_BACK: g_link_menu = 0; break;
    case ENH_OK: enh_link_answer(g_link_cursor == 1); break;
    default: break;
    }
}
#endif

void enh_menu_action(int action) {
    if (g_bind_open && (g_paused || enh_menu_active())) { bind_action(action); return; }
    if (g_pcal_open && enh_menu_active()) { pcal_action(action); return; }
    if (g_paused) { pause_action(action); return; }
#ifdef VIPER_P2P
    if (enh_link_menu_active()) { link_action(action); return; }
#endif
    if (!enh_menu_active()) return;
    if (g_screen == SCREEN_PAGE) {
        int rows[MAX_GAME_OPTIONS + 2], n = page_rows(g_page, rows);
        switch (action) {
        case ENH_UP: g_page_cursor = (g_page_cursor + n) % (n + 1); break;
        case ENH_DOWN: g_page_cursor = (g_page_cursor + 1) % (n + 1); break;
        case ENH_BACK: g_screen = SCREEN_OPTIONS; break;
        case ENH_LEFT: case ENH_RIGHT: case ENH_OK:
            if (g_page_cursor == n) { if (action == ENH_OK) g_screen = SCREEN_OPTIONS; }
            else page_change(rows[g_page_cursor], action == ENH_LEFT ? -1 : 1);
            break;
        default: break;
        }
        return;
    }
    if (g_screen == SCREEN_OPTIONS) {
        switch (action) {
        case ENH_UP: g_opt_cursor = (g_opt_cursor + N_PAGES) % (N_PAGES + 1); break;
        case ENH_DOWN: g_opt_cursor = (g_opt_cursor + 1) % (N_PAGES + 1); break;
        case ENH_BACK: leave_options(); break;
        case ENH_OK:
            if (g_opt_cursor == N_PAGES) leave_options();
            else { g_page = g_opt_cursor; g_page_cursor = 0; g_screen = SCREEN_PAGE; }
            break;
        default: break;
        }
        return;
    }
    if (g_screen == SCREEN_SUPPORT) {        /* CREDITS, then SUPPORT (the browser) and BACK */
        if (action == ENH_UP || action == ENH_DOWN) g_support_cursor ^= 1;
        else if (action == ENH_OK && g_support_cursor == 0) g_open_url = SUPPORT_URL;
        else if (action == ENH_OK || action == ENH_BACK) g_screen = SCREEN_MAIN;
        return;
    }
    if (g_screen == SCREEN_NET || g_screen == SCREEN_NET_JOIN) { net_menu_action(action); return; }
    if (g_screen == SCREEN_EXTRA) {           /* the modes, then BACK */
        const int *ids;
        int n = modes_list(&ids);
        switch (action) {
        case ENH_UP: g_extra_cursor = (g_extra_cursor + n) % (n + 1); break;
        case ENH_DOWN: g_extra_cursor = (g_extra_cursor + 1) % (n + 1); break;
        case ENH_BACK: g_screen = SCREEN_MAIN; break;
        case ENH_OK:
            if (g_extra_cursor == n) { g_screen = SCREEN_MAIN; break; }
            modes_select(ids[g_extra_cursor]);
            g_screen = SCREEN_MAIN;
            g_starting = 1; g_starting_frame = g_frame; g_start_hold = START_HOLD_FRAMES;
            break;
        default: break;
        }
        return;
    }
    int items[MAX_MAIN_ITEMS], n = main_items(items);
    switch (action) {
    case ENH_UP: g_cursor = (g_cursor + n - 1) % n; break;
    case ENH_DOWN: g_cursor = (g_cursor + 1) % n; break;
    case ENH_OK:
        switch (items[g_cursor]) {
        case T_START: modes_select(0); g_starting = 1; g_starting_frame = g_frame; g_start_hold = START_HOLD_FRAMES; break;
        case T_EXTRA: g_screen = SCREEN_EXTRA; g_extra_cursor = 0; break;
        case T_MULTIPLAYER: g_screen = SCREEN_NET; g_net_cursor = 0; break;
        case T_OPTIONS: g_screen = SCREEN_OPTIONS; g_opt_cursor = 0; options_read(); break;
        case T_SUPPORT: g_screen = SCREEN_SUPPORT; g_support_cursor = 0; break;
        default: g_quit = 1; break;
        }
        break;
    default: break;
    }
}

/* per-frame menu bookkeeping, on the guest thread (called from enh_on_frame) */
extern uint8_t g_in[8];
void nvram_save(void);

static void menu_tick(void) {
    if (g_attract_frame && !g_booted) { g_booted = 1; options_read(); }
    if (g_screen == SCREEN_MAIN && net_active() && !net_session_over() && g_net_id) {
        g_screen = SCREEN_NET;                   /* a session is open: the lobby is the menu */
        g_net_cursor = 0;
    }
    /* START GAME presses START for a few frames (IN3 bit 4, active low); the SDL frontend
     * rewrites IN3 every loop and also honours enh_start_held(), headless runs rely on this */
    if (g_start_hold > 0) {
        g_in[3] &= (uint8_t)~0x10;
        if (--g_start_hold == 0) g_in[3] |= 0x10;
    }
    if (g_starting) {
        /* the game has begun once the attract hook stops; if it keeps running (START ignored,
         * e.g. during the boot screens), give the menu back after a few seconds */
        if (g_frame - g_attract_frame > 60) { g_starting = 0; g_screen = SCREEN_MAIN; g_cursor = 0; g_attract_frame = 0; }
        else if (g_frame - g_starting_frame > 240) g_starting = 0;
    }
    if (g_returning) {
        /* as on a cabinet: TEST opens TEST MODE, GAME MODE leaves it for the attract. All of it
         * runs fast-forwarded behind the loading screen; a reboot is the fallback. */
        uint64_t now = rt_now();
        if (!g_return_t0) { g_return_t0 = now; g_attract_frame = 0; }
        double t = (double)(now - g_return_t0) / CPU_HZ, t_start = 12.0 + GAME_ENH_TEST_GAME_MODE * 0.8 + 1.0;
        /* the TEST MODE menu's buttons (profile test_menu_keys): one moves the cursor towards GAME
         * MODE (SHIFT UP by default; Jurassic Park III: 1P START, up), one selects (START; the gun
         * trigger). Only IN3 and IN4 */
        uint8_t in[5] = { 0, 0, 0, 0xff, 0xff };
        if (t < 0.4) in[3] &= (uint8_t)~0x02;                                 /* TEST */
        for (int k = 0; k < GAME_ENH_TEST_GAME_MODE; k++)
            if (t >= 12.0 + k * 0.8 && t < 12.3 + k * 0.8) in[GAME_ENH_TEST_STEP_PORT] &= (uint8_t)~GAME_ENH_TEST_STEP_MASK;
        if (t >= t_start && t < t_start + 0.3) in[GAME_ENH_TEST_SELECT_PORT] &= (uint8_t)~GAME_ENH_TEST_SELECT_MASK;
        g_in[3] = in[3];
        g_in[4] = in[4];
        if (t > t_start + 0.5 && g_attract_frame) {
            g_returning = 0; g_screen = SCREEN_MAIN; g_cursor = 0;
            rt_log("enhanced: back to the attract mode\n");
        } else if (t > 60.0) {
            g_returning = 0; g_apply = 2;
            rt_log("enhanced: the attract mode did not come back, restarting\n");
            if (g_headless) rt_fatal("restart");
        }
    }
    if (g_apply == 1) {
        /* the game reads its settings only at boot: write them, save, then restart the process */
        uint8_t *nv = hw_nvram();
        for (int i = 0; i < g_n_game_options; i++) field_set(nv, &k_game_options[i], (uint32_t)g_opt_value[i]);
        hw_nvram_options_fix(nv);
        nvram_save();
        rt_log("enhanced: settings written, restarting\n");
        g_apply = 2;
        if (g_headless) rt_fatal("restart for the new settings");
    }
}

/* link play (net.c): the lobby's requests; a member joins the race the host starts; a node whose
 * session is over (left, closed by the host, host lost) takes NETWORK ID 1 back live in the
 * attract mode (net_set_id_hook), never in the middle of a race; the host keeps ID 1 and just
 * stops linking. The one restart left: a game stopped on NETWORK ERROR anyway (a fatal, sticky
 * state that waits for an attendant; the drop concealment of net.c is there so that it does not
 * happen), restarted with ID 1 and out of the session. */
/* a player who was in the game is no longer linked: said for a few seconds (in a game only: the
 * lobby lists the players). With the nearby link (VIPER_P2P) */
#ifdef VIPER_P2P
static void drop_watch(void) {
    static int was[5];
    NetStatus st;
    net_status(&st);
    int live = net_active() && !net_session_over();
    for (int id = 1; id <= 4; id++) {
        int s = live ? st.node[id] : NET_NODE_NONE;
        int in = was[id] == NET_NODE_LINKED || was[id] == NET_NODE_JOINING;
        if (live && in && id != st.id && (s == NET_NODE_LOST || s == NET_NODE_NONE) && !g_attract) {
            g_drop_id = id;
            g_drop_frames = DROP_NOTICE_FRAMES;
            rt_log("enhanced: player %d disconnected\n", id);
        }
        was[id] = s;
    }
}
#endif

static void net_tick(void) {
    if (g_notice_frames > 0 && !enh_turbo() && !g_returning) g_notice_frames--;   /* counted once shown */
#ifdef VIPER_P2P
    if (g_drop_frames > 0) g_drop_frames--;
    if (g_link_menu && (!net_active() || net_session_over() || g_attract)) g_link_menu = 0;
    static uint64_t ask_until;                       /* the question goes away by itself */
    if (!g_link_menu) ask_until = 0;
    else if (!ask_until) ask_until = rt_now() + (uint64_t)(LINK_ASK_SECONDS * CPU_HZ);
    else if (rt_now() >= ask_until) g_link_menu = 0;
    g_link_left = ask_until && rt_now() < ask_until ? (int)((ask_until - rt_now()) * 1000 / (uint64_t)(LINK_ASK_SECONDS * CPU_HZ)) : 0;
    drop_watch();
#endif
    net_requests(1);
    if (!net_active() || g_apply || g_returning) return;
    if (net_start_signal() && enh_lobby_ready()) {    /* the host started: join its race */
        net_start_taken();
        g_starting = 1; g_starting_frame = g_frame; g_start_hold = START_HOLD_FRAMES;
        rt_log("enhanced: starting the race of the session\n");
    }
    if (net_game_halted()) {                     /* NETWORK ERROR: the last resort, a restart */
        rt_log("enhanced: the game stopped on a link error, restarting it\n");
        net_shutdown();                          /* LEAVE / CLOSE, the router's port mapping */
        if (g_headless) rt_fatal("restart after a link error");
        g_apply = 2;
        return;
    }
    if (!net_session_over()) { g_notice_taken = 0; return; }
    if (!g_notice_taken) {
        g_notice_taken = 1;
        NetStatus st;
        net_status(&st);
        if (st.role == NET_MEMBER && (st.result == NET_RES_CLOSED || st.result == NET_RES_NOANSWER)) {
            g_notice = st.result == NET_RES_CLOSED ? T_CLOSED : T_NO_ANSWER;
            g_notice_frames = NOTICE_FRAMES;
        }
    }
    /* a member whose host is gone (or closed the session) in the middle of a game: the race
     * cannot go on without the host, so the game goes back to the attract mode, as MAIN MENU */
    if (g_net_id > 1 && !g_attract) {
        rt_log("enhanced: the session ended during a game, back to the attract mode\n");
        if (GAME_ENH_TEST_GAME_MODE >= 0) { g_returning = 1; g_return_t0 = 0; g_paused = 0; }
        else g_apply = 2;
        return;
    }
    if (g_net_id <= 1) { net_off(); rt_log("enhanced: link play over\n"); return; }
    if (!net_hot_target()) net_hot_request(1);   /* back to ID 1, live, in the attract mode */
}

static void draw_menu(uint32_t *fb, int w, int h);

/* ------------------------------------------------------------------ taps on the menus */
/* The touch controls (touch.c, the iOS app) select an item by tapping it: the overlay notes where
 * it drew each item of the menu on screen (in its logical units, with the cursor that selects it),
 * and a tap there moves that cursor to it and presses OK, which on an option row changes the value
 * (to the next one). Drawn and tapped on the host main thread. Without touch controls, nothing is
 * noted. */
#ifdef VIPER_MOBILE
#define MAX_HITS 24
typedef struct { volatile int *cursor; int index; int x0, y0, x1, y1; } Hit;
static Hit g_hits[MAX_HITS];
static int g_nhits, g_hit_w, g_hit_h;          /* the logical canvas they were laid out on */

static void hit_item(volatile int *cursor, int index, int x0, int y0, int x1, int y1) {
    if (g_nhits < MAX_HITS) g_hits[g_nhits++] = (Hit){ cursor, index, x0, y0, x1, y1 };
}
static void hit_row(volatile int *cursor, int index, int w, int y, int z) {   /* the screen's width */
    hit_item(cursor, index, 0, y - 3, w, y + font_height(z) + 3);
}

/* a tap at (nx, ny), 0..1 of the picture: 1 if it was on an item */
int enh_menu_tap(double nx, double ny) {
    if (!(enh_menu_active() || g_paused || enh_link_menu_active()) || g_hit_w <= 0) return 0;
    int x = (int)(nx * g_hit_w), y = (int)(ny * g_hit_h), best = -1, bd = 12;   /* a little beside it too */
    for (int i = 0; i < g_nhits; i++) {
        const Hit *t = &g_hits[i];
        int d = (x < t->x0 ? t->x0 - x : x > t->x1 ? x - t->x1 : 0) + (y < t->y0 ? t->y0 - y : y > t->y1 ? y - t->y1 : 0);
        if (d < bd) { bd = d; best = i; }
    }
    if (best < 0) return 0;
    *g_hits[best].cursor = g_hits[best].index;
    enh_menu_action(ENH_OK);
    return 1;
}

/* the main menu, where BACK has nothing to go back to */
int enh_menu_at_top(void) { return !g_paused && !enh_link_menu_active() && g_screen == SCREEN_MAIN; }
#else
#define hit_item(cursor, index, x0, y0, x1, y1) ((void)0)
#define hit_row(cursor, index, w, y, z) ((void)0)
#endif

static const char *rumble_text(char *buf, size_t n) {
    if (!frontend_rumble_multiplier()) return T(T_OFF);
    snprintf(buf, n, "%.1fX", frontend_rumble_multiplier() / 100.0);
    return buf;
}

static const char *ffb_text(char *buf, size_t n) {
    if (!wheel_ffb_strength()) return T(T_OFF);
    snprintf(buf, n, "%d", wheel_ffb_strength());
    return buf;
}

/* INPUT MAPPING: each action with its bindings, the row being bound asking for the input; below,
 * the devices found (J1, J2, ... as the bindings name them) */
static void draw_bind(uint32_t *fb, int w, int h) {
    const uint32_t white = 0xffffff, yellow = 0xffd800, grey = 0xc0c0c0;
    const int z = FONT_SMALL, fh = font_height(z), step = fh + 3, left = 40, right = w - 40, y0 = 62;
    int lang = menu_language(), ndev = wheel_device_count(), cap = wheel_capture_active();
    int dev_lines = ndev > 4 ? 4 : ndev < 1 ? 1 : ndev;
    int bottom = h - 6 - (dev_lines + 1) * (fh + 2);
    static int top;
    int fit = (bottom - 4 - y0) / step, vis = BIND_ROWS, cur = g_bind_cursor;
    dim_rect(fb, w, h, 0, 0, w, h, 235);
    draw_centered(fb, w, h, FONT_LARGE, 14, T(T_MAPPING), yellow);
    if (fit < 1) fit = 1;
    if (vis > fit) {
        vis = fit;
        if (cur < top) top = cur;
        if (cur >= top + vis) top = cur - vis + 1;
        if (top > BIND_ROWS - vis) top = BIND_ROWS - vis;
        if (top < 0) top = 0;
    } else top = 0;
    if (top > 0) draw_arrow(fb, w, h, w / 2, y0 - 2 - ARROW_H, 1, grey);
    if (top + vis < BIND_ROWS) draw_arrow(fb, w, h, w / 2, y0 + vis * step - 2, 0, grey);
    int y = y0;
    for (int i = top; i < top + vis; i++, y += step) {
        uint32_t col = i == cur ? yellow : white;
        char value[160] = "";
        int act = i < BIND_ACTS ? k_bind_act[i] : -1;
        const char *label = i == BIND_ACTS ? T(T_RESET) : i > BIND_ACTS ? T(T_BACK) : bind_action_name(act, lang);
        if (act >= 0 && cap == act) snprintf(value, sizeof value, "%s", T(act == ACT_STEER ? T_BIND_TURN : T_BIND_PRESS));
        else if (act >= 0)
            for (int k = 0; k < wheel_bind_count(act); k++) {
                char one[48];
                size_t len = strlen(value);
                wheel_bind_text(act, k, one, sizeof one);
                snprintf(value + len, sizeof value - len, "%s%s", len ? ",  " : "", one);
            }
        if (act >= 0 && cap == act) draw_centered(fb, w, h, z, y, value, yellow);   /* the row asks, alone */
        else {
            draw_text(fb, w, h, z, left, y, label, col);
            draw_text(fb, w, h, z, right - text_width(z, value), y, value, col);
        }
        hit_row(&g_bind_cursor, i, w, y, z);
    }
    y = bottom;
    draw_centered(fb, w, h, z, y, T(T_BIND_HINT), grey);
    y += fh + 2;
    if (!ndev) draw_centered(fb, w, h, z, y, T(T_NO_DEVICES), grey);
    for (int i = 0; i < ndev && i < 4; i++, y += fh + 2) {
        char line[160];
        wheel_device_text(i, line, sizeof line);
        draw_centered(fb, w, h, z, y, line, grey);
    }
}

/* PEDAL CALIBRATION: what to do, then each pedal's bar: where it is now, and a mark where it went
 * farthest; its name turns green once it moved enough to be taken */
static void draw_pcal(uint32_t *fb, int w, int h) {
    const uint32_t white = 0xffffff, yellow = 0xffd800, grey = 0xc0c0c0, green = 0x40e040;
    const int z = FONT_SMALL, fh = font_height(z), line = fh + 4, left = 40, right = w - 40;
    int lang = menu_language(), y = 62;
    dim_rect(fb, w, h, 0, 0, w, h, 235);
    draw_centered(fb, w, h, FONT_LARGE, 14, T(T_PEDAL_CAL), yellow);
    if (g_pcal_open == 1) {
        draw_centered(fb, w, h, z, y, T(T_PCAL_REST), white);
        draw_centered(fb, w, h, z, y + line, T(T_PCAL_REST2), white);
        draw_centered(fb, w, h, z, h - 6 - fh, T(T_PCAL_KEYS), grey);
        return;
    }
    draw_centered(fb, w, h, z, y, T(T_PCAL_PRESS), white);
    draw_centered(fb, w, h, z, y += line, T(T_PCAL_PRESS2), white);
    draw_centered(fb, w, h, z, y += line, T(T_PCAL_PRESS3), white);
    y += line * 2;
    static const int k_pedal[3] = { ACT_GAS, ACT_BRAKE, ACT_HANDBRAKE };
    int bar0 = left + 150, bar1 = right - 60, bars = 0, min = wheel_pedal_cal_min();
    for (int k = 0; k < 3; k++, y += line + 6) {
        double now, far;
        if (!wheel_pedal_cal_state(k, &now, &far)) {
            draw_text(fb, w, h, z, left, y, wheel_action_name(k_pedal[k], lang), grey);
            draw_text(fb, w, h, z, bar0, y, T(T_PCAL_NO_AXIS), grey);
            continue;
        }
        bars++;
        int taken = far * 100 >= min, top = y + 1, bot = y + fh - 1;
        draw_text(fb, w, h, z, left, y, wheel_action_name(k_pedal[k], lang), taken ? green : white);
        fill_rect(fb, w, h, bar0, top, bar1, bot, 255, 0x303030);
        fill_rect(fb, w, h, bar0, top, bar0 + (int)((bar1 - bar0) * now), bot, 255, white);
        int fx = bar0 + (int)((bar1 - bar0) * far);
        fill_rect(fb, w, h, fx - 1, top - 2, fx + 1, bot + 2, 255, yellow);
        if (taken) draw_text(fb, w, h, z, bar1 + 8, y, T(T_PCAL_TAKEN), green);
    }
    if (!bars) draw_centered(fb, w, h, z, y, T(T_PCAL_NONE), yellow);
    draw_centered(fb, w, h, z, h - 6 - fh, T(T_PCAL_KEYS), grey);
}

/* the pause menu's CONTROLS, drawn as an options page */
static void draw_pause_controls(uint32_t *fb, int w, int h, int cursor) {
    const int z = FONT_MEDIUM, step = font_height(z) + 4, left = 40, right = w - 40;
    char buf[16];
    int items[8], n = pause_controls_items(items);
    dim_rect(fb, w, h, 0, 0, w, h, 190);
    draw_centered(fb, w, h, FONT_LARGE, 24, T(T_CONTROLS), 0xffd800);
    int y = 90;
    for (int i = 0; i < n; i++, y += step) {
        uint32_t col = i == cursor ? 0xffd800 : 0xffffff;
        const char *label = items[i] == PC_STICK ? T(T_STICK_RESPONSE) : items[i] == PC_RUMBLE ? T(T_RUMBLE)
                          : items[i] == PC_CROSSHAIR ? T(T_CROSSHAIR) : items[i] == PC_CROSSHAIR_SIZE ? T(T_CROSSHAIR_SIZE)
                          : items[i] == PC_FFB ? T(T_FFB) : items[i] == PC_MAPPING ? T(T_MAPPING) : T(T_STEERING);
        const char *value = items[i] == PC_STICK ? k_stick_response_name[frontend_stick_response()]
                          : items[i] == PC_CROSSHAIR ? k_crosshair_name[frontend_crosshair_color()]
                          : items[i] == PC_CROSSHAIR_SIZE ? k_crosshair_size_name[frontend_crosshair_size()]
                          : items[i] == PC_RUMBLE ? rumble_text(buf, sizeof buf)
                          : items[i] == PC_FFB ? ffb_text(buf, sizeof buf) : items[i] == PC_MAPPING ? ""
                          : T(frontend_steering_mode() ? T_TILT : T_TOUCH);
        draw_text(fb, w, h, z, left, y, label, col);
        draw_text(fb, w, h, z, right - text_width(z, value), y, value, col);
        hit_row(&g_controls_cursor, i, w, y, z);
    }
    draw_text(fb, w, h, z, left, y + step / 2, T(T_BACK), cursor >= n ? 0xffd800 : 0xffffff);
    hit_row(&g_controls_cursor, n, w, y + step / 2, z);
}

void enh_draw_overlay(uint32_t *fb, int w, int h) {
    if (!g_enhanced) return;
    g_fbw = w;
    g_fbh = h;
    g_ui = h >= 768 ? (float)h / 384.0f : 1.0f;     /* lay out in 384-high logical units */
    w = (int)(w / g_ui + 0.5f);
    h = (int)(h / g_ui + 0.5f);
#ifdef VIPER_MOBILE
    g_nhits = 0;                                     /* the menu's items, as drawn now */
    g_hit_w = w;
    g_hit_h = h;
#endif
    if (enh_turbo()) {                               /* booting or applying: cover it all */
        dim_rect(fb, w, h, 0, 0, w, h, 255);
        draw_centered(fb, w, h, FONT_MEDIUM, h / 2 - font_height(FONT_MEDIUM) / 2, T(g_apply == 1 || g_apply == 2 ? T_APPLYING : T_LOADING), 0xffffff);
        return;
    }
    if (!enh_menu_active()) modes_draw(fb, w, h);  /* an EXTRA mode's HUD, under the pause */
    if (g_paused && !g_pause_controls) {
        const int z = FONT_MEDIUM, step = font_height(z) + 8;
        static const int items[3] = { T_RESUME, T_CONTROLS, T_MAIN_MENU };
        dim_rect(fb, w, h, 0, 0, w, h, 160);
        draw_centered(fb, w, h, FONT_LARGE, h / 2 - 90, T(T_PAUSE), 0xffd800);
        for (int i = 0; i < 3; i++) {
            draw_centered(fb, w, h, z, h / 2 - 10 + i * step, T(items[i]), i == g_pause_cursor ? 0xffd800 : 0xffffff);
            hit_row(&g_pause_cursor, i, w, h / 2 - 10 + i * step, z);
        }
    }
    if (g_paused && g_pause_controls) draw_pause_controls(fb, w, h, g_controls_cursor);
    if (g_paused && g_bind_open) draw_bind(fb, w, h);
#ifdef VIPER_P2P
    if (enh_link_menu_active()) {                    /* the question, small, the race going on */
        NetStatus st;
        net_status(&st);
        int host = st.role == NET_HOST, z = FONT_MEDIUM, fh = font_height(z);
        int x0 = w / 2 - 130, x1 = w / 2 + 130, y1 = h - 14, y0 = y1 - 2 * fh - 30, yo = y0 + fh + 14;
        const char *leave = T(host ? T_CLOSE : T_LEAVE), *stay = T(T_STAY);
        dim_rect(fb, w, h, x0, y0, x1, y1, 185);
        draw_centered(fb, w, h, z, y0 + 8, T(host ? T_CLOSE_SESSION : T_LEAVE_SESSION), 0xffffff);
        draw_text(fb, w, h, z, w / 2 - 65 - text_width(z, leave) / 2, yo, leave, g_link_cursor == 1 ? 0xff7070 : 0xc06060);
        draw_text(fb, w, h, z, w / 2 + 65 - text_width(z, stay) / 2, yo, stay, g_link_cursor == 0 ? 0xffd800 : 0xffffff);
        hit_item(&g_link_cursor, 1, x0, yo - 8, w / 2, y1 + 6);         /* each half of the panel's lower row */
        hit_item(&g_link_cursor, 0, w / 2, yo - 8, x1, y1 + 6);
        fill_rect(fb, w, h, x0, y1 - 3, x0 + (x1 - x0) * g_link_left / 1000, y1, 220, 0xffd800);   /* the time left */
    }
    if (g_drop_frames > 0 && g_font && !enh_menu_active()) {   /* a player gone from the game */
        char buf[64];
        const int z = FONT_MEDIUM, y = 70;
        snprintf(buf, sizeof buf, "%s %d %s", T(T_PLAYER), g_drop_id, T(T_DISCONNECTED));
        dim_rect(fb, w, h, 0, y - 6, w, y + font_height(z) + 6, 170);
        draw_centered(fb, w, h, z, y, buf, 0xff7070);
    }
#endif
    if (enh_menu_active()) draw_menu(fb, w, h);
    if (g_notice_frames > 0 && !g_returning && g_font) {      /* the session ended: say why */
        int const z = FONT_MEDIUM, y = 34;
        dim_rect(fb, w, h, 0, y - 8, w, y + font_height(z) + 8, 200);
        draw_centered(fb, w, h, z, y, T(g_notice), 0xff7070);
    }
    if (g_set.show_fps && g_font) {                 /* on top of everything, also in play */
        char buf[16];
        snprintf(buf, sizeof buf, "%d FPS", g_fps);
        draw_text(fb, w, h, FONT_SMALL, w - text_width(FONT_SMALL, buf) - 8, 6, buf, 0x40ff40);
    }
}

/* the overlay alone on a cleared (transparent) layer: nonzero if anything was drawn */
int enh_draw_overlay_layer(uint32_t *fb, int w, int h) {
    g_layer = 1;
    g_layer_drawn = 0;
    enh_draw_overlay(fb, w, h);
    g_layer = 0;
    return g_layer_drawn;
}

/* MULTIPLAYER and its code entry, over the dimmed attract */
static void draw_net(uint32_t *fb, int w, int h) {
    const uint32_t white = 0xffffff, yellow = 0xffd800, grey = 0xc0c0c0, red = 0xff7070, green = 0x60ff60;
    const int zs = FONT_SMALL, zm = FONT_MEDIUM, zl = FONT_LARGE;
    NetStatus st;
    net_status(&st);
    dim_rect(fb, w, h, 0, 0, w, h, 200);
    draw_centered(fb, w, h, zl, 24, T(T_MULTIPLAYER), yellow);
#ifdef JOIN_LIST
    if (g_screen == SCREEN_NET_JOIN) {                  /* the code, PASTE, JOIN; the games nearby */
        join_list();
        g_join_drawn = 1;
        int items[16], n = join_items(items);
        if (g_join_cursor >= n) g_join_cursor = n - 1;
        char shown[16];
        int k = 0, len = g_code_len, total = len > 7 ? 10 : 7;
        for (int i = 0; i < total; i++) {
            if (i == total - (total == 7 ? 4 : 5)) shown[k++] = ' ';
            shown[k++] = i < len ? g_code[i] : '.';
        }
        shown[k] = 0;
        int y = 24 + font_height(zl) + 8, step = font_height(zm) + 4;
        draw_centered(fb, w, h, zs, y, T(T_ENTER_CODE), grey);
        y += font_height(zs) + 4;
        for (int i = 0; i < n; i++) {
            int it = items[i];
            uint32_t col = i == g_join_cursor ? yellow : white;
            if (it == JI_CODE) {                        /* the code: a tap brings the keyboard up */
                draw_centered(fb, w, h, zl, y, shown, yellow);
                hit_row(&g_join_cursor, i, w, y, zl);
                y += font_height(zl) + 2;
                if (g_code_bad) { draw_centered(fb, w, h, zs, y, T(T_BAD_CODE), red); }
                y += font_height(zs) + 4;
            } else if (it == JI_PASTE || it == JI_JOIN) {   /* side by side */
                if (it == JI_JOIN) continue;
                const char *paste = T(T_PASTE), *join = T(T_JOIN_CODE);
                draw_text(fb, w, h, zm, w / 2 - 20 - text_width(zm, paste), y, paste, col);
                draw_text(fb, w, h, zm, w / 2 + 20, y, join, items[i + 1] == JI_JOIN && i + 1 == g_join_cursor ? yellow : white);
                hit_item(&g_join_cursor, i, 0, y - 3, w / 2, y + font_height(zm) + 3);
                hit_item(&g_join_cursor, i + 1, w / 2, y - 3, w, y + font_height(zm) + 3);
                y += step + 8;
#ifdef VIPER_P2P                                        /* the games nearby, below */
                if (net_link_problem() == 1) {
                    draw_centered(fb, w, h, zs, y, T(T_LOCAL_DENIED), red);
                    y += font_height(zs) + 3;
                    draw_centered(fb, w, h, zs, y, T(T_LOCAL_DENIED_HOW), grey);
                    y += font_height(zs) + 3;
                } else {
                    draw_centered(fb, w, h, zs, y, T(g_join_n ? T_GAMES_NEARBY : T_NEARBY_LOOKING), grey);
                    y += font_height(zs) + 4;
                }
#endif
            } else if (it == JI_BACK) {
                int yb = h - 10 - (font_height(zm) + 2);
                if (yb < y) yb = y;
                draw_centered(fb, w, h, zm, yb, T(T_BACK), col);
                hit_row(&g_join_cursor, i, w, yb, zm);
            } else {                                    /* a game nearby */
                char buf[32];
                snprintf(buf, sizeof buf, "%s %s", T(T_GAME), g_join_tags[it]);
                draw_centered(fb, w, h, zm, y, buf, col);
                hit_row(&g_join_cursor, i, w, y, zm);
                y += step;
            }
        }
        return;
    }
#endif
    if (g_screen == SCREEN_NET_JOIN) {
        char shown[16];
        int n = 0, len = g_code_len, total = len > 7 ? 10 : 7;
        for (int i = 0; i < total; i++) {               /* typed so far, dots for the rest */
            if (i == total - (total == 7 ? 4 : 5)) shown[n++] = ' ';
            shown[n++] = i < len ? g_code[i] : '.';
        }
        shown[n] = 0;
        draw_centered(fb, w, h, zm, 104, T(T_ENTER_CODE), white);
        draw_centered(fb, w, h, zl, 150, shown, yellow);
        if (g_code_bad) draw_centered(fb, w, h, zm, 206, T(T_BAD_CODE), red);
        draw_centered(fb, w, h, zs, 290, T(T_TO_JOIN), grey);
        draw_centered(fb, w, h, zs, 290 + font_height(zs) + 6, T(T_TO_PASTE), grey);
        return;
    }
    /* top to bottom, each block below the one before it (the fonts differ a lot between games) */
    const int gap = 3;
    int y = 24 + font_height(zl) + 10;
    if (st.role == NET_HOST) {
        if (st.portmap == 2) {
            draw_centered(fb, w, h, zs, y, T(T_SESSION_CODE), grey);
            y += font_height(zs) + gap;
            draw_centered(fb, w, h, zm, y, st.code, yellow);
            y += font_height(zm) + gap;
            draw_centered(fb, w, h, zs, y, T(st.problem[0] ? T_BEHIND_NAT : T_SHARE), st.problem[0] ? red : grey);
            y += font_height(zs);
        } else if (st.portmap == 3) {
            draw_centered(fb, w, h, zs, y, T(T_PORT_FAIL), red);
            y += font_height(zs) + gap;
            draw_centered(fb, w, h, zs, y, T(T_PORT_HAND), grey);
            y += font_height(zs);
        } else {
            draw_centered(fb, w, h, zs, y, T(T_OPENING), white);
            y += font_height(zs);
        }
#ifdef VIPER_P2P                                        /* and the phones nearby, by the game's tag */
        if (st.nearby[0]) {
            char buf[48];
            snprintf(buf, sizeof buf, "%s %s", T(T_NEARBY_HOST), st.nearby);
            y += gap;
            draw_centered(fb, w, h, zs, y, buf, yellow);
            y += font_height(zs);
        }
#endif
    } else if (st.role == NET_JOINING || st.role == NET_MEMBER) {
        char buf[64];
        if (st.role == NET_MEMBER) snprintf(buf, sizeof buf, "%s %d", T(T_IN_SESSION), st.id);
        else snprintf(buf, sizeof buf, "%s", T(T_JOINING));
        draw_centered(fb, w, h, zs, y, buf, white);
        y += font_height(zs) + gap;
#ifdef VIPER_P2P                                        /* a game nearby: its tag */
        if (strlen(st.code) == 3) snprintf(buf, sizeof buf, "%s %s", T(T_GAME), st.code);
        else snprintf(buf, sizeof buf, "%s", st.code);
        draw_centered(fb, w, h, zm, y, buf, yellow);
#else
        draw_centered(fb, w, h, zm, y, st.code, yellow);
#endif
        y += font_height(zm);
    } else if (st.result && st.result != NET_RES_LEFT) {
#ifdef VIPER_P2P                                        /* a game nearby: the link's own failures */
        int port_fail = net_link_problem() == 1 ? T_LOCAL_DENIED : T_PORT_FAIL;
        int bad_code = g_join_nearby ? T_GAME_GONE : T_BAD_CODE;
#else
        int port_fail = T_PORT_FAIL, bad_code = T_BAD_CODE;
#endif
        int msg = st.result == NET_RES_FULL ? T_FULL : st.result == NET_RES_CLOSED ? T_CLOSED :
                  st.result == NET_RES_PORT ? port_fail : st.result == NET_RES_BADCODE ? bad_code :
                  st.result == NET_RES_VERSION ? T_OTHER_VERSION : st.result == NET_RES_GAME ? T_OTHER_GAME : T_NO_ANSWER;
        draw_centered(fb, w, h, zs, y, T(msg), red);
        y += font_height(zs);
    }
    y += 10;
    if (st.role == NET_HOST || st.role == NET_MEMBER) {      /* the four cabinets */
        int left = w / 2 - 150, right = w / 2 + 150;
        for (int id = 1; id <= 4; id++, y += font_height(zs) + gap) {
            static const int state_text[] = { T_FREE, T_YOU, T_ARRIVING, T_LINKED, T_LOST };
            int s = st.node[id];
            char buf[32];
            snprintf(buf, sizeof buf, "%s %d", T(T_PLAYER), id);
            uint32_t col = s == NET_NODE_SELF ? yellow : s == NET_NODE_LINKED ? green : s == NET_NODE_LOST ? red : grey;
            draw_text(fb, w, h, zs, left, y, buf, col);
            const char *v = T(state_text[s]);
            draw_text(fb, w, h, zs, right - text_width(zs, v), y, v, col);
        }
        y += 6;
    }
    /* the items at the bottom, never over what is above them */
    int items[4], n = net_items(&st, items), step = font_height(zm) + 2;
    int y0 = h - 10 - n * step;
    if (y0 < y) y0 = y;
    if (g_net_cursor >= n) g_net_cursor = 0;
    for (int i = 0; i < n; i++) {
        int off = items[i] == T_START && net_linked_count() < 1;   /* waiting for a player */
        draw_centered(fb, w, h, zm, y0 + i * step, T(items[i]), off ? 0x707070 : i == g_net_cursor ? yellow : white);
        hit_row(&g_net_cursor, i, w, y0 + i * step, zm);
    }
}

static void draw_menu(uint32_t *fb, int w, int h) {
    const uint32_t white = 0xffffff, yellow = 0xffd800, grey = 0xc0c0c0;
    if (g_bind_open) { draw_bind(fb, w, h); return; }
    if (g_pcal_open) { draw_pcal(fb, w, h); return; }
    if (g_screen == SCREEN_NET || g_screen == SCREEN_NET_JOIN) { draw_net(fb, w, h); return; }
    int lang = menu_language();
    if (g_screen == SCREEN_MAIN) {
        /* a compact panel at the lower left (or another corner: profile menu_side), so the attract
         * stays visible */
        const int z = FONT_MEDIUM, step = font_height(z) * 7 / 8, pad = 12;
        int tw = 0, items[MAX_MAIN_ITEMS], n = main_items(items);
        for (int i = 0; i < n; i++) {
            int iw = text_width(z, T(items[i]));
            if (iw > tw) tw = iw;
        }
        const int left = GAME_ENH_MENU_RIGHT ? w - 24 - (tw + 2 * pad) : 24;
        int ph = n * step + 2 * pad - (step - font_height(z));
        int y0 = GAME_ENH_MENU_TOP ? 24 : h - ph - 40;
        dim_rect(fb, w, h, left, y0, left + tw + 2 * pad, y0 + ph, 150);
        for (int i = 0; i < n; i++) {
            draw_text(fb, w, h, z, left + pad, y0 + pad + i * step, T(items[i]), i == g_cursor ? yellow : white);
            hit_item(&g_cursor, i, left, y0 + pad + i * step - (step - font_height(z)) / 2, left + tw + 2 * pad,
                     y0 + pad + i * step + step - (step - font_height(z)) / 2);
        }
    } else if (g_screen == SCREEN_EXTRA) {
        /* the modes, the highlighted one described below the list */
        const int *ids;
        int n = modes_list(&ids), z = FONT_MEDIUM, step = font_height(z) + 6, y = 90;
        dim_rect(fb, w, h, 0, 0, w, h, 190);
        draw_centered(fb, w, h, FONT_LARGE, 24, T(T_EXTRA), yellow);
        for (int i = 0; i < n; i++, y += step) {
            draw_centered(fb, w, h, z, y, modes_text(ids[i], 0, lang), i == g_extra_cursor ? yellow : white);
            hit_row(&g_extra_cursor, i, w, y, z);
        }
        draw_centered(fb, w, h, z, y + step / 2, T(T_BACK), g_extra_cursor == n ? yellow : white);
        hit_row(&g_extra_cursor, n, w, y + step / 2, z);
        if (g_extra_cursor < n) {
            int ys = h - 20 - 2 * (font_height(FONT_SMALL) + 4);
            for (int k = 1; k <= 2; k++, ys += font_height(FONT_SMALL) + 4)
                draw_centered(fb, w, h, FONT_SMALL, ys, modes_text(ids[g_extra_cursor], k, lang), grey);
        }
    } else if (g_screen == SCREEN_OPTIONS) {
        static const int items[N_PAGES + 1] = { T_GAME, T_SOUND, T_DISPLAY, T_CONTROLS, T_BACK };
        const int z = FONT_MEDIUM, step = font_height(z) + 8;
        dim_rect(fb, w, h, 0, 0, w, h, 190);
        draw_centered(fb, w, h, FONT_LARGE, 36, T(T_OPTIONS), yellow);
        for (int i = 0; i <= N_PAGES; i++) {
            draw_centered(fb, w, h, z, 95 + i * step + (i == N_PAGES ? step / 2 : 0), T(items[i]), i == g_opt_cursor ? yellow : white);
            hit_row(&g_opt_cursor, i, w, 95 + i * step + (i == N_PAGES ? step / 2 : 0), z);
        }
    } else if (g_screen == SCREEN_PAGE) {
        static const int titles[N_PAGES] = { T_GAME, T_SOUND, T_DISPLAY, T_CONTROLS };
        const int z = FONT_MEDIUM, step = font_height(z) + 4, left = 40, right = w - 40;
        int rows[MAX_GAME_OPTIONS + 2], n = page_rows(g_page, rows);
        dim_rect(fb, w, h, 0, 0, w, h, 190);
        draw_centered(fb, w, h, FONT_LARGE, 24, T(titles[g_page]), yellow);
        /* more rows than the screen holds (GTI Club 2's DISPLAY page, its font being larger): those
         * that fit, following the cursor, an arrow where more are; BACK stays below them */
        static int top;
        int fit = (h - 8 - font_height(z) - step / 2 - 90) / step, vis = n;
        if (n > fit && fit > 0) {
            vis = fit;
            if (g_page_cursor < n) {
                if (g_page_cursor < top) top = g_page_cursor;
                if (g_page_cursor >= top + vis) top = g_page_cursor - vis + 1;
            }
            if (top > n - vis) top = n - vis;
            if (top < 0) top = 0;
        } else top = 0;
        if (top > 0) draw_arrow(fb, w, h, w / 2, 90 - 6 - ARROW_H, 1, grey);
        if (top + vis < n) draw_arrow(fb, w, h, w / 2, 90 + vis * step + (step / 2 - ARROW_H) / 2, 0, grey);
        int y = 90;
        for (int i = top; i < top + vis; i++, y += step) {
            uint32_t col = i == g_page_cursor ? yellow : white;
            const char *label, *value;
            char buf[64];
            if (rows[i] == -1) { label = T(T_DISPLAY); value = T(g_set.fullscreen ? T_FULLSCREEN : T_WINDOW); }
            else if (rows[i] == -2) { label = T(T_SHOW_FPS); value = T(g_set.show_fps ? T_ON : T_OFF); }
            else if (rows[i] == -3) {
                label = T(T_RESOLUTION);
                if (g_set.scale) snprintf(buf, sizeof buf, "%dX", effective_scale());
                else snprintf(buf, sizeof buf, "AUTO %dX", effective_scale());
                value = buf;
            }
            else if (rows[i] == -9) { label = T(T_STICK_RESPONSE); value = k_stick_response_name[frontend_stick_response()]; }
            else if (rows[i] == -30) { label = T(T_CROSSHAIR); value = k_crosshair_name[frontend_crosshair_color()]; }
            else if (rows[i] == -31) { label = T(T_CROSSHAIR_SIZE); value = k_crosshair_size_name[frontend_crosshair_size()]; }
            else if (rows[i] == -32) { label = T(T_SHOT_FLASH); value = T(g_set.shot_flash ? T_ON : T_OFF); }
            else if (rows[i] == -5) { label = T(T_RUMBLE); value = rumble_text(buf, sizeof buf); }
            else if (rows[i] == -20) { label = T(T_FFB); value = ffb_text(buf, sizeof buf); }
            else if (rows[i] == -21) { label = T(T_FFB_DEVICE); value = wheel_ffb_device_name() ? wheel_ffb_device_name() : T(T_AUTO); }
            else if (rows[i] == -22) { label = T(T_FFB_DIRECTION); value = T(wheel_ffb_invert() ? T_INVERTED : T_NORMAL); }
            else if (rows[i] == -23) { label = T(T_FFB_TEST); value = wheel_ffb_status(); }
            else if (rows[i] == -27) { label = T(T_FFB_DETECT); value = g_detect_result == 1 ? T(T_DONE) : g_detect_result == 2 ? T(T_NOT_MOVED) : ""; }
            else if (rows[i] == -24) { label = T(T_WHEEL_RANGE); snprintf(buf, sizeof buf, "%d", wheel_range()); value = buf; }
            else if (rows[i] == -25) { label = T(T_WHEEL_DEADZONE); snprintf(buf, sizeof buf, "%d", wheel_deadzone()); value = buf; }
            else if (rows[i] == -28) {
                label = T(T_PEDAL_CAL);
                value = g_pcal_result == 1 ? T(T_DONE) : g_pcal_result == 2 ? T(T_PEDALS_NOT_MOVED) : "";
            }
            else if (rows[i] == -26) { label = T(T_MAPPING); value = ""; }
            else if (rows[i] == -13) { label = T(T_STEERING); value = T(frontend_steering_mode() ? T_TILT : T_TOUCH); }
            else if (rows[i] == -10) { label = T(T_FILTERING); value = k_filtering_name[g_set.filtering]; }
            else if (rows[i] == -11) { label = T(T_RENDERER); value = k_renderer_name[g_set.renderer]; }
            else if (rows[i] == -12) { label = T(T_FRAME_RATE); value = frame_rate_text(buf, sizeof buf); }
            else if (rows[i] == -4) { label = T(T_ASPECT); value = k_aspect_name[g_set.aspect]; }
            else {
                const GameOption *o = &k_game_options[rows[i]];
                label = lang ? o->label_it : o->label_en;
                value = option_value_text(o, g_opt_value[rows[i]], lang, buf, sizeof buf);
            }
            /* a value that does not fit next to its label falls back to the small font */
            int zv = text_width(z, label) + text_width(z, value) + 16 > right - left ? FONT_SMALL : z;
            draw_text(fb, w, h, z, left, y, label, col);
            draw_text(fb, w, h, zv, right - text_width(zv, value), y + (font_height(z) - font_height(zv)), value, col);
            hit_row(&g_page_cursor, i, w, y, z);
        }
        draw_text(fb, w, h, z, left, y + step / 2, T(T_BACK), g_page_cursor == n ? yellow : white);
        hit_row(&g_page_cursor, n, w, y + step / 2, z);
    } else {
        static const int heads[] = { T_ORIGINAL_GAME, T_RECOMPILATION, T_VOODOO };
        static const char *const names[] = { "KONAMI", "SPITA90", "MAME" };
        dim_rect(fb, w, h, 0, 0, w, h, 190);
        draw_centered(fb, w, h, FONT_LARGE, 24, T(T_CREDITS), yellow);
        for (int i = 0, y = 80; i < 3; i++, y += 66) {
            draw_centered(fb, w, h, FONT_SMALL, y, T(heads[i]), grey);
            draw_centered(fb, w, h, FONT_MEDIUM, y + 24, names[i], white);
        }
        const int step = font_height(FONT_MEDIUM) + 6, y = h - 24 - 2 * step;
        draw_centered(fb, w, h, FONT_MEDIUM, y, T(T_SUPPORT), g_support_cursor == 0 ? yellow : white);
        draw_centered(fb, w, h, FONT_MEDIUM, y + step, T(T_BACK), g_support_cursor == 1 ? yellow : white);
        hit_row(&g_support_cursor, 0, w, y, FONT_MEDIUM);
        hit_row(&g_support_cursor, 1, w, y + step, FONT_MEDIUM);
    }
}

/* RT_ENH_MENU="seconds:action,..." (up/down/left/right/ok/back/esc) drives the menu in headless
 * tests; "name=TEXT" types TEXT in the name entry ('<' for DEL, '>' for END), "code=TEXT" in the
 * MULTIPLAYER code entry ('>' joins) */
static void scripted_menu(void) {
    static const char *next = (const char *)-1;
    if (next == (const char *)-1) next = getenv("RT_ENH_MENU");
    while (next && *next) {
        char *colon;
        double t = strtod(next, &colon);
        if (*colon != ':' || (double)rt_now() / CPU_HZ < t) return;
        const char *a = colon + 1;
        if (!strncmp(a, "esc", 3)) { enh_escape(); const char *c = strchr(a, ','); next = c ? c + 1 : NULL; continue; }
        if (!strncmp(a, "name=", 5)) {
            for (a += 5; *a && *a != ','; a++) enh_name_type(*a == '<' ? '\b' : *a == '>' ? '\r' : *a);
            next = *a ? a + 1 : NULL;
            continue;
        }
        if (!strncmp(a, "code=", 5)) {                 /* the MULTIPLAYER code entry; '>' joins */
            for (a += 5; *a && *a != ','; a++) enh_code_key(*a == '>' ? '\r' : *a);
            next = *a ? a + 1 : NULL;
            continue;
        }
        int action = !strncmp(a, "up", 2) ? ENH_UP : !strncmp(a, "down", 4) ? ENH_DOWN :
                     !strncmp(a, "left", 4) ? ENH_LEFT : !strncmp(a, "right", 5) ? ENH_RIGHT :
                     !strncmp(a, "ok", 2) ? ENH_OK : ENH_BACK;
        enh_menu_action(action);
        const char *comma = strchr(a, ',');
        next = comma ? comma + 1 : NULL;
    }
}
