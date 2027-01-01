/* The multiplayer HUD in a colour of the player's own instead of its blue (to-do 545; hud_colour.c, the screen that picks
 * it hud_colour_menu.cpp). The user 2026-12-28. */
#ifndef HUD_COLOUR_H
#define HUD_COLOUR_H

#ifdef __cplusplus
extern "C" {
#endif

#define HUD_COLOUR_KEY     "mp_hud_colour"      /* settings.ini [display]: six hex digits, red green blue */
#define HUD_COLOUR_DEFAULT "66ccff"             /* the one blue every HUD picture of the game is painted in */

int  hud_colour_parse(const char *hex, float rgb[3]);   /* 0 = not six hex digits (rgb = the default) */
void hud_colour_text(const float rgb[3], char out[8]);
/* The colour in force (any thread): 1 = not the game's own blue, so there is something to change. */
int  hud_colour_now(float rgb[3]);
/* The picker's, told every frame its screen is up: in force at once, not saved. NULL = the saved one again. */
void hud_colour_live(const float *rgb);
/* One colour (0..1) as the HUD would show it in `to`: the toolkit's NV_HOST_FX_TINT shader (s_hlsl_tint), for the preview. */
void hud_colour_map(const float in[3], const float to[3], float out[3]);

/* hud_colour_menu.cpp, overlay thread: the screen inside another page of ours (start, then page each frame until it
 * returns 0), or as a page of its own; `over` = in place of the menu of ours that is up (F2). */
void hud_colour_menu_start(void);
int  hud_colour_menu_page(void);
int  hud_colour_menu_open(int over, const char *from);
/* A splotch of the colour, middle (x, y) and half size r in pixels, on an ImDrawList. */
void hud_colour_splotch(void *draw_list, float x, float y, float r, const float rgb[3], float alpha);

#ifdef __cplusplus
}
#endif

#endif
