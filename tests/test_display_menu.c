#include "../runtime/enhanced.c"
#include "fixtures/wheel_stubs.h"
#include <assert.h>
uint8_t *g_ram;
static int applied_filter;
int frontend_rumble_multiplier(void) {return 100;}
void frontend_set_rumble_multiplier(int v) {(void)v;}
int frontend_stick_response(void) {return 2;}
void frontend_set_stick_response(int v) {(void)v;}
int frontend_crosshair_color(void) { return 0; }
int frontend_crosshair_size(void) { return 1; }
void frontend_set_crosshair(int c, int s) { (void)c; (void)s; }
void voodoo_set_filtering(int n) {applied_filter=n;}
void voodoo_set_scale(int n) {(void)n;}
void voodoo_set_wide(int n) {(void)n;}
void voodoo_add_black_fill(unsigned rgb) { (void)rgb; }
void rt_log(const char *s,...) {(void)s;}
uint8_t *hw_nvram(void) {static uint8_t nv[8192];return nv;}
uint64_t rt_now(void) {return 0;}
/* reached through the menu, never called here: link play (net.c), the frame rate (interp.c), the
 * EXTRA modes (modes.c) */
int interp_supported(void) {return 1;}
int modes_list(const int **ids) {*ids=NULL;return 0;}
void modes_select(int mode) {(void)mode;}
int net_game_halted(void) {return 0;}
int net_linked_count(void) {return 0;}
void net_status(NetStatus *st) {memset(st,0,sizeof *st);}
void net_request_host(void) {}
void net_request_stop(void) {}
void net_request_start(void) {}
int main(int argc, char **argv) {
 assert(argc==2);
 g_enhanced=1;g_font=(uint8_t*)1;g_booted=1;g_frame=g_attract_frame=100;
 snprintf(g_settings_path,sizeof g_settings_path,"%s",argv[1]);
 g_screen=SCREEN_PAGE;g_page=PAGE_DISPLAY;g_page_cursor=0;
 int rows[MAX_GAME_OPTIONS+2];int count=page_rows(PAGE_DISPLAY,rows);
 int filter_row=-1;for(int i=0;i<count;i++) if(rows[i]==-10) filter_row=i;
 assert(filter_row>=0 && g_set.filtering==0);
 for(int i=0;i<filter_row;i++) enh_menu_action(ENH_DOWN);
 enh_menu_action(ENH_RIGHT);assert(g_set.filtering==1 && applied_filter==1 && enh_filtering()==1);
 enh_menu_action(ENH_RIGHT);assert(g_set.filtering==0 && applied_filter==0);
 enh_menu_action(ENH_LEFT);assert(g_set.filtering==1 && applied_filter==1);
 g_set.filtering=0;settings_load();assert(g_set.filtering==1);
 FILE *f=fopen(g_settings_path,"w");assert(f);fputs("filtering = 99\n",f);fclose(f);
 settings_load();assert(g_set.filtering==0);
 g_enhanced=0;g_set.filtering=1;assert(enh_filtering()==0);
 remove(g_settings_path);
 puts("filtering menu toggle, live application and persistence: passed");
}
