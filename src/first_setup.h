/*
 * The first-time setup (to-do 320; docs/menus-1.0.0.md sections 1, 4 and 7,
 * docs/research/menus-1.0.0/c-live-settings.md): at a start whose settings.ini
 * says first_setup = new or again, the boot is held in the intro movie's place
 * while a game-style page asks "Take a second to configure your game, won't
 * ya?"; when it ends the start goes on as a normal start by the (new)
 * settings: the intro movie unless Skip Intro, then the walk-in unless Skip
 * Walk In, else the menu. Behind settings_preview (on since 0.9.0).
 * RECOMP_FIRST_SETUP=0: never (test kits), 1: at every start.
 */
#ifndef FIRST_SETUP_H
#define FIRST_SETUP_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* main.c, after settings_load and decensor_init, before save_names_init:
 * whether the setup runs at this start, and whether the player is returning
 * ("Welcome back": first_setup was again, or saves\ held a save). */
void first_setup_init(const char *save_dir);

/* ---- The boot's hooks (recomp_manual.c, game thread) --------------------- */

/* sub_001F6D10 (the intro movie's start): 1 = the setup takes the movie's
 * place at this start (the wrapper returns without starting it). */
int  first_setup_boot_movie(void);

/* sub_001F6C50 (the boot's update, eax = its record), first thing: */
enum {
    FIRST_SETUP_NONE = 0,   /* not held: the boot's update as always */
    FIRST_SETUP_HELD,       /* held this frame (the wrapper returns) */
    FIRST_SETUP_RELEASED    /* the setup ended this frame: the wrapper starts the intro
                               movie unless Skip Intro (then returns), else goes on */
};
int  first_setup_boot_frame(uint32_t rec);

/* ---- Berri's dance backdrop (recomp_manual.c hooks, game thread) ---------- */

/* Scene 3 of level 0x1D runs as the setup's backdrop now: its speech
 * (ad_mpeg_Start), the game's skip, the cutscene blur, Cutscenes in 4:3 and the
 * cutscene volume are left out while it is. Any thread. */
int  first_setup_backdrop_on(void);
/* cutscene_event_run 0x0005E240 (esi = slot, the record): 1 = leave it out
 * (the backdrop's subtitles and speech). */
int  first_setup_backdrop_drop(uint32_t slot, uint32_t rec);
/* The clock step 0x000501F0's entry (esi = slot): the loop. */
void first_setup_backdrop_clock(uint32_t slot);
/* Our camera: 0x00064B00's entry (early = 1) and the draw 0x002A3FD0's top (0). */
void first_setup_backdrop_view(int early);

/* Where Berri's spot lands across a picture of this shape (width / height), 0..1
 * of its width (0.61 at 4:3, 0.705 at 16:9, 0.78 at 21:9): the setup's pages
 * keep to the left of her (setup_pages.c setup_column). Any thread. */
float first_setup_berri_at(float picture_aspect);

/* To-do 351: the camera's mouse drags, from the overlay's window hook (window
 * thread). A left (kind 1) or right (2) press at back-buffer pixel x, y: 1 = it
 * is right of the setup's page with Berri's camera up, so the drag is the
 * camera's (the hook holds and hides the pointer, the page never sees the press).
 * cam_drag: kind 1 = the way moved since the press, 2 = this move's (back-buffer
 * pixels, y down); 0 = the camera is gone (end the drag). cam_end: let go. */
int  first_setup_cam_takes(float x, float y, int kind);
int  first_setup_cam_drag(int kind, float dx, float dy);
void first_setup_cam_end(int kind);

/* setup_backdrop.cpp (overlay thread, inside a page's builder): the black
 * vignette closing from the edges, closed 0 (none) .. 1 (all black). */
void setup_vignette_draw(float closed, unsigned w, unsigned h);

/* ---- The presets (overlay thread) ----------------------------------------- */

enum { FIRST_SETUP_UPDATED = 0, FIRST_SETUP_ORIGINAL = 1 };

/* Every key of the preset (docs/menus-1.0.0.md section 4) and the always-on
 * keys, saved and applied through options_set as F2 does; while the boot is
 * held the start-only ones (Pub Crawl, Skip Intro, Skip Walk In, Menu Layout,
 * Uncensored Audio) also take effect for the rest of this start. Frying Pan
 * and Milk Fix fall back to Both / off only when the asset cache lacks them
 * (a failed carve; they are carved before the game runs, main.c). 1 = all
 * saved. */
int  first_setup_apply(int preset);
/* Custom (setup_pages.c): only the always-on keys (Main Menu Speed, Sub Menu Speed,
 * Fast Load, Uncensored Audio, Uncensored Text), as first_setup_apply sets them.
 * 1 = all saved. */
int  first_setup_apply_always(void);
/* After a key was saved from the setup's pages (Custom's list): while the boot is
 * held, a start-only key (Pub Crawl, Skip Intro, Skip Walk In, Menu Layout,
 * Uncensored Audio) takes effect for the rest of this start too. */
void first_setup_live_key(const char *key, const char *value);

/* The keys of the later pages, as data: Custom (the presets' rows, from the
 * player's current values) and Gameplay Look (one list, from the current
 * values). `values`: the choices the page offers, space-separated, or NULL =
 * the option's own (settings.c). */
typedef struct {
    const char *key;
    const char *values;
} FirstSetupRow;
int  first_setup_custom_rows(const FirstSetupRow **rows);
int  first_setup_look_rows(const FirstSetupRow **rows);

/* ---- State and the console (any thread unless said) ----------------------- */

int  first_setup_holding(void);         /* the boot is held for the setup now */
int  first_setup_returning(void);       /* "Welcome back" */
/* The console's `setup` (--debug): open the setup now (on the menu or in a
 * level: no hold; the start-only keys then apply from the next start, as in
 * F2). 0 = another menu is up or the setup is already up. */
int  first_setup_open_now(void);
/* The console's `setup again`: first_setup = again (runs at the next start,
 * as the launcher's Set Up Wizard box). Overlay thread. 1 = saved. */
int  first_setup_again(void);
/* One line for the console's `setup state`. */
const char *first_setup_state(void);

#ifdef __cplusplus
}
#endif

#endif /* FIRST_SETUP_H */
