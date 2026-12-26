/* Native Linux build: the Windows-only sample profiler (a dev tool), and,
 * in a build without the GPU renderer, the F2 / F3 menu: without
 * XBOXRECOMP_DXVK overlay.cpp is not built (it draws with the GPU renderer,
 * piece N3.10), so what the game's C code asks the menu is answered as "no
 * menu is open". CONKER_HAVE_UI (root CMakeLists.txt): the real menu is
 * built. Not compiled on Windows. */
#if !defined(_WIN32)
#include <stddef.h>
#include <stdio.h>

#if !defined(CONKER_HAVE_UI)
int  overlay_menu_open(void)               { return 0; }
int  overlay_pad_menu(void)                { return 0; }
int  overlay_pad_last(void)                { return 0; }
int  overlay_cheats_up(void)               { return 0; }
int  overlay_blocks_pause(void)            { return 0; }
int  overlay_pause_wanted(unsigned *age_ms) { if (age_ms) *age_ms = 0; return 0; }
int  overlay_cheat_keys_free(void)         { return 1; }
int  overlay_fly_input_free(void)          { return 1; }
void overlay_pause_refused(void)           {}
void overlay_open_cheats(void)             {}
void overlay_timescale_pause(int on)       { (void)on; }
void overlay_pub_quit(void)                {}
void overlay_photo_shot(void)              {}
void overlay_photo_panel(void)             {}

/* ui_text.cpp: the menus' translations; English without it (T: gpu_check.c). */
const char *ui_text_in(const char *code, const char *en) { (void)code; return en; }
const char *T(const char *en) { return en; }
void ui_text_frame(void) {}

/* main.c / console.c's other calls into the menu: nothing set up, no FPS
 * readout, the launcher's --dump-settings / --list-pads print nothing, no
 * developer shots. */
void   overlay_init(void)                  {}
void   overlay_dump_settings(FILE *f)      { (void)f; }
void   overlay_list_pads(FILE *f)          { (void)f; }
double overlay_fps_now(void)               { return 0.0; }
void   overlay_set_metrics(int level)      { (void)level; }
int    overlay_metrics(void)               { return 0; }

/* wireframe.cpp (to-do 58, drawn by the menu's ImGui): nothing to draw on. */
int  wireframe_overlay_get(void)           { return 0; }
void wireframe_overlay_set(int bits)       { (void)bits; }
void   overlay_binds_changed(void)         {}

long overlay_dev_shot(const char *path, char *why, size_t why_size)
{
    (void)path;
    if (why && why_size)
        snprintf(why, why_size, "no menu in a build without the GPU renderer");
    return 0;
}

int overlay_dev_shot_result(long seq, char *msg, size_t size)
{
    (void)seq; (void)msg; (void)size;
    return 0;                                   /* none waiting */
}

/* The 0.9.0 menus' C++ side (game_page.cpp's page kit, Advanced, the Play
 * page) draws with the GPU renderer too: without it no page opens, so the
 * first-time setup, the Play page and the boss rush's pages say "not shown"
 * and their C side goes on as with a page declined. */
#include <string.h>
#include "game_page.h"
#include "advanced_menu.h"
#include "menu_layout.h"

int  game_page_open(GamePageFn fn, void *user, const char *name)
{ (void)fn; (void)user; (void)name; return 0; }
int  game_page_open_over(GamePageFn fn, void *user, const char *name)
{ (void)fn; (void)user; (void)name; return 0; }
int  game_page_up(void)                    { return 0; }
int  game_page_is(GamePageFn fn)           { (void)fn; return 0; }
void game_page_close(void)                 {}
int  game_page_building(void)              { return 0; }
int  game_page_typing(void)                { return 0; }
int  overlay_pad_list_open(void)           { return 0; }
void  gp_backdrop_box(float x0, float y0, float x1, float y1, float fade, float alpha)
{ (void)x0; (void)y0; (void)x1; (void)y1; (void)fade; (void)alpha; }
void  gp_prompts_y(float y)                { (void)y; }
void  gp_page_lift(float dy)               { (void)dy; }
int  game_page_demo(void)                  { return 0; }
float gp_text(float x, float y, const char *utf8, const GpText *t)
{ (void)x; (void)y; (void)utf8; (void)t; return 0.0f; }
float gp_text_width(const char *utf8, const GpText *t) { (void)utf8; (void)t; return 0.0f; }
float gp_text_wrapped(float x, float y, float width, const char *utf8, const GpText *t, float line_gap)
{ (void)x; (void)y; (void)width; (void)utf8; (void)t; (void)line_gap; return 0.0f; }
void  gp_backdrop(float half, float alpha)  { (void)half; (void)alpha; }
void  gp_backdrop_rect(float half_w, float half_h, float alpha) { (void)half_w; (void)half_h; (void)alpha; }
void  gp_page_column(float centre, float width, float scale) { (void)centre; (void)width; (void)scale; }
float gp_half_width(void)                  { return 0.0f; }
float gp_picture_half_width(void)          { return 0.0f; }
const char *gp_lang(void)                  { return "english"; }
const char *gp_tr(const char *en)          { return en; }
int   gp_input(void)                       { return 0; }
void  gp_sound(int cue)                    { (void)cue; }
void  gp_question_open(GpQuestion *q)      { (void)q; }
void  gp_question_open_at(GpQuestion *q, int yes_first) { (void)q; (void)yes_first; }
int   gp_question(GpQuestion *q, const char *text, const char *yes, const char *no)
{ (void)q; (void)text; (void)yes; (void)no; return 0; }
void  gp_choice_open(GpChoice *c, int cursor) { (void)c; (void)cursor; }
int   gp_choice(GpChoice *c, const char *text, const char *const *answers, int n)
{ (void)c; (void)text; (void)answers; (void)n; return 0; }
void  gp_list_open(GpList *l)              { (void)l; }
void  gp_list_begin(GpList *l, const char *title, const char *const *tabs, int ntabs)
{ (void)l; (void)title; (void)tabs; (void)ntabs; }
void  gp_list_row(GpList *l, const GpRow *r) { (void)l; (void)r; }
GpEvent gp_list_end(GpList *l)             { GpEvent e; (void)l; memset(&e, 0, sizeof e); return e; }
void  gp_prompts(const int *buttons, const char *const *words, int n) { (void)buttons; (void)words; (void)n; }
void  gp_keyboard_open(GpKeyboard *k, const char *text, int max) { (void)k; (void)text; (void)max; }
int   gp_keyboard(GpKeyboard *k, const char *title) { (void)k; (void)title; return 0; }
void  gp_keyboard_fit(float half_width) { (void)half_width; }
int   overlay_pause_from_focus(void) { return 0; }   /* to-do 490 (photo_mode.c) */
void  gp_options_open(GpOptions *o)        { (void)o; }
int   gp_options(GpOptions *o, const GpOptSpec *spec) { (void)o; (void)spec; return 0; }
void  gp_options_close(GpOptions *o)       { (void)o; }
int   play_page_open(void)                 { return 0; }
/* overlay.cpp's / setup_backdrop.cpp's parts the C side calls: nothing saved, no
 * question, no rows (main.c's --dump-rows prints none), no vignette. */
int   options_set(const char *key, const char *value) { (void)key; (void)value; return 0; }
void  overlay_open_quit(void)              {}
void  overlay_dump_rows(FILE *f)           { (void)f; }
void  setup_vignette_draw(float closed, unsigned w, unsigned h) { (void)closed; (void)w; (void)h; }
int   advanced_menu_ok(void)               { return 0; }
int   advanced_menu_open(const char *from) { (void)from; return 0; }
int   advanced_menu_open_mp(const char *from) { (void)from; return 0; }   /* to-dos 375 / 376 */
void  qo_post(int row, int dir, unsigned seq) { (void)row; (void)dir; (void)seq; }  /* to-do 376 */
int   qo_snapshot(void *out)               { (void)out; return 0; }
int   advanced_menu_open_mp_cat(int cat, const char *from) { (void)cat; (void)from; return 0; } /* 375 */
void  mpo_want(int cat, int sub)           { (void)cat; (void)sub; }      /* to-do 375 (mp_options_rows.cpp) */
int   mpo_copy(void *out, unsigned have_gen) { (void)out; (void)have_gen; return 0; }
void  mpo_set(const char *key, const char *value) { (void)key; (void)value; }
const char *mpo_cat_title(int cat)         { (void)cat; return ""; }
int   advanced_menu_word16(int game_lang, uint16_t *out, int max)
{ (void)game_lang; (void)max; if (out && max > 0) out[0] = 0; return 0; }
#endif /* !CONKER_HAVE_UI */

void sample_profiler_frame(void)           {}
void sample_profiler_start(void)           {}
void sample_profiler_dump_threads(void)    {}

/* bug_report_win.c's window: src/compat/bug_report_posix.c (N3.11). */
#endif
