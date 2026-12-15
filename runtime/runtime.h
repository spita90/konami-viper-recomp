/* Internal runtime interfaces (not used by generated code). */
#pragma once
#include "ppc_rt.h"
#include <stdio.h>

#ifdef _WIN32                       /* the few POSIX calls the runtime uses, on the MSVC runtime */
#define localtime_r(t, tm) localtime_s(tm, t)
#define setenv(k, v, o) _putenv_s(k, v)
#define unsetenv(k) _putenv_s(k, "")
#endif

extern PPCContext g_ctx;

/* logging / errors */
void rt_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void rt_fatal(const char *why) __attribute__((noreturn));
int rt_verbose(void);
void rt_dump_state(void);

/* virtual time: CPU cycles of the 203.2128 MHz core */
#define CPU_HZ 203212800.0
#define US_TO_CYC(us) ((uint64_t)((us) * (CPU_HZ / 1e6)))
uint64_t rt_now(void);
typedef struct { PPCContext ctx; int64_t slice; } RtSandbox;
void rt_sandbox_enter(PPCContext *c, RtSandbox *s);    /* guest code outside the emulated time */
void rt_sandbox_leave(PPCContext *c, const RtSandbox *s);
int rt_sandbox_stopped(void);                          /* the sandbox's code was stopped (cpu.c) */
void rt_sandbox_fault(const char *why);                /* a device met what no list holds: stop it */
uint64_t rt_timebase(void);
void rt_shorten_slice(uint64_t until);

typedef void (*SchedCb)(void *arg);
void rt_sched_at(uint64_t cycle, SchedCb cb, void *arg);
void rt_sched_cancel(SchedCb cb, void *arg);
uint64_t rt_sched_next(void);
void rt_sched_run(uint64_t now);

/* dispatch / fibers */
void rt_register_module(const RtModuleInfo *m);
RtFn rt_lookup(uint32_t addr);
void rt_start(uint32_t pc);

/* interrupt controller */
enum {
    EPIC_IRQ0 = 0, EPIC_IRQ1, EPIC_IRQ2, EPIC_IRQ3, EPIC_IRQ4,
    EPIC_I2C = 16, EPIC_DMA0, EPIC_DMA1, EPIC_MSG,
    EPIC_GT0 = 20, EPIC_GT1, EPIC_GT2, EPIC_GT3, EPIC_NUM
};
void epic_raise(int irq);
int rt_irq_line(void);

/* devices */
typedef struct HwConfig {
    const char *cf_image;       /* raw CF card image (chdman extracthd output) */
    const char *nvram_path;     /* M48T58 contents (8 KiB) */
    const char *ds2430_path;    /* 40-byte DS2430A dump */
    const char *bios_path;      /* 941b01.u25 (only mapped for reads) */
    const char *nvram_save;     /* where the NVRAM is persisted (loaded instead of nvram_path if present) */
} HwConfig;

void hw_init(const HwConfig *cfg);
uint32_t hw_boot_param(void);    /* r31 at kernel entry, as the BIOS builds it */
uint8_t *hw_nvram(void);         /* M48T58 image (0x2000 bytes), guest thread only */
void hw_nvram_options_fix(uint8_t *nv);   /* recomputes the TEST MODE option block checksum (and its copy) */
int hw_boot_check_active(void);  /* the boot's motor check of the wheel is running (profile inputs.motor_check) */

/* enhanced (conversion) mode, runtime/enhanced.c */
extern int g_enhanced;
void enh_on_frame(const uint32_t *frame, int w, int h);
int enh_in_attract(void);
int enh_lobby_ready(void);                             /* link play: a START from the lobby is taken now */
enum { ENH_UP, ENH_DOWN, ENH_LEFT, ENH_RIGHT, ENH_OK, ENH_BACK };
void enh_init(const char *work, const char *settings); /* fonts, port settings */
int enh_want_fullscreen(void);
void enh_set_fullscreen(int on);
int enh_want_window(int *r);                           /* both modes: x, y, w, h; 0 if none */
void enh_set_window(const int *r);
void enh_set_display(int picture_h, int max_scale);     /* AUTO resolution: picture height on screen, px */
int interp_hook(PPCContext *c, uint32_t pc);           /* frames in between (interp.c): 1 if pc is its hook */
int interp_supported(void);                            /* the profile has its hooks */
unsigned long long interp_frames(void);                /* frames in between drawn so far */
void interp_set_display(uint64_t vsync, uint64_t period); /* frontend: a vsync and the period, emulated cycles */
void enh_set_refresh(int hz);                          /* frontend: the fastest screen's refresh (FRAME RATE values) */
int enh_frame_rate(void);                              /* frames a second at most: 0 original, 60, 120 */
int enh_menu_active(void);                             /* attract menu on screen */
void enh_menu_action(int action);
int enh_code_entry_active(void);                       /* MULTIPLAYER: typing a session code */
int enh_text_input_active(void);                       /* name entry or code entry: SDL text input on */
void enh_code_key(int ch);                             /* a character, '\b' delete, '\r' join */
void enh_code_paste(const char *text);                 /* Ctrl/Cmd+V: replaces what was typed */
int enh_start_held(void);                              /* START GAME: hold START for the game */
int enh_quit_requested(void);
const char *enh_take_url(void);                        /* SUPPORT: a page to open in the browser, or NULL */
void enh_draw_overlay(uint32_t *fb, int w, int h);     /* menu over a 0xAARRGGBB frame */
int enh_draw_overlay_layer(uint32_t *fb, int w, int h); /* alone, premultiplied; 0: nothing drawn */
int enh_filtering(void);                                /* enhanced mode, FILTERING: 0 original, 1 disabled */
int enh_want_gpu(void);                                 /* enhanced mode, RENDERER = HARDWARE */
void enh_renderer_software(void);                       /* RENDERER = SOFTWARE, saved (GPU start failed) */
int enh_turbo(void);                                   /* boot/apply: run unpaced, muted */
int enh_restart_requested(void);                       /* new settings written: restart */
void enh_set_headless(int on);
int enh_escape(void);                                  /* Esc: pause / back; 0 = not handled */
int enh_paused(void);
#ifdef VIPER_P2P
int enh_link_menu_active(void);                        /* linked race: leave the session? */
void enh_link_answer(int leave);                       /* its answer from a key or a button */
#else
static inline int enh_link_menu_active(void) { return 0; }
#endif
int enh_inputs_owned(void);                            /* the enhanced layer drives IN3/IN4 */
int enh_name_entry_active(void);                       /* rankings name entry: letters from the keyboard */
int enh_name_type(int ch);                             /* a letter, '\b' DEL, '\r' END; 1 if accepted */
void enh_name_step(int dir);                           /* previous (-1) / next (+1) letter on the wheel */
int enh_wheel_select_active(void);                     /* a choice from the wheel (course, transmission): */
void enh_wheel_select_step(int dir);                   /* Left/Right step (-1/+1, left to right) */
double enh_wheel_select_pos(void);                     /* and the wheel is held here (-1..1) */
void hw_shutdown(void);
void nvram_save(void);
void rt_pace_vblank(void);
void audio_frontend_push(const uint8_t *blk);
int frontend_run(int scale, int scale_explicit);     /* --scale given: its size, not the saved one */
void frontend_set_motor(uint8_t command); /* guest -> host, atomic cabinet motor output */
uint32_t hw_read(uint32_t ea, int size);
void hw_write(uint32_t ea, int size, uint32_t v);

/* voodoo 3 (MAME core, runtime/voodoo/) - offsets in bytes, LE register values */
void voodoo_init(void);
uint32_t voodoo_reg_read(uint32_t off);
void voodoo_reg_write(uint32_t off, uint32_t v, uint32_t mask);
uint32_t voodoo_lfb_read(uint32_t off);
void voodoo_lfb_write(uint32_t off, uint32_t v, uint32_t mask);
uint32_t voodoo_io_read(uint32_t off);
void voodoo_io_write(uint32_t off, uint32_t v, uint32_t mask);
uint64_t voodoo_get_frame(uint32_t *dst, int max_pixels, int *w, int *h);
const uint8_t *voodoo_vram(uint32_t *size);
void voodoo_set_gpu(int on);                           /* GPU renderer (voodoo_gpu.h, gpu_gl.cpp) */
int voodoo_gpu_active(void);
void gpu_gl_run_headless(uint32_t vram_size);          /* RT_GPU_BENCH=1 --headless: never returns */
void gpu_gl_stop(void);         /* before exit() on another thread: the drawing thread stops outside OpenGL */
/* network link (net.c): the LANC ring over UDP */
extern int g_net_id;                                   /* NETWORK ID of this node, 0 = no link */
int net_host(int port, int buffer);
int net_join(const char *peer, int port, int id, uint32_t token, int buffer);
int net_active(void);
int net_hot_target(void);                              /* live ID change: the ID to take now, 0 none */
void net_hot_request(int id);
void net_hot_switched(int id);
void net_cycle(uint8_t *lanc_ram);
void net_frame(void);                                  /* every video frame */
int net_game_halted(void);                             /* the game stopped its link (NETWORK ERROR) */
int net_session_over(void);                            /* left, closed or lost */
void net_leave(void);
void net_off(void);
void net_shutdown(void);                               /* at exit: LEAVE / CLOSE */
#define NET_DEFAULT_PORT 24700                 /* IANA-unassigned block 24681-24726 */
/* link play, for the menu: a snapshot of the state, and requests carried out on the guest thread */
enum { NET_OFF, NET_HOST, NET_JOINING, NET_MEMBER };
enum { NET_RES_NONE, NET_RES_LEFT, NET_RES_FULL, NET_RES_CLOSED, NET_RES_NOANSWER, NET_RES_PORT, NET_RES_BADCODE, NET_RES_VERSION, NET_RES_GAME };
enum { NET_NODE_NONE, NET_NODE_SELF, NET_NODE_JOINING, NET_NODE_LINKED, NET_NODE_LOST };
typedef struct {
    int role, id, over, result, portmap;    /* portmap: 0 idle 1 working 2 open 3 failed */
    char code[32], problem[160];
    int node[5];                            /* by NETWORK ID */
#ifdef VIPER_P2P
    char nearby[8];                         /* the host: its game's tag for the phones nearby */
#endif
} NetStatus;
void net_status(NetStatus *st);
void net_request_host(void);
void net_request_join(const char *code);
void net_request_stop(void);
void net_request_start(void);                          /* the host starts the race for all */
int net_start_signal(void);                            /* a member: the host started it (pending) */
void net_start_taken(void);
int net_linked_count(void);
void net_requests(int buffer);
void net_set_port(int port);                           /* the menu's host port (--net-port) */
int net_code_encode(const char *ip, int port, char *out, size_t n);   /* session code XXXXX-XXXXX */
int net_code_decode(const char *code, char *hostport, size_t n);
/* VIPER_P2P (net_p2p.m): the games nearby, by their tags (the session codes of that transport),
 * looked for while the JOIN screen is up; 1 if the local network access was refused, 2 another
 * failure */
void net_browse(int on);
int enh_join_request(void);            /* JOIN: 1 the keyboard asked for, 2 PASTE (the frontend's) */
int net_nearby(char tags[][8], int max);
int net_link_problem(void);
void portmap_start(int port);                          /* portmap.c: the host's port on the router */
void portmap_stop(void);                               /* never waits: the job cleans up by itself */
void portmap_stop_wait(int wait);                      /* at exit: waits up to 1.5 s for the removal */
int portmap_status(char *pub, int publen, int *pubport, char *problem, int problemlen);   /* 0 idle 1 working 2 open 3 failed */
const uint8_t *voodoo_vram(uint32_t *size);          /* VRAM, to read (no sync with the renderer) */
uint8_t *voodoo_vram_for_write(void);                /* VRAM, to write: waits for the renderer */
void voodoo_stats(void);
void rt_eat_cycles(uint32_t n);

/* helpers for little-endian peripherals on the big-endian bus */
static inline uint32_t le_bus_read(uint32_t reg, int k, int size) {
    if (size == 4) return bswap32(reg);
    if (size == 2) return (((reg >> (8 * k)) & 0xff) << 8) | ((reg >> (8 * (k + 1))) & 0xff);
    return (reg >> (8 * k)) & 0xff;
}
static inline uint32_t le_bus_write(uint32_t old, int k, int size, uint32_t v) {
    if (size == 4) return bswap32(v);
    if (size == 2) {
        old &= ~((0xffu << (8 * k)) | (0xffu << (8 * (k + 1))));
        return old | (((v >> 8) & 0xff) << (8 * k)) | ((v & 0xff) << (8 * (k + 1)));
    }
    old &= ~(0xffu << (8 * k));
    return old | ((v & 0xff) << (8 * k));
}

int frontend_stick_response(void); /* 0 linear, 1 soft, 2 extra soft */
void frontend_set_stick_response(int response);
/* the light gun's sight: colour 0 = the system's crosshair, 1-6 white, red, green, yellow, cyan,
 * magenta, 7 none (a real light gun's own sight); size 0-2 small, medium, large */
#define FRONTEND_CROSSHAIR_COLORS 8
#define FRONTEND_CROSSHAIR_OFF 7
#define FRONTEND_CROSSHAIR_SIZES 3
int frontend_crosshair_color(void);
int frontend_crosshair_size(void);
void frontend_set_crosshair(int color, int size);
int frontend_rumble_multiplier(void); /* 100 = default strength, range 0..400 */
void frontend_set_rumble_multiplier(int percent);
#ifdef VIPER_MOBILE
int frontend_steering_mode(void);     /* touch controls: 0 the steering stick, 1 tilting the device */
void frontend_set_steering_mode(int mode);
int frontend_tilt_available(void);    /* tilt steering can be offered (a motion sensor) */
#else                                 /* no tilt: the option is not offered */
static inline int frontend_steering_mode(void) { return 0; }
static inline int frontend_tilt_available(void) { return 0; }
#endif
/* the touch controls (VIPER_MOBILE): taps on the menus, their labels in the game font (enhanced.c) */
int enh_menu_tap(double nx, double ny);       /* a tap at (0..1 of the picture) on a menu item */
int enh_menu_at_top(void);                    /* the main menu: BACK has nowhere to go */
int enh_label_width(const char *s, int px_h, int *w);
void enh_label_draw(uint32_t *fb, int w, int h, const char *s, uint32_t rgb);
