/**
 * settings.ini: the player's settings, in the save folder (SPEC 5, 10.1).
 *
 * A plain INI file the player edits in Notepad or with the F2 overlay
 * (overlay.cpp), which writes the whole file back. Each option maps onto a
 * switch the runtime already reads with getenv, so loading the file is just
 * setting those variables before anything reads them -- no toolkit change,
 * and every existing run command keeps working. Which value wins, lowest
 * first:
 *
 *   built-in default < settings.ini < environment variable < command line
 *
 * A variable already set (run.ps1 -Env, or by hand) is left alone and the
 * file's value is logged as ignored. An option at the runtime's own unset
 * behaviour (Option.unset) sets nothing: render_resolution = 640x480 leaves
 * RECOMP_RENDER_RES unset, which is not the same as setting it to 640x480
 * (that makes the process DPI aware and the window open at a new size).
 * Defaults are not always that: a new file says render_resolution = auto.
 *
 * A missing file is written with every option at its default and a comment
 * each, so the file documents itself. Unknown sections, keys and values are
 * one [SETTINGS] warning each in the log, never fatal. Loading never
 * rewrites an existing file; the overlay's first change does, which also
 * brings in options added since (and drops lines it does not know).
 *
 * Only player-facing options belong here. The bring-up switches the game
 * needs (RECOMP_EXT_VMA and the rest) are built-in defaults in main.c, and
 * the debug switches stay environment-only.
 */

#define COBJMACROS
#include <windows.h>
#ifdef _WIN32
#include <dxgi1_6.h>     /* IDXGIFactory6: the weak-PC check's fast chip */
#else
#include <sched.h>       /* sched_getaffinity: the weak-PC check's threads */
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include "settings.h"
#include "legacy_cp.h"   /* paths saved in the PC's own code page (to-do 262) */
#include "controls.h"
#include "chords.h"
#include "ui_text.h"     /* N_(): the preset names (to-do 229) */
#include "net_rules.h"   /* to-do 405: --debug in an online game */

typedef enum { OPT_BOOL, OPT_CHOICE, OPT_RES, OPT_PATH, OPT_RECT, OPT_NUM,
               OPT_KEY, OPT_WIN } OptKind;

typedef struct {
    const char *section;
    const char *key;
    OptKind     kind;
    const char *def;       /* value written to a new file */
    const char *unset;     /* what the runtime does with the switch unset:
                            * at this value nothing is set */
    const char *env;       /* runtime switch it maps to; NULL = read by main.c
                            * or the overlay */
    const char *choices;   /* OPT_CHOICE: space-separated allowed values */
    const char *comment;   /* written above the line in the file; NULL =
                            * none, the line follows the one before */
    float       min, max;  /* OPT_NUM: the range taken */
} Option;

/* The picture's shape follows the render resolution (a wide size is
 * widescreen), so there is no separate widescreen option any more; old
 * files' "widescreen" lines are ignored. RECOMP_WIDESCREEN stays as a debug
 * switch (16:9 at 640x480). */
static const Option s_options[] = {
    /* The release defaults the user chose (2026-10-30): full screen,
     * auto resolution, scale 100, fsr, original texture filtering, 60 fps,
     * smaa, sharpen 100. */
    /* Was fullscreen (0/1) until 2026-11-03; an old file's fullscreen = 0
     * is read as windowed (settings_load). User 2026-11-03: full screen
     * at the monitor's own resolution and refresh rate. */
    { "display", "display_mode", OPT_CHOICE, "borderless", "windowed",
      "RECOMP_DISPLAY_MODE", "windowed borderless fullscreen",
      N_("How the game is shown: windowed (a window), borderless (default; a\n"
      "window without a frame covering the monitor: instant Alt+Tab) or\n"
      "fullscreen (exclusive full screen: the game takes the monitor at its\n"
      "own resolution and refresh rate; Alt+Tab takes a moment). F11 or\n"
      "Alt+Enter switches between it and a window in the game. Applies at\n"
      "once.") },
    { "display", "render_resolution", OPT_RES, "auto", "640x480",
      "RECOMP_RENDER_RES", NULL,
      N_("Size the game is drawn at; the picture takes its shape, so a wide\n"
      "size is widescreen (HUD, menus and movies are then stretched).\n"
      "auto (default) = your main monitor's shape and size, but at most\n"
      "1440 pixels tall (4K would drop below 30 fps); auto-4:3 = the same\n"
      "height at 4:3, the original shape; native = exactly your monitor's\n"
      "size; 640x480 = the original Xbox size; or any WxH such as 1920x1080.") },
    { "display", "render_scale", OPT_CHOICE, "100", "100",
      "RECOMP_RENDER_SCALE",
      "50 67 75 100 125 150 200 250 300 400 500 600 700 800 900 1000",
      N_("Draw the game bigger or smaller than the render resolution, in\n"
      "percent (F2 shows it as a multiple: 200 = 2x): 100 = the same\n"
      "(default), up to 400 (500-1000 are debug choices). Above 100 the game\n"
      "is drawn bigger and shrunk to fit (supersampling): smoother edges and\n"
      "finer detail, but slower. Below 100 it is drawn smaller and stretched\n"
      "by the upscaler: faster, but softer. Sizes too big for the graphics\n"
      "card's memory (or above 10240x7680) are capped.") },
    /* To-do 220 (#22; user 2026-11-16: off by default, render_scale the
     * highest, 50 the lowest). Read by the overlay. */
    { "display", "auto_resolution", OPT_BOOL, "0", "0", "RECOMP_AUTO_RES",
      NULL,
      "Automatic resolution: 1 = the render scale lowers itself when the\n"
      "graphics card can't keep up with the frame rate, down to 50, and\n"
      "rises again when it can, never above render_scale; 0 = off\n"
      "(default). Helps only when the graphics card is what slows the game\n"
      "(F1 pressed three times shows what does). Applies at once." },
    { "display", "upscaler", OPT_CHOICE, "fsr", "bilinear",
      "RECOMP_UPSCALER", "bilinear fsr",
      N_("How a render scale below 100 is stretched to fit: bilinear\n"
      "(plain, soft) or fsr (default; AMD FidelityFX Super Resolution 1:\n"
      "keeps edges sharp; the sharpen setting then sets FSR's own\n"
      "sharpening).") },
    /* Default aniso8 since 0.3.1 (user 2026-11-11: the High preset's). */
    { "display", "texture_filter", OPT_CHOICE, "aniso8", "original",
      "RECOMP_TEX_FILTER", "off original aniso2 aniso4 aniso8 aniso16",
      N_("How textures far away or at an angle are drawn: original (smaller\n"
      "copies of each texture far away, as on the Xbox: steady, slightly\n"
      "soft in the distance), off (always the full-size texture: sharpest,\n"
      "but shimmers when moving), aniso2/aniso4/aniso8/aniso16 (original\n"
      "plus anisotropic filtering: also sharp at a low angle; aniso8 is\n"
      "the default).") },
    /* To-do 219 (#22; user 2026-11-16): replaces grass_full_detail (the
     * Pop-in Fix, 0.1.x-0.3.3); an old file's 0 is read as original, 1 as
     * extended (settings_load). */
    { "display", "character_foliage_detail", OPT_CHOICE, "extended", "extended",
      "RECOMP_CHARACTER_FOLIAGE_DETAIL", "low original extended",
      "How far away characters, grass and fur keep their detail:\n"
      "extended (default; the Pop-in Fix: grass keeps waving and never thins\n"
      "out, nobody pops in or out with distance, fur stays on, and far\n"
      "characters keep their full model twice as far), original (as on the\n"
      "Xbox: grass still and thinned out a few steps away, gone further off;\n"
      "characters hidden past their distance limit; fur fading out with\n"
      "distance) or low (faster on a weak PC: characters hide, fur and grass\n"
      "thin out and far characters switch to a simpler model sooner than on\n"
      "the Xbox, so far enemies are harder to see; in multiplayer far players\n"
      "also animate less often). Applies at once." },
    { "display", "popin_grass", OPT_BOOL, "1", "1", "RECOMP_POPIN_GRASS",
      NULL,
      "The Pop-in Fix's parts, each 1 = fixed, 0 = as the original; they\n"
      "apply only while character_foliage_detail = extended. popin_grass:\n"
      "grass and flowers (far grass also gets the level's haze, like the\n"
      "ground under it), popin_characters: characters, popin_fur: fur (all three on\n"
      "by default), popin_particles: ambient particles (falling leaves,\n"
      "dust) all round instead of only near the camera (experimental, off\n"
      "by default)." },
    { "display", "popin_characters", OPT_BOOL, "1", "1",
      "RECOMP_POPIN_CHARACTERS", NULL, NULL },
    { "display", "popin_fur", OPT_BOOL, "1", "1", "RECOMP_POPIN_FUR", NULL,
      NULL },
    { "display", "popin_particles", OPT_BOOL, "0", "0",
      "RECOMP_POPIN_PARTICLES", NULL, NULL },
    { "display", "particle_density", OPT_NUM, "15", "15",
      "RECOMP_PARTICLE_DENSITY", NULL,
      N_("How many ambient particles popin_particles adds beyond the game's\n"
      "own box round the camera, 0 to 100 percent (default 15; fewer the\n"
      "further away; 0 = only the game's own)."), 0.0f, 100.0f },
    /* To-do 65 (multiplayer): far players posed every frame. */
    { "display", "mp_full_anim", OPT_BOOL, "1", "1", "RECOMP_MP_FULL_ANIM", NULL,
      N_("Multiplayer: players far away move as smoothly as near ones (the\n"
      "Xbox posed far players only every 2nd to 8th frame). 1 = on (default),\n"
      "0 = as on the Xbox. Wins over Low character & foliage detail.") },
    /* To-do 314 (multiplayer; the user 2026-12-06: on by default, beside Distant players). */
    { "display", "mp_detail", OPT_BOOL, "1", "1", "RECOMP_MP_DETAIL", NULL,
      N_("Multiplayer: players near you are drawn with the finer, furred models\n"
      "of the class select. 1 = on (default), 0 = the match models. Turned on\n"
      "during a match, it starts with the next match.") },
    { "display", "fps_counter", OPT_CHOICE, "0", "0", NULL, "0 1 2 3",
      "Frame rate in the top left corner: 0 = off (default), 1 = frames\n"
      "per second, 2 = also how long a frame takes (average and longest),\n"
      "3 = also what limits the frame rate (each frame's time on the game\n"
      "logic, the graphics translation and the graphics card, and which one\n"
      "the frame waits for). F1 steps through them in the game." },
    /* 144, 165 and 240 for everyone since to-do 497 (1.2.0, approved 2026-12-21; the turn's whole steps carried,
     * recomp_manual.c sub_002DF610); uncapped is taken for testing, F2 lists it with --debug (to-do 101). */
    /* "highest" (to-do 435, approved 2026-12-12): the highest of 30-240 the
     * monitor the window is on can show (recomp_manual.c highest_rate). */
    { "display", "frame_rate", OPT_CHOICE, "60", "30", "RECOMP_FRAME_RATE",
      "30 60 90 120 144 165 240 highest uncapped",
      N_("Frames per second the game runs at: 30 (the original), 60 (default;\n"
      "smoother), 90, 120, 144, 165 or 240 (for fast monitors; best when the PC\n"
      "holds the rate steadily: some animations step unevenly when it dips),\n"
      "highest (the most of these the monitor the game is on can show, also\n"
      "after a move to another monitor). With VSync on no rate goes above the\n"
      "monitor's refresh, with vrr 3 under it. The game keeps its speed at\n"
      "every rate. Applies at once. Uncapped is for testing (the F2 menu shows\n"
      "it with --debug; some things still run too fast there).") },
    /* Was dip_fix (default 0) for a day; renamed so files that F2 had
     * already written with dip_fix = 0 get the new default. */
    { "display", "slowdown_fix", OPT_BOOL, "1", "1", "RECOMP_DIP_FIX", NULL,
      "At 30 fps, keep the game at its normal speed when the frame rate\n"
      "dips: 1 = on (default), 0 = off (the original, which runs fast in\n"
      "a dip). 60 fps always does this." },
    /* User 2026-11-04 (to-do 76): named by the user, on by default; the
     * zoom joined it 2026-11-06 (to-do 102). */
    { "display", "main_menu_speed", OPT_BOOL, "1", "1", "RECOMP_MENU_SPEED",
      NULL,
      "Above 60 fps, the main menu turns from board to board (left / right)\n"
      "and zooms into / out of a board at its original speed: 1 = on\n"
      "(default), 0 = off (faster the higher the frame rate, twice as fast\n"
      "at 120). Applies at once." },
    /* To-do 102 (user 2026-11-06): on by default, its own option. */
    { "display", "submenu_speed", OPT_BOOL, "1", "1", "RECOMP_SUBMENU_SPEED",
      NULL,
      "Above 60 fps, the menus behind the boards (game select, chapter\n"
      "list) fade at their original speed: the chapter name when you change\n"
      "chapter and the fades between screens. 1 = on (default), 0 = off\n"
      "(faster the higher the frame rate, twice as fast at 120). Applies at\n"
      "once." },
    /* To-do 78 (2026-11-04): on by default; F2 only with --debug (user). */
    { "display", "physics_30hz", OPT_BOOL, "1", "1", "RECOMP_PHYS30", NULL,
      "Above 30 fps, tails, ragdolls and cloth move at their original\n"
      "speed: 1 = on (default), 0 = off (they move faster the higher the\n"
      "frame rate, 4x as fast at 120). Applies at once." },
    /* User 2026-11-03: three modes, on by default (SPEC 10.1 item 3).
     * Always set: unset is the toolkit's old present (no wait, no tearing). */
    { "display", "vsync", OPT_CHOICE, "on", "", "RECOMP_VSYNC", "on off vrr",
      N_("VSync: on (default; no tearing, every frame waits for the monitor's\n"
      "refresh, and on a 60, 120, 180 or 240 Hz monitor the game's clock\n"
      "follows it, so no frame is shown twice or skipped), off (each frame\n"
      "shows the moment it is ready: the lowest delay, but the picture can\n"
      "tear) or vrr (G-Sync / FreeSync: for a monitor with it turned on, in\n"
      "full screen; the monitor waits for the game's frames). Applies at\n"
      "once.") },
    /* To-dos 41, 227 (user 2026-11-15): on by default, under Fixes. */
    { "display", "unlocked_camera", OPT_BOOL, "1", "1", "RECOMP_UNLOCKED_CAMERA",
      NULL,
      "Single player: the camera tilts from straight down on Conker to\n"
      "looking up from low down, zooms smoothly (mouse wheel, or D-pad up\n"
      "held with the right stick's up / down), and the zoom button (right\n"
      "stick click / V) puts it back behind Conker at the game's distance:\n"
      "1 = on (default), 0 = off (the original: the zoom button switches\n"
      "between the near and the far camera). Applies at once." },
    /* To-do 228 (user 2026-11-15): under Fixes > Camera, 40-75, 50 = the
     * original; weapon zooms keep their strength (recomp_manual.c). */
    { "display", "field_of_view", OPT_NUM, "50", "50", "RECOMP_FOV", NULL,
      N_("Field of view: how much of the world the camera shows, in degrees\n"
      "from the top of the picture to the bottom, 40 to 75: 50 = the\n"
      "original (default), higher = wider. Weapon views and their zoom\n"
      "widen with it and keep their zoom; story cutscenes keep their own\n"
      "view. Applies at once."), 40.0f, 75.0f },
    /* To-do 26 (2026-11-07). */
    { "display", "loading_screen", OPT_BOOL, "1", "1", "RECOMP_LOADSCREEN",
      NULL,
      "The game's loading screen while a level loads: 1 = on (default),\n"
      "0 = off (black, then the level fades in). From the next load." },
    /* To-do 545 (user 2026-12-28; hud_colour.c). */
    { "display", "mp_hud_colour", OPT_PATH, "66ccff", "66ccff", "RECOMP_MP_HUD_COLOUR", NULL,
      N_("The multiplayer HUD's colour: six hex digits, red green blue\n"
      "(66ccff = the game's own blue, the default).") },
    /* To-do 242 (recomp_manual.c "Kill list and name tag size"). */
    { "display", "mp_killfeed_scale", OPT_CHOICE, "100", "100",
      "RECOMP_MP_KILLFEED_SCALE", "0 50 75 100 125 150",
      N_("Multiplayer kill list size in percent: 0 = off, 50 to 150 (100 = the\n"
      "game's size, the default).") },
    { "display", "mp_tag_scale", OPT_CHOICE, "100", "100", "RECOMP_MP_TAG_SCALE",
      "0 50 75 100 125 150",
      N_("Size of the names and icons over other players in multiplayer, in\n"
      "percent: 0 = off (the energy bars stay), 50 to 150 (100 = the game's\n"
      "size, the default).") },
    /* To-do 480 (the user 2026-12-20: "the multiplayer hud has it's own, separate "Hide HUD" and "Hide Crosshair"
     * toggles, both off by default"). */
    { "display", "mp_hide_hud", OPT_BOOL, "0", "0", "RECOMP_MP_HIDE_HUD", NULL,
      N_("Multiplayer: the HUD hidden in a match (timer, scores, health, weapon,\n"
      "radar, kill list, the names over players): 1 = hidden, 0 = shown\n"
      "(default). The crosshair has its own. Applies at once.") },
    /* To-do 465 (the user 2026-12-25): on by default. */
    { "display", "score_line", OPT_BOOL, "1", "1", NULL, NULL,
      N_("Free for All and Gun Game: your place and kills (or weapon) in a small\n"
      "line at the bottom right, and a word when you take or lose the lead:\n"
      "1 = shown (default), 0 = not. Applies at once.") },
    { "display", "mp_hide_crosshair", OPT_BOOL, "0", "0", "RECOMP_MP_HIDE_CROSSHAIR", NULL,
      N_("Multiplayer: the crosshair hidden in a match (a scope keeps its view):\n"
      "1 = hidden, 0 = shown (default). Applies at once.") },
    /* To-do 406 (the user 2026-12-08: "toggleable by players, on by default"). */
    { "display", "mp_name_filter", OPT_BOOL, "1", "1", "RECOMP_NAME_FILTER", NULL,
      N_("Multiplayer: other players' names with a slur or hateful words in\n"
      "them show those letters as * (the lobby, scoreboards, kill list and\n"
      "name tags; swearing is left alone). 1 = on (default), 0 = off.") },
    /* To-do 536 (the user 2026-12-25: "a toggle for players to tick somewhere that allows them to opt in/out of getting
     * host transferred to them"): off by default. */
    { "display", "host_takeover", OPT_BOOL, "0", "0", "RECOMP_HOST_TAKEOVER", NULL,
      N_("Public games: if the host leaves, this PC may take the match over, so it\n"
      "goes on for everyone. It shares your internet address with the other\n"
      "players, as hosting does. 1 = on, 0 = off (default).") },
    /* To-do 486 (Claude 2026-12-21, approved: "I basically want everything you listed"). */
    /* To-do 492 (approved 2026-12-21). */
    { "display", "save_icon", OPT_BOOL, "1", "1", "RECOMP_SAVE_ICON", NULL,
      N_("A small turning ring in the bottom right corner for a moment while\n"
      "the game writes your story save: 1 = on (default), 0 = off.") },
    /* To-do 490 (approved 2026-12-21): off by default (test games run without the focus). */
    { "display", "pause_on_focus_loss", OPT_BOOL, "0", "0", "RECOMP_FOCUS_PAUSE", NULL,
      N_("Single player: the game pauses as with P while another window is in\n"
      "front, and goes on when you come back. Not in multiplayer, nor with\n"
      "Control when out of focus on. 1 = on, 0 = off (default).") },
    { "display", "streamer_mode", OPT_BOOL, "0", "0", "RECOMP_STREAMER_MODE", NULL,
      N_("Streamer mode: room codes (they hold the host's address) and server\n"
      "passwords shown as stars on screen: the lobby, the Join page, the\n"
      "keypad, the pause menu and the password keyboards. Copy and Paste\n"
      "still take the real code. 1 = on, 0 = off (default).") },
    /* The user 2026-12-22: "add "Hide Server Name" as an optional toggle". */
    { "display", "streamer_hide_name", OPT_BOOL, "0", "0", "RECOMP_STREAMER_HIDE_NAME", NULL,
      N_("With streamer mode on: the name of your server, and of the one you\n"
      "join, shown as stars too. 1 = on, 0 = off (default).") },
    /* To-do 118 (2026-11-07; off by default until 0.3.4, user 2026-11-18:
     * on by default, no longer "experimental"; to-do 265). A file from
     * before 0.3.4 has it switched on once (settings_load). */
    { "display", "fast_loads", OPT_BOOL, "1", "0", "RECOMP_FAST_LOADS",
      NULL,
      "Loads don't wait for the old music to fade out: 1 = on (default;\n"
      "the music stops at once when a load starts, a load from the main\n"
      "menu takes about half a second), 0 = off (the original: the music\n"
      "fades out first, 3 seconds or more). From the next load." },
    /* To-dos 150-152 (user 2026-11-09). */
    { "display", "idle_demo", OPT_BOOL, "1", "1", "RECOMP_IDLE_DEMO", NULL,
      "The demo movie that starts after about 2 minutes on the main menu\n"
      "without a press: 1 = on as the original (default), 0 = it never\n"
      "starts. Applies at once." },
    { "display", "skip_intro", OPT_BOOL, "0", "0", "RECOMP_SKIP_INTRO", NULL,
      "Start at the main menu, without the logo and the intro movie:\n"
      "1 = on, 0 = off (default; the original). From the next start." },
    /* To-do 186 (user 2026-11-09). */
    { "display", "skip_walk_in", OPT_BOOL, "1", "1", "RECOMP_SKIP_WALK_IN", NULL,
      "With skip_intro: no walk into the bar either, straight to the menu as\n"
      "when the movie is skipped: 1 = on (default), 0 = the walk-in plays.\n"
      "From the next start." },
    { "display", "hide_hud", OPT_BOOL, "0", "0", "RECOMP_HIDE_HUD", NULL,
      "The HUD (energy, lives, money, counters and the weapon sight) hidden\n"
      "while playing: 1 = hidden, 0 = shown (default). Applies at once." },

    /* To-do 493 (the user 2026-12-22, from pictures: "an optional toggle, off by default"). */
    { "display", "air_meter", OPT_BOOL, "0", "0", "RECOMP_AIR_METER", NULL,
      N_("A bar beside Conker's head under water that empties from the top as\n"
      "his air runs out: 1 = on, 0 = off (default). Applies at once.") },
    /* To-do 183 (user 2026-11-10). */
    { "display", "hide_bubbles", OPT_BOOL, "0", "0", "RECOMP_HIDE_BUBBLES", NULL,
      "Speech bubbles hidden while playing (cutscenes and play): 1 = hidden,\n"
      "0 = shown (default). Photo mode's HUD key hides them anyway. Applies\n"
      "at once." },
    /* To-do 53 (user 2026-11-17: on when the picture is wider than 4:3). */
    { "display", "wide_bubbles", OPT_CHOICE, "auto", "auto", "RECOMP_WIDE_BUBBLES",
      "auto on off",
      "Speech bubbles up to 27 letters wide and 6 lines tall, so a long line\n"
      "shows at once instead of scrolling: auto (default) = while the picture\n"
      "is wider than 4:3, on, or off (the original: 20 letters, 4 lines).\n"
      "From the next bubble." },
    /* To-do 237 (user 2026-11-27: 4:3 and 100 % by default; bubbles and the
     * pause screen on rows of their own). User 2026-11-28: the F2 names are
     * Correct (4:3) / Stretched, and Widescreen (stretched) / 4:3 for the
     * pause screen, the default on top; bubbles 4:3 by default too. */
    { "display", "hud_shape", OPT_CHOICE, "4:3", "4:3", "RECOMP_HUD_SHAPE",
      "4:3 stretched",
      "The HUD and on-screen texts on a picture wider than 4:3: 4:3 (default,\n"
      "\"Correct\" in F2: each piece in its original shape, at its side of the\n"
      "screen: see hud_area) or stretched (stretched to the picture's width).\n"
      "Applies at once." },
    { "display", "hud_area", OPT_NUM, "100", "100", "RECOMP_HUD_AREA", NULL,
      N_("With hud_shape = 4:3: where the pieces at the sides of the HUD go,\n"
      "0 to 100 percent: 100 (default) = at the screen's edges, 0 = inside\n"
      "the 4:3 area in the middle, as on a 4:3 screen. Applies at once."),
      0.0f, 100.0f },
    { "display", "bubble_shape", OPT_CHOICE, "4:3", "4:3", "RECOMP_BUBBLE_SHAPE",
      "4:3 stretched",
      "Speech bubbles on a picture wider than 4:3: 4:3 (default, \"Correct\" in\n"
      "F2: their original shape) or stretched (to the picture's width).\n"
      "Applies at once." },
    { "display", "pause_screen", OPT_CHOICE, "stretched", "stretched", "RECOMP_PAUSE_SCREEN",
      "stretched 4:3",
      "The pause screen on a picture wider than 4:3: stretched (default,\n"
      "\"Widescreen\" in F2: its frame fills the screen, and with hud_shape =\n"
      "4:3 its pictures and words keep their own shape) or 4:3 (its original\n"
      "shape, black bars at the sides). Applies at once." },
    /* To-do 53 step 5 (user 2026-11-27: with a switch, on by default). */
    { "display", "sharp_gui", OPT_BOOL, "1", "1", "RECOMP_SHARP_GUI", NULL,
      "The game's letters and button pictures made sharper on this PC from\n"
      "your own game files (the launcher's \"Preparing game assets\"): 1 = on\n"
      "(default), 0 = the original. Texture packs you turn on still win.\n"
      "Applies at once." },
    /* To-do 154 (user 2026-11-09). */
    { "display", "speedrun_timer", OPT_BOOL, "0", "0", NULL, NULL,
      "A speedrun timer in the top right corner: game time without loads from\n"
      "a new game, the total and the current chapter's part: 1 = on,\n"
      "0 = off (default). Applies at once." },
    { "display", "speedrun_cutscenes", OPT_BOOL, "1", "1", NULL, NULL,
      "With the speedrun timer: 1 = cutscenes count (default), 0 = the\n"
      "timer stops while a cutscene plays. Applies at once." },
    /* To-do 506 (approved 2026-12-21): the speedrun timer drives LiveSplit through its pipe; off by default. */
    { "display", "livesplit", OPT_BOOL, "0", "0", "RECOMP_LIVESPLIT", NULL,
      N_("Speedrun Timer: LiveSplit (the splits program) follows the timer through\n"
      "its pipe: start and reset with a new game, the game time without loads,\n"
      "a split at each chapter part. Windows only. 1 = on, 0 = off (default).") },
    /* To-do 182 (user 2026-11-09): dragged with the mouse while F2 is open. */
    { "display", "speedrun_window", OPT_RECT, "", "", NULL, NULL,
      "Where the speedrun timer sits (left,top,width,height as parts of the\n"
      "picture; empty = the top right corner). Drag it while F2 is open." },
    { "display", "input_display_window", OPT_RECT, "", "", NULL, NULL,
      "Where the input display sits, like speedrun_window (empty = the\n"
      "bottom left corner). Drag it while F2 is open." },
    /* To-do 153 (user 2026-11-09). */
    { "display", "input_display", OPT_BOOL, "0", "0", NULL, NULL,
      "Slot 1's controller drawn in the bottom left corner (buttons,\n"
      "sticks, triggers; keys bound to it show as the buttons they press):\n"
      "1 = on, 0 = off (default). Applies at once." },
    /* To-do 270 (user 2026-11-20): touchscreens, the Steam Deck's. */
    { "display", "touch_cursor", OPT_BOOL, "0", "0", NULL, NULL,
      "The mouse pointer on the game's own menus (main menu, pause screen)\n"
      "after a touchscreen tap: 0 = hidden (default; a mouse or a trackpad\n"
      "still shows it), 1 = shown. This port's own menus always show it.\n"
      "Applies at once." },
    /* To-do 29 (2026-11-07): the game window's own size and place, kept
     * by the overlay when it is moved or resized (not full screen's). */
    { "display", "window_rect", OPT_WIN, "", "", "RECOMP_WINDOW_RECT", NULL,
      "Where the game window was left and its size, for the next start\n"
      "(left,top,width,height in pixels, and \",max\" when maximized; empty =\n"
      "the default). The game saves it when you move or resize the window;\n"
      "full screen keeps it for when you leave full screen." },
    /* To-do 16 (user 2026-11-04): both on by default. */
    { "cutscenes", "skippable_cutscenes", OPT_BOOL, "1", "1",
      "RECOMP_CUTSCENE_SKIP", NULL,
      "Every story cutscene can be skipped, also the ones the game does not\n"
      "let you skip (not seen yet on this save, or never): 1 = on (default),\n"
      "0 = off (the original). Scenes the game lets you skip still skip on a\n"
      "press of the skip button (left trigger; Space, E or Mouse 1). A\n"
      "scene made of parts skips one part at a time. Applies at once." },
    { "cutscenes", "hold_to_skip", OPT_BOOL, "1", "1", "RECOMP_SKIP_HOLD",
      NULL,
      "With skippable_cutscenes on: the scenes the game does not let you\n"
      "skip need the skip button held for 3 seconds (a ring fills in the\n"
      "corner): 1 = on (default), 0 = off (a press skips them too). Applies\n"
      "at once." },
    /* User 2026-11-04: the plain ring; the tail look a --debug choice. */
    { "cutscenes", "skip_ring_tail", OPT_BOOL, "0", "0", NULL, NULL,
      "Debug (--debug only): the hold-to-skip ring drawn as Conker's tail,\n"
      "curled up with fur: 1 = on, 0 = off (default; the plain ring)." },
    { "picture", "gamma", OPT_NUM, "1", "1", "RECOMP_GAMMA", NULL,
      N_("Picture brightness curve, 0.5 to 1.5: 1 = original (default); higher\n"
      "lifts the dark and middle tones, lower darkens them."), 0.5f, 1.5f },
    { "picture", "contrast", OPT_NUM, "1", "1", "RECOMP_CONTRAST", NULL,
      N_("Picture contrast, 0.5 to 1.5: 1 = original (default)."), 0.5f, 1.5f },
    { "picture", "saturation", OPT_NUM, "1", "1", "RECOMP_SATURATION", NULL,
      N_("Colour strength, 0 to 2: 1 = original (default), 0 = black and\n"
      "white, 2 = twice as colourful."), 0.0f, 2.0f },
    /* To-do 236 (0.7.0; user 2026-11-25: + = greyer). */
    { "picture", "black_level", OPT_NUM, "0", "0", "RECOMP_BLACK_LEVEL", NULL,
      N_("Black level in percent, -20 to +20: 0 = original (default); higher\n"
      "lifts the blacks towards grey (more detail in the shadows), lower\n"
      "makes them deeper (the darkest tones turn black)."), -20.0f, 20.0f },
    { "picture", "antialiasing", OPT_CHOICE, "smaa", "off", "RECOMP_AA",
      "off fxaa smaa",
      N_("Smoothing of jagged edges: off (the original), fxaa (NVIDIA FXAA:\n"
      "quick, slightly softens the whole picture) or smaa (default; SMAA:\n"
      "smooths edges more cleanly and keeps text and textures sharper).") },
    /* To-do 17 (2026-11-06): the shadow pictures drawn bigger
     * (src/shadows.c); 4x unset = the runtime's own default. */
    { "picture", "shadow_resolution", OPT_CHOICE, "4x", "4x",
      "RECOMP_SHADOW_RES", "original 2x 4x 8x 16x",
      N_("How sharp the characters' shadows are: original (the game's 128 x\n"
      "128 picture per shadow: soft and blocky), 2x, 4x (default), 8x or\n"
      "16x (the sharpest; more video memory and GPU time). Applies at\n"
      "once.") },
    /* To-do 105 (2026-11-06): softer edges at any size (src/shadows.c);
     * default 50 (user 2026-11-06), the runtime's own unset too. */
    { "picture", "shadow_softness", OPT_NUM, "50", "50",
      "RECOMP_SHADOW_SOFTNESS", NULL,
      N_("How soft the characters' shadow edges are, 0 to 100 percent: 0 =\n"
      "as sharp as shadow_resolution draws them, 50 = soft (default),\n"
      "100 = softest. The same softness at every size; no effect at\n"
      "original. Applies at once."), 0.0f, 100.0f },
    /* To-do 106 (2026-11-06): light maps as a B-spline (src/lightmaps.c). */
    { "picture", "smooth_world_shadows", OPT_BOOL, "1", "1",
      "RECOMP_SMOOTH_LIGHTMAPS", NULL,
      "The shadows baked into the levels (fences, plants, buildings under\n"
      "the lamps): 1 = read smoothly, rounded edges instead of blocky steps\n"
      "(default), 0 = as the original. Applies at once." },
    /* To-do 531 (user 2026-12-25: one value for the whole game; characters
     * standing in such a shadow change too). Not in the presets: a taste. */
    { "picture", "world_shadow_depth", OPT_NUM, "100", "100",
      "RECOMP_WORLD_SHADOW_DEPTH", NULL,
      N_("How dark the shadows baked into the levels are, 0 to 200 percent:\n"
      "100 = the original (default), lower = lighter, higher = darker.\n"
      "Lamp light and sunny ground stay as they are. Applies at once."),
      0.0f, 200.0f },
    /* To-do 52 (0.7.0; user 2026-11-25: on from High, off on the Low and
     * Medium presets; grass left out; the radius a slider; look B from the
     * before / after shots, then strength and radius 50 by default: 100 a
     * little too intense, kept on the sliders). */
    { "picture", "ambient_occlusion", OPT_BOOL, "1", "1", "RECOMP_AO", NULL,
      "Ambient occlusion: darkens creases and corners where light can't\n"
      "reach (under fences, between rocks, at the foot of walls): 1 = on\n"
      "(default), 0 = off (the original). Characters, grass and water are\n"
      "not darkened. Costs some GPU time. Applies at once." },
    { "picture", "ao_strength", OPT_NUM, "50", "50", "RECOMP_AO_STRENGTH",
      NULL,
      N_("How dark ambient_occlusion makes creases and corners, 0 to 100\n"
      "percent (default 50)."), 0.0f, 100.0f },
    { "picture", "ao_radius", OPT_NUM, "50", "50", "RECOMP_AO_RADIUS", NULL,
      N_("How far round a corner ambient_occlusion reaches, 10 to 100 world\n"
      "units (default 50; Conker is about 90 tall)."), 10.0f, 100.0f },
    /* To-do 51 (0.7.0; user 2026-11-25: on by default, off only on the Low
     * preset; every lit program, props too; the blob shadows' softness
     * fixed, no slider). RECOMP_PERPIXEL=2 (even frames only) stays a test
     * value of the switch. */
    { "picture", "per_pixel_lighting", OPT_BOOL, "1", "1", "RECOMP_PERPIXEL",
      NULL,
      "Per-pixel character lighting: light and shadow on characters (and\n"
      "what they hold) worked out per pixel: no light edges crawling along\n"
      "tails and arms, soft edges on the shadows characters cast on each\n"
      "other. 1 = on (default), 0 = per corner (the original). Applies at\n"
      "once." },
    /* To-do 529 (user 2026-12-25: characters only, the scene's own light,
     * off until they have seen it; 2026-12-28: "we can make rim light's
     * default 30", off in the Low and Medium presets). */
    { "picture", "rim_light", OPT_NUM, "30", "0", "RECOMP_RIM_LIGHT", NULL,
      N_("Rim light: a thin line of light round a character when the light\n"
      "comes from behind, 0 to 100 percent: 30 = default, 0 = off (the\n"
      "original). Needs per_pixel_lighting. Applies at once."),
      0.0f, 100.0f },
    { "picture", "sharpen", OPT_NUM, "100", "0", "RECOMP_SHARPEN", NULL,
      N_("Sharpening (AMD FidelityFX CAS), 0 to 100 percent: 0 = off,\n"
      "100 = strongest (default)."), 0.0f, 100.0f },
    { "picture", "crt", OPT_CHOICE, "off", "off", "RECOMP_CRT",
      "off scanlines crt n64",
      N_("Old TV look: off (default), scanlines (dark lines between the\n"
      "game's 480 lines), crt (scanlines plus a slightly curved screen\n"
      "and a soft glow) or n64 (to-do 505: big pixels of the N64's 240\n"
      "lines in 15-bit colour, HUD included). Scanlines need a picture at\n"
      "least 960 pixels tall to show fully; they fade out below that.") },
    /* To-do 494 (approved 2026-12-21): the toolkit's picture stage (postfx_d3d11.c). */
    { "picture", "colour_blind", OPT_CHOICE, "off", "off", "RECOMP_COLOUR_BLIND",
      "off protanopia deuteranopia tritanopia",
      N_("Colour-blind filter: off (default), protanopia (red-blind),\n"
      "deuteranopia (green-blind) or tritanopia (blue-blind): the game's\n"
      "colours shifted so the pairs that eye mixes up tell apart. Our menus\n"
      "keep their colours. Applies at once.") },
    /* The user 2026-12-22: "add the strength slider". */
    { "picture", "colour_blind_strength", OPT_NUM, "100", "100", "RECOMP_COLOUR_BLIND_STRENGTH", NULL,
      N_("How far the colour-blind filter shifts the colours, 0 to 100\n"
      "percent (default 100)."), 0.0f, 100.0f },
    { "picture", "crt_strength", OPT_NUM, "50", "50", "RECOMP_CRT_STRENGTH",
      NULL,
      N_("How strong the crt setting is, 0 to 100 percent (default 50)."),
      0.0f, 100.0f },
    /* To-do 496 (approved 2026-12-21). */
    { "picture", "screen_shake", OPT_NUM, "100", "100", "RECOMP_SCREEN_SHAKE", NULL,
      N_("How much the camera shakes for explosions, hits, stomps and the\n"
      "like, 0 to 100 percent: 100 = original (default), 0 = still."), 0.0f, 100.0f },
    /* To-do 516 (approved 2026-12-21): the filter chain's last stage (postfx_d3d11.c). */
    { "picture", "film_grain", OPT_NUM, "0", "0", "RECOMP_FILM_GRAIN", NULL,
      N_("Film grain over the picture, 0 to 100 percent: 0 = none (default).\n"
      "The HUD gets it too, our own menus don't."), 0.0f, 100.0f },
    { "picture", "colour_fringing", OPT_NUM, "0", "0", "RECOMP_COLOUR_FRINGING", NULL,
      N_("Red and blue edges towards the corners, as through an old lens, 0\n"
      "to 100 percent: 0 = none (default)."), 0.0f, 100.0f },
    { "picture", "glow", OPT_NUM, "100", "100", "RECOMP_GLOW", NULL,
      N_("The game's own glow (halos round lamps, glowing text, the soft\n"
      "haze in some levels), 0 to 100 percent: 100 = original (default),\n"
      "0 = off."), 0.0f, 100.0f },
    /* To-do 239 (0.7.0): HDR10 output, in F2 Display (user 2026-11-17); the
     * defaults confirmed by the user at their monitor 2026-11-27. mask = the
     * debug view (--debug). */
    { "picture", "hdr", OPT_CHOICE, "off", "off", "RECOMP_HDR", "off on mask",
      N_("HDR output (HDR10): on = the brightest parts of the 3D picture (sun,\n"
      "lamps, gunfire, glints) shine brighter than white, while the HUD, text\n"
      "and menus stay at the paper white; off (default) = SDR as before. Works\n"
      "only where Windows HDR is on for the monitor (\"Use HDR\" in Windows'\n"
      "display settings); elsewhere the game stays SDR. Applies at once.") },
    { "picture", "hdr_paper_white", OPT_NUM, "0", "0", "RECOMP_HDR_PAPER_WHITE",
      NULL,
      N_("With HDR on: how bright white is (the HUD, text, menus and the\n"
      "picture's ordinary parts), 80 to 500 nits; 0 = the same as Windows'\n"
      "SDR content brightness for that monitor (default)."), 0.0f, 1000.0f },
    { "picture", "hdr_peak", OPT_NUM, "0", "0", "RECOMP_HDR_PEAK", NULL,
      N_("With HDR on: the most the highlights may reach, in nits; 0 = what\n"
      "the monitor says it can show (default)."), 0.0f, 10000.0f },
    { "picture", "hdr_stretch", OPT_NUM, "50", "50", "RECOMP_HDR_STRETCH", NULL,
      N_("With HDR on: how far the brightest parts of the 3D picture are\n"
      "pushed above white towards the peak, 0 to 100 percent: 0 = as in SDR,\n"
      "at the paper white; 50 = default."), 0.0f, 100.0f },
    { "picture", "fog", OPT_BOOL, "1", "1", "RECOMP_FOG", NULL,
      "The levels' distance fog (far scenery fading into the level's fog\n"
      "colour): 1 = on as the original (default), 0 = off (far scenery as\n"
      "clear as near; the level's far end may show)." },
    { "picture", "underwater_fog", OPT_BOOL, "1", "1", "RECOMP_UNDERWATER_FOG",
      NULL,
      "The murky water colour while the camera is under water (the game's\n"
      "fog under water): 1 = on as the original (default), 0 = off (clear\n"
      "water). Separate from fog, which is the fog above water." },
    /* To-do 55 (0.8.0, step 2; user 2026-11-14 / -16 / -28: one choice,
     * Original / Clear / Ultra Clear, ripples with step 4; Low original,
     * Medium clear with the copy at half size, High clear and Ultra ultra
     * at full size; the shore stays 0). */
    { "picture", "water", OPT_CHOICE, "clear", "original", "RECOMP_WATER",
      "original clear ultra",
      "How water looks: original (as on the Xbox), clear (default: you see\n"
      "the bed sharply where the water is shallow; deep water keeps its\n"
      "colour) or ultra (Ultra Clear: you see much deeper into the water).\n"
      "With clear and ultra, rivers, lakes and the sea get fine ripples that\n"
      "drift with the current (stronger with ultra). Applies at once." },
    { "picture", "water_detail", OPT_CHOICE, "full", "full",
      "RECOMP_WATER_DETAIL", "half full",
      "With clear water: the picture of the bed at full size (default) or\n"
      "half (softer, faster on a weak graphics card). Applies at once." },
    /* To-do 55 step 4 (user 2026-11-28: its own switch, Low / Medium off,
     * High / Ultra on). */
    { "picture", "water_ripples", OPT_BOOL, "1", "0", "RECOMP_WATER_RIPPLES",
      NULL,
      "With clear water: rings spread on the water round Conker and other\n"
      "characters as they swim, wade or jump in, and where drops land:\n"
      "1 = on (default), 0 = off. Applies at once." },
    /* To-do 525 (user 2026-12-25: our own pattern, indoor pools half as
     * strong, on in High and Ultra). */
    { "picture", "water_light", OPT_NUM, "40", "0", "RECOMP_WATER_LIGHT", NULL,
      N_("With clear water: light ripples, the moving net of light on the\n"
      "ground of ponds and pools, 0 to 100 percent: 40 = default, 0 = off\n"
      "(the original). Indoor pools get half. Applies at once."),
      0.0f, 100.0f },
    { "picture", "screen_haze", OPT_BOOL, "1", "1", "RECOMP_SCREEN_HAZE", NULL,
      "The game's screen haze in some levels (a mist or colour wash over\n"
      "the whole view, e.g. the green gas in Chemical Warfare): 1 = on as\n"
      "the original (default), 0 = off (a clear view)." },
    { "picture", "vignette", OPT_BOOL, "1", "1", "RECOMP_VIGNETTE", NULL,
      "The dark corners round the picture in some levels (e.g. Chemical\n"
      "Warfare): 1 = on as the original (default), 0 = off." },
    { "picture", "screen_drops", OPT_BOOL, "1", "1", "RECOMP_SCREEN_DROPS",
      NULL,
      "Water and blood drops on the screen (rain, splashes, hits) and\n"
      "the streaks they leave: 1 = on as the original (default), 0 = off." },
    /* To-do 526 (user 2026-12-25: darker and shiny, everyone who swims, dry
     * after 8 seconds). Not in the presets. */
    { "picture", "wet_fur", OPT_BOOL, "1", "0", "RECOMP_WET_FUR", NULL,
      N_("Wet fur: characters who swam come out of the water darker and\n"
      "shiny and dry in about 8 seconds: 1 = on (default), 0 = off (the\n"
      "original). The shine needs per_pixel_lighting. Applies at once.") },
    { "picture", "underwater_overlay", OPT_BOOL, "1", "1",
      "RECOMP_UNDERWATER_OVERLAY", NULL,
      "The shimmering haze round Conker under water (it shows as a band\n"
      "at eye level; F2 \"Underwater Shimmer\"): 1 = on as the original\n"
      "(default), 0 = off." },
    { "picture", "stretch_fmv", OPT_BOOL, "0", "0", "RECOMP_STRETCH_FMV", NULL,
      "The movies (the boot intro, the idle demo, the multiplayer\n"
      "briefings and win screens): 0 = in their own 4:3 shape with black\n"
      "bars at the sides on a wide window (default), 1 = stretched to the\n"
      "window. Story cutscenes: cutscenes_43." },
    /* To-do 54 (0.7.0): on at every preset (it costs a fraction of a
     * millisecond, only while a movie plays). */
    { "picture", "movie_upscale", OPT_CHOICE, "fsr", "fsr",
      "RECOMP_MOVIE_UPSCALE", "original fsr",
      "How the movies (the boot intro, the idle demo, the multiplayer\n"
      "briefings and win screens) are enlarged to the window: fsr = AMD\n"
      "FSR 1 with smooth colour edges, sharper (default); original = the\n"
      "original's plain stretch, softer. Applies at once." },
    { "picture", "cutscenes_43", OPT_BOOL, "0", "0", "RECOMP_CUTSCENE_43", NULL,
      "Story cutscenes (the ones the game draws, not the movies) on a wide\n"
      "window: 0 = they fill the window as gameplay does (default), 1 = in\n"
      "the original 4:3 shape with black bars at the sides." },
    { "picture", "poo_fix", OPT_BOOL, "1", "1", "RECOMP_POO_FIX", NULL,
      "Poo Tint (F2 Graphics, under Underwater Shimmer; this key from its old\n"
      "name, Poo Fix): under the poo after the Bull fight, that haze drawn\n"
      "brown to match the poo instead of the original's blue band: 1 = on\n"
      "(default), 0 = the original. Normal water is never changed." },
    { "picture", "cutscene_blur", OPT_CHOICE, "updated", "updated",
      "RECOMP_DOF", "off original updated cinematic",
      N_("Depth of field in cutscenes (the background or foreground out of\n"
      "focus): updated (default; the game's own, drawn smooth at any\n"
      "resolution), cinematic (stronger, like a film camera, with soft\n"
      "round highlights), original (the game's own as it was: blocky at\n"
      "high resolutions) or off.") },
    /* To-do 235 (0.7.0; user 2026-11-25: off by default, not in the
     * presets, a strength slider default 50; gameplay and cutscenes, not
     * the main menu, photo mode or split screen). */
    { "picture", "motion_blur", OPT_BOOL, "0", "0", "RECOMP_MOTION_BLUR",
      NULL,
      "Camera motion blur: blurs the picture during quick camera turns, as\n"
      "a film camera would; slow turns and the middle of the screen stay\n"
      "sharp. 1 = on, 0 = off (default; the original). Gameplay and\n"
      "cutscenes, not the main menu, photo mode or split screen. Costs some\n"
      "GPU time while turning. Applies at once." },
    { "picture", "motion_blur_strength", OPT_NUM, "50", "50",
      "RECOMP_MBLUR_STRENGTH", NULL,
      N_("How long motion_blur's smear is, 0 to 100 percent: 50 (default) =\n"
      "the camera's motion over 1/60 s, 100 = over 1/30 s, the same at\n"
      "any frame rate."), 0.0f, 100.0f },
    /* To-do 13 (user 2026-11-07): master, four channels with a mute each,
     * a cutscene boost; the debug solo is RECOMP_AUDIO_SOLO / F2 only. */
    { "audio", "master_volume", OPT_NUM, "100", "100", "RECOMP_MASTER_VOLUME",
      NULL,
      N_("Volume of everything, movies included, 0 to 100 percent (default\n"
      "100). 50 is about half as loud (-12 dB); 0 is silent."),
      0.0f, 100.0f },
    { "audio", "master_mute", OPT_BOOL, "0", "0", "RECOMP_MASTER_MUTE", NULL,
      "1 = all sound muted, 0 = heard (default)." },
    { "audio", "music_volume", OPT_NUM, "100", "100", "RECOMP_MUSIC_VOLUME",
      NULL,
      N_("Volume of the music, 0 to 100 percent (default 100). The same for\n"
      "effects (sound effects), dialogue (cutscene and in-game speech) and\n"
      "other (ambience: wind, birds, water; and the menu sounds)."),
      0.0f, 100.0f },
    { "audio", "music_mute", OPT_BOOL, "0", "0", "RECOMP_MUSIC_MUTE", NULL,
      N_("1 = the music muted, 0 = heard (default); the same for each channel.") },
    { "audio", "effects_volume", OPT_NUM, "100", "100",
      "RECOMP_EFFECTS_VOLUME", NULL, NULL, 0.0f, 100.0f },
    { "audio", "effects_mute", OPT_BOOL, "0", "0", "RECOMP_EFFECTS_MUTE",
      NULL, NULL },
    { "audio", "dialogue_volume", OPT_NUM, "100", "100",
      "RECOMP_DIALOGUE_VOLUME", NULL, NULL, 0.0f, 100.0f },
    { "audio", "dialogue_mute", OPT_BOOL, "0", "0", "RECOMP_DIALOGUE_MUTE",
      NULL, NULL },
    { "audio", "other_volume", OPT_NUM, "100", "100", "RECOMP_OTHER_VOLUME",
      NULL, NULL, 0.0f, 100.0f },
    { "audio", "other_mute", OPT_BOOL, "0", "0", "RECOMP_OTHER_MUTE", NULL,
      NULL },
    /* User 2026-11-07: percent, the default in the middle. */
    { "audio", "cutscene_volume", OPT_NUM, "100", "100",
      "RECOMP_CUTSCENE_VOLUME", NULL,
      N_("Volume of everything heard while a cutscene plays (speech, music,\n"
      "effects), 0 to 200 percent: 100 = as the original (default), below\n"
      "quieter (0 = silent), above louder (200 = four times, +12 dB; very\n"
      "loud moments are turned down briefly instead of distorting)."),
      0.0f, 200.0f },
    /* To-do 50 (0.5.0; user 2026-11-22: Full DSP the default); read by
     * audio_fx.c (RECOMP_APU_PROCESSING set before the game wins). */
    { "audio", "processing", OPT_CHOICE, "full_dsp", "full_dsp", NULL,
      "full_dsp standard",
      "How the sound is made: full_dsp = the console's own sound effects\n"
      "(speaker crosstalk, filters, the reverb when the game asks for it),\n"
      "made the way the Xbox makes them (default); standard = as before\n"
      "0.5.0 (sounds like the xemu emulator). Switches at once." },
    /* To-do 50 step 4, 230; read by audio_fx.c (RECOMP_APU_OUTPUT set before
     * the game wins). */
    { "audio", "output", OPT_CHOICE, "stereo", "stereo", NULL,
      "stereo headphones surround mono",
      "Where the sound goes. stereo = speakers (default), headphones =\n"
      "full_dsp without the speaker crosstalk (3D sounds straight to each\n"
      "ear; with standard processing it sounds the same as stereo),\n"
      "surround = 5.1: six channels when the sound device has them (5.1 or\n"
      "7.1 speakers, or Windows Sonic / Dolby Atmos for Headphones), else\n"
      "folded to stereo; always full_dsp. mono = both sides play the same\n"
      "sound (hearing on one side, or one speaker). stereo, headphones and\n"
      "mono switch at once; to or from surround from the next start." },
    /* To-do 446 (user 2026-12-13); read by audio_fx.c (RECOMP_APU_SUBWOOFER
     * set before the game wins). */
    { "audio", "subwoofer", OPT_BOOL, "0", "0", NULL, NULL,
      "Subwoofer channel: the game's subwoofer channel, cut to bass (below\n"
      "120 Hz), mixed into both sides, for stereo speakers with a subwoofer\n"
      "(2.1) or more bass in headphones. The original console leaves it out\n"
      "in stereo. 5.1 surround on six speakers plays it on its own channel\n"
      "anyway. Works with full_dsp and standard. 1 = on, 0 = off (default).\n"
      "Switches at once." },
    /* To-do 232 (user 2026-11-22); read by room_reverb.c (RECOMP_ROOM_REVERB
     * / _STRENGTH set before the game win). */
    { "audio", "room_reverb", OPT_BOOL, "0", "0", NULL, NULL,
      "Enhanced room reverb: caves, halls, the sewer and other rooms get\n"
      "room sound with the game's own reverb presets, picked per level, and\n"
      "under water whenever Conker is; the original never turns its reverb\n"
      "on in story mode. Works with full_dsp and standard. 1 = on, 0 = off\n"
      "(default). Switches at once." },
    { "audio", "room_reverb_strength", OPT_NUM, "100", "100", NULL, NULL,
      N_("How strong the room reverb is, 0 to 100 percent (100 = the presets\n"
      "as the game has them, default)."),
      0.0f, 100.0f },
    /* Standard's own options: the F2 menu shows them with --debug since
     * 0.5.0 (Full DSP is the default). */
    { "audio", "mix", OPT_CHOICE, "xemu", "xemu", "RECOMP_APU_MIXDOWN",
      "xemu speakers evenodd front",
      "With standard processing only: how sound is mixed to stereo: xemu\n"
      "(default; sounds like the xemu emulator) or speakers (wider stereo\n"
      "placement). evenodd and front are for testing. The F2 menu shows\n"
      "it with --debug." },
    { "audio", "hrtf", OPT_BOOL, "1", "1", "RECOMP_APU_HRTF", NULL,
      "3D sound filtering (HRTF) for sounds placed around Conker:\n"
      "1 = on (default), 0 = off. The F2 menu shows it with --debug." },
    { "audio", "jukebox_display", OPT_BOOL, "1", "1", NULL, NULL,
      "The Jukebox: while a tune plays and the box is closed, its name and how\n"
      "far it is, at the bottom left (1 = on, the default)." },
    { "audio", "jukebox_loop", OPT_BOOL, "0", "0", NULL, NULL,
      "Kept by the game: the Jukebox plays one tune again and again." },
    { "audio", "pause_silence", OPT_BOOL, "1", "1", NULL, NULL,
      N_("While the game is paused with P or in photo mode, the sound stops\n"
      "too and carries on where it stopped: 1 = on (default), 0 = the sound\n"
      "keeps playing.") },
    /* To-do 117 (user 2026-11-06): the pause key's old way, --debug only. */
    { "audio", "old_pause", OPT_BOOL, "0", "0", NULL, NULL,
      "Debug (--debug only): the pause key (P) as before 0.2.3: it stops\n"
      "the game at its next frame, everywhere, and on resume the game\n"
      "catches up on the time (a jump of a few frames; a cutscene's sound\n"
      "falls behind its pictures): 1 = on, 0 = off (default; P freezes the\n"
      "game as photo mode does, only where photo mode can)." },
    { "language", "language", OPT_CHOICE, "english", "english",
      "RECOMP_LANGUAGE", "english french german italian spanish japanese",
      N_("Language of the game's text, menus and subtitles: english (default),\n"
      "french, german, italian, spanish or japanese. Voices are English in\n"
      "every language. Applies when the game is started again. Saves made in\n"
      "one language load in all the others.") },
    /* To-do 229 (user 2026-11-17): its own setting, the Text language by
     * default; read by the overlay every frame (src/ui_text.cpp). */
    { "language", "ui_language", OPT_CHOICE, "auto", "auto", "RECOMP_UI_LANGUAGE",
      "auto english french german italian spanish japanese",
      "Language of this port's own menus (F2, F3, the F1 line, photo mode):\n"
      "auto (default; the same as language above), english, french, german,\n"
      "italian, spanish or japanese (needs a Japanese font in Windows).\n"
      "Applies at once. The texts are in lang\\ next to conker.exe." },
    { "uncensored", "uncensored_audio", OPT_BOOL, "1", "1",
      "RECOMP_UNCENSORED_AUDIO", NULL,
      "With the decensor patch installed (paths.decensor_dir): the\n"
      "unbleeped cutscene voices and songs, 1 = on (default), 0 = the\n"
      "original audio. Without the patch this does nothing." },
    { "uncensored", "uncensored_text", OPT_BOOL, "1", "1",
      "RECOMP_UNCENSORED_TEXT", NULL,
      "The same for the subtitles and other text (English, French,\n"
      "Italian and Spanish): 1 = on (default), 0 = the original text." },
    /* Extras (the Recomp Addons of 0.6.0; the tab's name, user 2026-11-23;
     * SPEC 10.4, addons.c): options that change the game itself, all off by
     * default (user 2026-11-16; docs/research/r4-0.6.0-addons-plan.md). */
    /* To-do 296 (user 2026-11-28): the walkable main menu; "Pub Menu"
     * (pub_menu, [display]) until to-do 299 (user 2026-11-29: Pub Crawl, in
     * Extras). Never shipped under the old name, so no old line is read. */
    { "extras", "pub_crawl", OPT_BOOL, "0", "0", "RECOMP_PUB_MENU", NULL,
      "Pub Crawl: drunk Conker walks round the main menu's pub and opens the\n"
      "menu's pages at its doors and spots: 1 = on, 0 = off (default; the\n"
      "original menu). From the next start." },
    /* Menu Layout (to-do 322, user 2026-12-02: "Call it Menu Layout, Make the
     * options Original and Updated"; docs/menus-1.0.0.md): F2 shows it while
     * settings_preview says so (since 0.9.0: always). */
    { "extras", "menu_layout", OPT_CHOICE, "original", "original", "RECOMP_MENU_LAYOUT",
      "original updated",
      "Menu Layout: original (default; the game's main menu) or updated (Game 1\n"
      "is Exit, Game 2 the Boss Rush, Game 3 Play: a list of all your saves)." },
    { "extras", "weapon", OPT_CHOICE, "both", "both", "RECOMP_WEAPON",
      "both bat pan",
      "Extras, the weapon Conker uses: both (default; as the game: the\n"
      "frying pan in the training, then the bat), bat (the bat from the\n"
      "start) or pan (the frying pan all game long, made from your game\n"
      "files). Both apply at once: the next draw (after a cutscene, and with\n"
      "the weapon out once it is put away). Nothing is saved in the game's saves." },
    /* "Update Cutscene" (to-do 47; off by default, user 2026-11-16;
     * cutscene_edits.c): only with a weapon other than both. */
    { "extras", "update_cutscenes", OPT_BOOL, "0", "0",
      "RECOMP_UPDATE_CUTSCENES", NULL,
      "Extras, Update Cutscene: 1 = the cutscenes match the weapon (with\n"
      "bat: the weapon rack scene without the frying-pan line, the gargoyle\n"
      "scene from the uppercut; with pan: the gargoyle scene from his first\n"
      "line straight to the uppercut, and Gregg's shotgun scene in Spooky\n"
      "without his baseball-bat line); 0 = off (default; as the game). Only\n"
      "with weapon = bat or pan. Applies from the next cutscene." },
    /* "Milk Fix" (to-do 45, "Intro Fix" in the plans; the name: user
     * 2026-11-23; off by default, user 2026-11-16; addons.c, milk_glass.c). */
    { "extras", "milk_fix", OPT_BOOL, "0", "0",
      "RECOMP_MILK_FIX", NULL,
      "Extras, Milk Fix: 1 = in the opening scene (and any throne room scene\n"
      "with the goblet) Conker holds a glass of milk, as on the N64, made from\n"
      "your game files; 0 = off (default; the goblet). From the next level load." },
    /* "No Key Goblings" (user 2026-11-23: the name, "Goblings" on purpose). */
    { "extras", "no_key_goblings", OPT_BOOL, "0", "0",
      "RECOMP_NO_KEY_GOBLINGS", NULL,
      "Extras, No Key Goblings: 1 = in the training cave the key hops out\n"
      "after the frying-pan tutorial, without the goblins (as the original\n"
      "N64 game); 0 = off (default; as the game). Applies at once, until the\n"
      "goblins have come out." },
    /* "No Slingshot Crosshair" (to-do 336, UR-14 in docs/unload-reloaded.md;
     * user 2026-12-03: "F2 options on main"; addons.c, recomp_manual.c). */
    { "extras", "no_sling_crosshair", OPT_BOOL, "0", "0",
      "RECOMP_NO_SLING_CROSSHAIR", NULL,
      "Extras, No Slingshot Crosshair: 1 = the slingshot's view has no\n"
      "crosshair, as on the N64 (single player; other weapons keep theirs);\n"
      "0 = off (default; as the game). Applies at once." },
    /* The Weapon Selector's wheel (to-do 192, W-15; the user 2026-12-08: "Keep the
     * crosshair in and add the option to select between the two in extras, with the
     * glow being the default"); weapon_wheel.cpp. Shown in Extras once the cheat is
     * unlocked. */
    { "extras", "wheel_highlight", OPT_CHOICE, "glow", "glow", "RECOMP_WHEEL_HIGHLIGHT",
      "glow crosshair",
      "Extras, Weapon Selector cheat: how its wheel marks the weapon pointed at:\n"
      "glow (default; a soft light round it) or crosshair (the multiplayer weapon\n"
      "wheel's green sight). Applies at once." },
    /* Free Swing (to-do 42, under "Unload Reloaded"; user 2026-11-23:
     * Reload's controller button and Attack's key; swing.c). */
    { "extras", "free_swing", OPT_BOOL, "0", "0", "RECOMP_FREE_SWING", NULL,
      "Extras, Free Swing: 1 = the controller's Reload button (X) and the\n"
      "keyboard's Attack key (Mouse 1) take the bat or frying pan out and\n"
      "swing at once; it goes away as soon as the swinging is over. The camera\n"
      "stays free meanwhile.\n"
      "Elsewhere they do what they did. 0 = as the game (default). Applies at once." },
    /* The swing piece (to-dos 42, 233, 234; folded into 0.6.0, user
     * 2026-11-23; all off by default, user 2026-11-16; swing.c). */
    { "extras", "quick_swing", OPT_CHOICE, "off", "off", "RECOMP_QUICK_SWING",
      "off normal easy",
      "Extras, Quick Swing: hold attack (the right trigger, the Attack key)\n"
      "to keep swinging the bat or frying pan: normal = the first two hits\n"
      "of the combo again and again (a press in time still does the\n"
      "uppercut), easy = all three; in the Vault suit two punches, or up to\n"
      "four when they land. off = as the game (default). Applies at once." },
    { "extras", "forgiving_combo", OPT_BOOL, "0", "0",
      "RECOMP_FORGIVING_COMBO", NULL,
      "Extras, Forgiving Combo: 1 = a bat or frying-pan press made a little\n"
      "too early waits for its moment instead of breaking the combo; 0 = as\n"
      "the game (default). Applies at once." },
    { "extras", "fast_draw", OPT_BOOL, "0", "0", "RECOMP_FAST_DRAW", NULL,
      "Extras, Fast Weapon Draw: 1 = every weapon comes out and goes away\n"
      "2.5 times as fast (the bat is in hand in about half a second instead\n"
      "of 1.15 s); 0 = as the game (default). Single player. Applies at once." },
    /* The camera switch (to-do 42; off by default = the original, user
     * 2026-11-23; swing.c). */
    { "extras", "camera_switch", OPT_BOOL, "0", "0", "RECOMP_CAMERA_SWITCH", NULL,
      "Over-the-Shoulder Camera (F2 Fixes; this key and section from its old\n"
      "name, Camera Switch): 1 = the camera zoom button (right stick click, V)\n"
      "switches between the normal camera and over the shoulder, with nothing\n"
      "out or the bat / frying pan out; drawing them never changes the view.\n"
      "Over the shoulder with nothing out the camera stays behind Conker and\n"
      "the right stick / mouse turn him. The Unlocked Camera's reset on that\n"
      "button is off then. 0 = as the game (default). Applies at once." },
    /* The story challenge options (to-do 508; the user 2026-12-25: "Switches, any time"; challenge.c). */
    { "extras", "challenge_hard", OPT_BOOL, "0", "0", "RECOMP_CHALLENGE_HARD", NULL,
      "Extras, Challenge, Hard: 1 = in the story an enemy's hit costs twice\n"
      "the chocolate; falls and drowning stay as they are. 0 = as the game\n"
      "(default). Applies at once." },
    { "extras", "challenge_no_chocolate", OPT_BOOL, "0", "0", "RECOMP_CHALLENGE_NO_CHOCOLATE", NULL,
      "Extras, Challenge, No Chocolate: 1 = no chocolate anywhere in the\n"
      "story; a death still brings Conker back at full health. 0 = as the\n"
      "game (default). Applies at once." },
    { "extras", "challenge_one_life", OPT_BOOL, "0", "0", "RECOMP_CHALLENGE_ONE_LIFE", NULL,
      "Extras, Challenge, One Life: 1 = a death puts Conker back at the start\n"
      "of the chapter, with the health, cash and progress he had when it\n"
      "began; the save's own lives stay. The save is copied to\n"
      "backups\\one_life first. 0 = as the game (default). Applies at once." },
    /* Swing While Jumping (to-do 48; off by default as the other Extras;
     * swing.c). */
    { "extras", "air_swing", OPT_BOOL, "0", "0", "RECOMP_AIR_SWING", NULL,
      "Extras, Swing While Jumping: 1 = the bat or frying pan swings during a\n"
      "jump too (attack with it out; with Free Swing on, its button takes it\n"
      "out, swings and puts it away in the air); the jump keeps its arc.\n"
      "0 = as the game (default). Applies at once." },
    /* To-do 49 (the user 2026-12-25: beside Swing While Jumping, to try). */
    { "extras", "spin_weapon", OPT_BOOL, "0", "0", "RECOMP_SPIN_WEAPON", NULL,
      "Extras, Tail Spin With a Weapon: 1 = with the bat or frying pan out a\n"
      "second jump press in the air starts the tail spin, as without a\n"
      "weapon. 0 = as the game (default). Applies at once." },
    { "menu", "menu_window", OPT_RECT, "", "", NULL, NULL,
      "Where the F2 menu sits and its size, as parts of the picture:\n"
      "left, top, width, height (0.02,0.02,0.3,0.5 = near the top left\n"
      "corner, 30 % of the width, half the height). Empty = the default\n"
      "(small, top left). The menu saves it when you move or resize it." },
    /* To-do 14 (SPEC 10.3). */
    { "menu", "debug_window", OPT_RECT, "", "", NULL, NULL,
      "Debug (--debug only): where the F8 Debug menu sits and its size, like\n"
      "menu_window." },
    { "menu", "console_window", OPT_RECT, "", "", NULL, NULL,
      "Debug (--debug only): where the console sits and its size, like\n"
      "menu_window. Empty = a band over the top of the picture. It saves it\n"
      "when you drag its edges." },
    { "menu", "con_out", OPT_CHOICE, "simple", "simple", NULL,
      "simple detailed full",
      "Debug (--debug only): what the console shows: simple = command replies,\n"
      "detailed = + the tagged log lines, full = the whole log. The console's\n"
      "con_out command changes it." },
    { "menu", "warp_note", OPT_BOOL, "1", "1", NULL, NULL,
      "Debug (--debug only): 1 = after a level warp, a note says nothing is\n"
      "saved until the main menu. Saves stay off either way." },
    { "photo", "photo_speed", OPT_NUM, "100", "100", NULL, NULL,
      "Photo mode (F4): how fast the camera flies, 25 to 400 percent\n"
      "(default 100). The photo panel (Tab or Start in photo mode) changes\n"
      "this and the three below.", 25.0f, 400.0f },
    { "photo", "photo_blur", OPT_NUM, "50", "50", NULL, NULL,
      "Photo mode's depth of field: how strong the blur is, 0 to 100\n"
      "percent (default 50). Depth of field itself starts off every time.",
      0.0f, 100.0f },
    { "photo", "photo_picture", OPT_PATH, "", "", NULL, NULL,
      "What photo mode's panel keeps when \"Save photo settings\" is ticked: its\n"
      "own pop-in, haze, vignette, screen drops, CRT, colour look, film grain,\n"
      "colour fringing and cutscene blur, used only\n"
      "while in photo mode. Empty = photo mode starts from the settings above." },
    /* To-do 514; 1x the default (the user 2026-12-25). */
    { "photo", "photo_size", OPT_CHOICE, "1", "1", NULL, "1 2 3 4",
      "How many times the picture's size a photo is, 1 to 4 (default 1). 2 and\n"
      "more: the frame is drawn again that big for the file only. The photo\n"
      "panel's \"Photo size\" sets it and says where the graphics card allows\n"
      "less." },
    { "photo", "photo_folder", OPT_PATH, "", "", NULL, NULL,
      "The folder photos go to. Empty = the default: the Photos folder next\n"
      "to this file. The photo panel's \"Change Photo Directory\" sets it." },
    { "photo", "photo_window", OPT_RECT, "", "", NULL, NULL,
      "Where the photo panel sits and its size, like menu_window." },
    { "controls", "keyboard_mouse", OPT_BOOL, "1", "1", NULL, NULL,
      N_("Keyboard and mouse as a player's controller (beside a real one;\n"
      "keyboard_slot says which player):\n"
      "1 = on (default), 0 = off. F3 in the game changes the keys; the\n"
      "mouse looks around. In a window, click the picture to use the mouse\n"
      "(Alt+Tab, F2 or F3 let it go again).") },
    /* To-do 40 (user 2026-11-14): menu_mouse.cpp. */
    { "controls", "menu_mouse", OPT_BOOL, "1", "1", NULL, NULL,
      "The mouse in the game's own menus, with keyboard_mouse = 1:\n"
      "1 = on (default): the pointer shows when the mouse moves, clicks\n"
      "choose, right click goes back, the wheel moves up and down;\n"
      "0 = off, the mouse does nothing in menus. F3 > Menus." },
    { "controls", "keyboard_slot", OPT_CHOICE, "1", "1", NULL, "1 2 3 4",
      "Which player (controller port 1-4) the keyboard and mouse are, when\n"
      "keyboard_mouse = 1: 1 (default) to 4. F3 > Slots." },
    { "controls", "controller_slot1", OPT_CHOICE, "any", "any", NULL,
      "none any 1 2 3 4 ps1 ps2 ps3 ps4",
      "Which controller is each player (controller port 1-4): any = the\n"
      "controller used last that no other port has (player 1's default),\n"
      "1-4 = Windows' controller 1-4, ps1-ps4 = PlayStation / Switch\n"
      "controller 1-4 (DualShock 4 / DualSense / Switch Pro / Joy-Con pair,\n"
      "read directly), none = no controller (the\n"
      "default for ports 2-4). A port with no controller and no keyboard is\n"
      "empty, as if nothing were plugged in there. F3 > Slots." },
    { "controls", "controller_slot2", OPT_CHOICE, "none", "none", NULL,
      "none any 1 2 3 4 ps1 ps2 ps3 ps4", NULL },
    { "controls", "controller_slot3", OPT_CHOICE, "none", "none", NULL,
      "none any 1 2 3 4 ps1 ps2 ps3 ps4", NULL },
    { "controls", "controller_slot4", OPT_CHOICE, "none", "none", NULL,
      "none any 1 2 3 4 ps1 ps2 ps3 ps4", NULL },
    { "controls", "control_out_of_focus", OPT_BOOL, "0", "0",
      "RECOMP_PAD_BACKGROUND", NULL,
      "Controllers while another window is in front: 0 = they do nothing\n"
      "until the game window is in front again (default), 1 = they keep\n"
      "playing the game. The keyboard always waits. F3 > Slots." },
    /* The user 2026-12-25: "add a settings to have it change automatically,
     * or let players select which shows manually". Read by prompt_set.c a
     * few times a second. */
    { "controls", "button_prompts", OPT_CHOICE, "auto", "auto", NULL,
      "auto xbox playstation switch generic keyboard",
      "Which buttons and keys the game's prompts show: auto (default) = the\n"
      "controller's or the keyboard's, whichever you used last; xbox,\n"
      "playstation, switch = always that controller's buttons; generic = the\n"
      "buttons for the Steam Deck and controllers that are not Xbox,\n"
      "PlayStation or Switch ones; keyboard = always the keys. Applies at\n"
      "once. F3 > Slots." },
    /* To-do 29 (2026-11-07; per slot, user 2026-11-07; dead zone default 10,
     * user 2026-11-07): applied by controls_apply. */
    { "controls", "rumble1", OPT_BOOL, "1", "1", NULL, NULL,
      N_("Per slot (controller port) 1-4, F3 > Slots:\n"
      "rumbleN: the controller rumbles, 1 = on (default; when the game's own\n"
      "Vibration option is on too), 0 = off.\n"
      "rumble_strengthN: how strong, 0 to 200 percent of what the game asks\n"
      "for (default 100; above 100 is stronger, up to the motors' full speed).\n"
      "stick_dead_zoneN: how far a stick must tilt before it moves anything,\n"
      "0 to 40 percent of full tilt (default 10; 14 = the game's own: about\n"
      "14 on the left stick, 15 on the right); lower = quicker to respond,\n"
      "higher = for a worn stick that drifts. Controllers only (not the\n"
      "keyboard).") },
    { "controls", "rumble_strength1", OPT_NUM, "100", "100", NULL, NULL, NULL,
      0.0f, 200.0f },
    { "controls", "stick_dead_zone1", OPT_NUM, "10", "10", NULL, NULL, NULL,
      0.0f, 40.0f },
    { "controls", "rumble2", OPT_BOOL, "1", "1", NULL, NULL, NULL },
    { "controls", "rumble_strength2", OPT_NUM, "100", "100", NULL, NULL, NULL,
      0.0f, 200.0f },
    { "controls", "stick_dead_zone2", OPT_NUM, "10", "10", NULL, NULL, NULL,
      0.0f, 40.0f },
    { "controls", "rumble3", OPT_BOOL, "1", "1", NULL, NULL, NULL },
    { "controls", "rumble_strength3", OPT_NUM, "100", "100", NULL, NULL, NULL,
      0.0f, 200.0f },
    { "controls", "stick_dead_zone3", OPT_NUM, "10", "10", NULL, NULL, NULL,
      0.0f, 40.0f },
    { "controls", "rumble4", OPT_BOOL, "1", "1", NULL, NULL, NULL },
    { "controls", "rumble_strength4", OPT_NUM, "100", "100", NULL, NULL, NULL,
      0.0f, 200.0f },
    { "controls", "stick_dead_zone4", OPT_NUM, "10", "10", NULL, NULL, NULL,
      0.0f, 40.0f },
    /* To-do 499 (approved 2026-12-21): the PlayStation pad's light bar, per slot; off by default. */
    { "controls", "pad_light1", OPT_BOOL, "0", "0", NULL, NULL,
      N_("Per slot 1-4, F3 > Slots > Options: pad_lightN = 1: a PlayStation\n"
      "controller's light bar shows Conker's energy in the story (orange, yellow, red)\n"
      "and your team's colour in a match; 0 = its own colour (default).") },
    { "controls", "pad_light2", OPT_BOOL, "0", "0", NULL, NULL, NULL },
    /* To-do 500 (approved 2026-12-21): slot 1, a DualSense's right trigger; off by default. */
    { "controls", "adaptive_triggers1", OPT_BOOL, "0", "0", NULL, NULL,
      N_("Slot 1, single player: adaptive_triggers1 = 1: a DualSense's right\n"
      "trigger pushes back as the weapon out asks (the slingshot's pull, the\n"
      "shotgun's, crossbow's and bazooka's stop, the SMG's buzz). 0 = off (default).") },
    /* To-do 498 (approved 2026-12-21): slot 1, single player's normal camera; off by default. */
    { "controls", "flick_stick1", OPT_BOOL, "0", "0", NULL, NULL,
      N_("Slot 1, single player: flick_stick1 = 1: in the normal camera the right\n"
      "stick pushed to its edge turns the camera at once to where it points, and\n"
      "turning the stick round turns the camera with it (Flick Stick); while\n"
      "aiming it aims as before. The gyro then aims all the time (gyro_story1),\n"
      "without the left trigger. 0 = off (default).") },
    { "controls", "pad_light3", OPT_BOOL, "0", "0", NULL, NULL, NULL },
    { "controls", "pad_light4", OPT_BOOL, "0", "0", NULL, NULL, NULL },
    /* To-do 35 (user 2026-11-15): gyro aiming per slot, F3 > Slots >
     * Options; applied by controls_apply_gyro. */
    { "controls", "gyro_story1", OPT_BOOL, "1", "1", NULL, NULL,
      N_("Gyro aiming, per slot 1-4 (controllers with a gyro: PlayStation and\n"
      "Switch controllers), F3 > Slots > Options:\n"
      "gyro_storyN: single player, 1 = on (default): turning the controller\n"
      "aims while a weapon is out and the left trigger is held; 0 = off.\n"
      "gyro_mpN: multiplayer, 1 = the gyro aims all match long, 0 = off\n"
      "(default).\n"
      "gyro_speed_xN / gyro_speed_yN: how far the aim turns left / right and\n"
      "up / down, percent of the controller's own turn (25 to 1000, default\n"
      "200: twice as far).\n"
      "gyro_invert_yN: 1 = tilting the controller up aims down (default 0).") },
    { "controls", "gyro_mp1", OPT_BOOL, "0", "0", NULL, NULL, NULL },
    { "controls", "gyro_speed_x1", OPT_NUM, "200", "200", NULL, NULL, NULL,
      25.0f, 1000.0f },
    { "controls", "gyro_speed_y1", OPT_NUM, "200", "200", NULL, NULL, NULL,
      25.0f, 1000.0f },
    { "controls", "gyro_invert_y1", OPT_BOOL, "0", "0", NULL, NULL, NULL },
    { "controls", "gyro_story2", OPT_BOOL, "1", "1", NULL, NULL, NULL },
    { "controls", "gyro_mp2", OPT_BOOL, "0", "0", NULL, NULL, NULL },
    { "controls", "gyro_speed_x2", OPT_NUM, "200", "200", NULL, NULL, NULL,
      25.0f, 1000.0f },
    { "controls", "gyro_speed_y2", OPT_NUM, "200", "200", NULL, NULL, NULL,
      25.0f, 1000.0f },
    { "controls", "gyro_invert_y2", OPT_BOOL, "0", "0", NULL, NULL, NULL },
    { "controls", "gyro_story3", OPT_BOOL, "1", "1", NULL, NULL, NULL },
    { "controls", "gyro_mp3", OPT_BOOL, "0", "0", NULL, NULL, NULL },
    { "controls", "gyro_speed_x3", OPT_NUM, "200", "200", NULL, NULL, NULL,
      25.0f, 1000.0f },
    { "controls", "gyro_speed_y3", OPT_NUM, "200", "200", NULL, NULL, NULL,
      25.0f, 1000.0f },
    { "controls", "gyro_invert_y3", OPT_BOOL, "0", "0", NULL, NULL, NULL },
    { "controls", "gyro_story4", OPT_BOOL, "1", "1", NULL, NULL, NULL },
    { "controls", "gyro_mp4", OPT_BOOL, "0", "0", NULL, NULL, NULL },
    { "controls", "gyro_speed_x4", OPT_NUM, "200", "200", NULL, NULL, NULL,
      25.0f, 1000.0f },
    { "controls", "gyro_speed_y4", OPT_NUM, "200", "200", NULL, NULL, NULL,
      25.0f, 1000.0f },
    { "controls", "gyro_invert_y4", OPT_BOOL, "0", "0", NULL, NULL, NULL },
    { "controls", "story_camera_speed1", OPT_NUM, "100", "100", NULL, NULL,
      N_("Camera speed, how fast the right stick turns the camera and aims, 25 to\n"
      "300 percent (default 100), F3 > Slots > Options:\n"
      "story_camera_speed1: single player (slot 1's controller; the camera and\n"
      "aiming with a weapon).\n"
      "mp_camera_speedN: multiplayer, per slot 1-4 (that player's aim)."),
      25.0f, 300.0f },
    { "controls", "mp_camera_speed1", OPT_NUM, "100", "100", NULL, NULL, NULL,
      25.0f, 300.0f },
    { "controls", "mp_camera_speed2", OPT_NUM, "100", "100", NULL, NULL, NULL,
      25.0f, 300.0f },
    { "controls", "mp_camera_speed3", OPT_NUM, "100", "100", NULL, NULL, NULL,
      25.0f, 300.0f },
    { "controls", "mp_camera_speed4", OPT_NUM, "100", "100", NULL, NULL, NULL,
      25.0f, 300.0f },
    { "controls", "gyro_auto_calibrate", OPT_BOOL, "1", "1", NULL, NULL,
      "Gyro drift: 1 = corrected automatically while the controller is held\n"
      "still (default), 0 = only by the Calibrate button (F3 > Slots >\n"
      "Options)." },
    { "controls", "controls_window", OPT_RECT, "", "", NULL, NULL,
      "Where the F3 controls menu sits and its size, like menu_window." },
    /* To-do 39 (the user's plan 2026-11-17): chords.c. */
    { "chords", "chord_menu", OPT_CHOICE, "back+start", "back+start", NULL,
      CHORDS_CHOICES,
      "Controller chords (F3 > Slots > Chords): two buttons held together\n"
      "for our own extras, on slot 1's controller, one set for every\n"
      "controller. Values: none or two button names joined by + (back,\n"
      "start, a, b, x, y, lb, rb, dpad_up / _down / _left / _right; ls+rs =\n"
      "both sticks clicked), the pairs F3 offers. chord_menu (the Recomp\n"
      "Menu, Back + Start's list; can't be none), chord_settings (F2),\n"
      "chord_photo (photo mode on / off) work anywhere and share a chord\n"
      "with nothing; chord_photo_pause and chord_freecam_swap only in photo\n"
      "mode; chord_noclip, chord_bullet, chord_bat and chord_freecam only in\n"
      "gameplay (those two lists may share chords)." },
    { "chords", "chord_settings", OPT_CHOICE, "back+lb", "back+lb", NULL,
      CHORDS_CHOICES, NULL },
    { "chords", "chord_photo", OPT_CHOICE, "back+rb", "back+rb", NULL,
      CHORDS_CHOICES, NULL },
    { "chords", "chord_photo_pause", OPT_CHOICE, "back+a", "back+a", NULL,
      CHORDS_CHOICES, NULL },
    { "chords", "chord_freecam_swap", OPT_CHOICE, "back+x", "back+x", NULL,
      CHORDS_CHOICES, NULL },
    { "chords", "chord_noclip", OPT_CHOICE, "rb+a", "rb+a", NULL,
      CHORDS_CHOICES, NULL },
    { "chords", "chord_bullet", OPT_CHOICE, "ls+rs", "ls+rs", NULL,
      CHORDS_CHOICES, NULL },
    /* To-do 60: Bat mode's toggle (the user's pick 2026-12-01). */
    { "chords", "chord_bat", OPT_CHOICE, "back+y", "back+y", NULL,
      CHORDS_CHOICES, NULL },
    { "chords", "chord_freecam", OPT_CHOICE, "back+x", "back+x", NULL,
      CHORDS_CHOICES, NULL },
    { "controls_story", "story_mouse_x", OPT_NUM, "100", "100", NULL, NULL,
      N_("Keys and mouse in single player (story); F3 changes them.\n"
      "Mouse sensitivity left and right, 10 to 400 percent (default 100)."),
      10.0f, 400.0f },
    { "controls_story", "story_mouse_y", OPT_NUM, "100", "100", NULL, NULL,
      N_("Mouse sensitivity up and down, 10 to 400 percent (default 100)."),
      10.0f, 400.0f },
    { "controls_story", "story_invert_y", OPT_BOOL, "0", "0", NULL, NULL,
      N_("1 = moving the mouse forward looks down (default 0).") },
    { "controls_story", "story_scheme", OPT_CHOICE, "classic", "classic", NULL,
      "classic modern",
      N_("classic = the controller's layout (the weapon key takes the weapon\n"
      "out and puts it away, and is the context action); modern = hold\n"
      "story_aim to take the weapon out, Attack fires while it is out;\n"
      "story_weapon takes it out and puts it away on a press there too, and\n"
      "story_context is the context action and does the same with the level's\n"
      "own gun.") },
    /* To-do 495 (approved 2026-12-21): the controller's crouch and Modern's aim on a press. */
    { "controls_story", "story_crouch_mode", OPT_CHOICE, "hold", "hold", NULL,
      "hold toggle",
      N_("The controller's Crouch: hold (default: crouched while held) or toggle\n"
      "(a press crouches, the next stands; lets go when a weapon comes out in\n"
      "Classic). story_aim_mode: Modern's Aim on the controller, hold (default)\n"
      "or toggle (a press aims, the next stops).") },
    { "controls_story", "story_aim_mode", OPT_CHOICE, "hold", "hold", NULL, "hold toggle", NULL },
    { "controls_story", "story_move_forward", OPT_KEY, "w", "w", NULL, NULL,
      "Up to three keys per action, a list: space, mouse4, shift+e (a\n"
      "combo: hold shift, then press e). F3 says what each does (menus\n"
      "have fixed keys: WASD/arrows, Space/E/Enter, Q/Backspace, Esc).\n"
      "Key names: a-z, 0-9, num0-num9, space, enter, backspace, tab, esc,\n"
      "shift, ctrl, alt, capslock, up, down, left, right, insert, delete,\n"
      "home, end, pageup, pagedown, f4-f8, f10, f12, semicolon, equals,\n"
      "comma, minus, period, slash, backquote, lbracket, backslash,\n"
      "rbracket, quote, nummul, numadd, numsub, numdot, numdiv, mouse1\n"
      "(left), mouse2 (right), mouse3 (middle), mouse4, mouse5, wheelup,\n"
      "wheeldown, none." },
    { "controls_story", "story_move_back", OPT_KEY, "s", "s", NULL, NULL, NULL },
    { "controls_story", "story_move_left", OPT_KEY, "a", "a", NULL, NULL, NULL },
    { "controls_story", "story_move_right", OPT_KEY, "d", "d", NULL, NULL, NULL },
    { "controls_story", "story_walk", OPT_KEY, "shift", "shift", NULL, NULL, NULL },
    { "controls_story", "story_jump", OPT_KEY, "space", "space", NULL, NULL, NULL },
    { "controls_story", "story_crouch", OPT_KEY, "ctrl", "ctrl", NULL, NULL, NULL },
    { "controls_story", "story_weapon", OPT_KEY, "q", "q", NULL, NULL, NULL },
    { "controls_story", "story_context", OPT_KEY, "e", "e", NULL, NULL, NULL },
    { "controls_story", "story_aim", OPT_KEY, "mouse2", "mouse2", NULL, NULL, NULL },
    { "controls_story", "story_attack", OPT_KEY, "mouse1", "mouse1", NULL, NULL, NULL },
    { "controls_story", "story_reload", OPT_KEY, "r", "r", NULL, NULL, NULL },
    { "controls_story", "story_head_cam_hold", OPT_KEY, "none", "none", NULL, NULL,
      "story_head_cam_hold: the head-cam while held; story_head_cam: a tap on, a\n"
      "tap off." },
    { "controls_story", "story_head_cam", OPT_KEY, "c", "c", NULL, NULL, NULL },
    { "controls_story", "story_zoom", OPT_KEY, "v", "v", NULL, NULL, NULL },
    { "controls_story", "story_cam_zoom_in", OPT_KEY, "wheelup", "wheelup", NULL, NULL,
      "Unlocked Camera (F2 Fixes): zoom the camera in and out. On the controller\n"
      "D-pad up held with the right stick up / down." },
    { "controls_story", "story_cam_zoom_out", OPT_KEY, "wheeldown", "wheeldown", NULL,
      NULL, NULL },
    { "controls_story", "story_interact", OPT_KEY, "e", "e", NULL, NULL,
      "Pub Crawl (F2 Extras): opens a page at its spot (the fireplace, the window).\n"
      "On the controller X." },
    { "controls_story", "story_weapon_wheel", OPT_KEY, "tab", "tab", NULL, NULL,
      "Weapon Selector cheat: the weapon wheel while held (the mouse points). On the\n"
      "controller D-pad left." },
    { "controls_story", "story_pause", OPT_KEY, "esc", "esc", NULL, NULL, NULL },
    { "controls_story", "story_back_button", OPT_KEY, "none", "none", NULL, NULL, NULL },
    { "controls_story", "story_dpad_up", OPT_KEY, "up", "up", NULL, NULL, NULL },
    { "controls_story", "story_dpad_down", OPT_KEY, "down", "down", NULL, NULL, NULL },
    { "controls_story", "story_dpad_left", OPT_KEY, "left", "left", NULL, NULL, NULL },
    { "controls_story", "story_dpad_right", OPT_KEY, "right", "right", NULL, NULL, NULL },
    { "controls_story", "story_look_up", OPT_KEY, "none", "none", NULL, NULL, NULL },
    { "controls_story", "story_look_down", OPT_KEY, "none", "none", NULL, NULL, NULL },
    { "controls_story", "story_look_left", OPT_KEY, "none", "none", NULL, NULL, NULL },
    { "controls_story", "story_look_right", OPT_KEY, "none", "none", NULL, NULL, NULL },
    { "controls_story", "story_dive", OPT_KEY, "q", "q", NULL, NULL,
      "Swimming: dive from the surface; swim up and down underwater. They take\n"
      "over in the water: underwater only Swim up and down press A and B; at\n"
      "the surface Dive presses B instead of the weapon key." },
    { "controls_story", "story_swim_up", OPT_KEY, "space", "space", NULL, NULL, NULL },
    { "controls_story", "story_swim_down", OPT_KEY, "ctrl", "ctrl", NULL, NULL, NULL },
    { "controls_story", "story_bat_launch", OPT_KEY, "space", "space", NULL, NULL,
      "The bat (Count Batula): launch from the ground; fly up and down, poop and\n"
      "aim in the air. They take over as the bat: in the air only these press\n"
      "A, B and the triggers. story_bat_aim: Classic toggles (a tap on, a tap\n"
      "off), Modern aims while held; story_bat_aim_alt: the other way (Classic\n"
      "while held, Modern a toggle)." },
    { "controls_story", "story_bat_up", OPT_KEY, "space", "space", NULL, NULL, NULL },
    { "controls_story", "story_bat_down", OPT_KEY, "ctrl", "ctrl", NULL, NULL, NULL },
    { "controls_story", "story_bat_poop", OPT_KEY, "mouse1", "mouse1", NULL, NULL, NULL },
    { "controls_story", "story_bat_aim", OPT_KEY, "mouse2", "mouse2", NULL, NULL, NULL },
    { "controls_story", "story_bat_aim_alt", OPT_KEY, "none", "none", NULL, NULL, NULL },
#define PADB_CHOICES "none a b x y lb rb lt rt ls rs start"
    /* The controller's scheme apart from the keys' (to-do 369, the user
     * 2026-12-05): story_scheme stays the keyboard's. A file without this
     * line takes story_scheme's value (settings_load). */
    { "controller_story", "story_pad_scheme", OPT_CHOICE, "classic", "classic", NULL,
      "classic modern",
      "Single player: slot 1's controller's scheme, apart from the keys'\n"
      "(story_scheme). classic = the game's own controls; modern = hold Aim\n"
      "to take the weapon out, Attack fires only while aiming, the context\n"
      "button is the context action only." },
    /* Controller binds (to-do 39; the user's defaults 2026-11-17): pad_binds.c. */
    { "controller_story", "pad_classic_jump", OPT_CHOICE, "a", "a", NULL, PADB_CHOICES,
      "Single player on slot 1's controller (F3 > Controls: the Controller\n"
      "column), one set per scheme: pad_classic_* for Classic, pad_modern_* for\n"
      "Modern. Each action presses the game's own button for it. Buttons: a, b,\n"
      "x, y, lb, rb, lt, rt (triggers), ls, rs (stick clicks), start, none.\n"
      "Swimming (dive, swim_*) and the bat (bat_*) work only there and take\n"
      "their buttons there; crouch and attack may share one (a weapon out says\n"
      "which). Back and the D-pad are not rebindable; pause can't be none." },
    { "controller_story", "pad_classic_crouch", OPT_CHOICE, "rt", "rt", NULL, PADB_CHOICES, NULL },
    { "controller_story", "pad_classic_context", OPT_CHOICE, "b", "b", NULL, PADB_CHOICES, NULL },
    { "controller_story", "pad_classic_attack", OPT_CHOICE, "rt", "rt", NULL, PADB_CHOICES, NULL },
    { "controller_story", "pad_classic_reload", OPT_CHOICE, "x", "x", NULL, PADB_CHOICES, NULL },
    { "controller_story", "pad_classic_head_cam_hold", OPT_CHOICE, "lt", "lt", NULL, PADB_CHOICES, NULL },
    { "controller_story", "pad_classic_head_cam_toggle", OPT_CHOICE, "none", "none", NULL, PADB_CHOICES, NULL },
    { "controller_story", "pad_classic_zoom", OPT_CHOICE, "rs", "rs", NULL, PADB_CHOICES, NULL },
    { "controller_story", "pad_classic_pause", OPT_CHOICE, "start", "start", NULL,
      "a b x y lb rb lt rt ls rs start", NULL },
    { "controller_story", "pad_classic_dive", OPT_CHOICE, "b", "b", NULL, PADB_CHOICES, NULL },
    { "controller_story", "pad_classic_swim_up", OPT_CHOICE, "b", "b", NULL, PADB_CHOICES, NULL },
    { "controller_story", "pad_classic_swim_down", OPT_CHOICE, "a", "a", NULL, PADB_CHOICES, NULL },
    { "controller_story", "pad_classic_bat_launch", OPT_CHOICE, "a", "a", NULL, PADB_CHOICES, NULL },
    { "controller_story", "pad_classic_bat_up", OPT_CHOICE, "b", "b", NULL, PADB_CHOICES, NULL },
    { "controller_story", "pad_classic_bat_down", OPT_CHOICE, "a", "a", NULL, PADB_CHOICES, NULL },
    { "controller_story", "pad_classic_bat_poop", OPT_CHOICE, "rt", "rt", NULL, PADB_CHOICES, NULL },
    { "controller_story", "pad_classic_bat_aim_toggle", OPT_CHOICE, "lt", "lt", NULL, PADB_CHOICES, NULL },
    { "controller_story", "pad_classic_bat_aim_hold", OPT_CHOICE, "none", "none", NULL, PADB_CHOICES, NULL },
    { "controller_story", "pad_modern_jump", OPT_CHOICE, "a", "a", NULL, PADB_CHOICES, NULL },
    { "controller_story", "pad_modern_crouch", OPT_CHOICE, "rt", "rt", NULL, PADB_CHOICES, NULL },
    { "controller_story", "pad_modern_context", OPT_CHOICE, "b", "b", NULL, PADB_CHOICES, NULL },
    { "controller_story", "pad_modern_aim", OPT_CHOICE, "lt", "lt", NULL, PADB_CHOICES, NULL },
    { "controller_story", "pad_modern_attack", OPT_CHOICE, "rt", "rt", NULL, PADB_CHOICES, NULL },
    { "controller_story", "pad_modern_reload", OPT_CHOICE, "x", "x", NULL, PADB_CHOICES, NULL },
    { "controller_story", "pad_modern_head_cam_hold", OPT_CHOICE, "none", "none", NULL, PADB_CHOICES, NULL },
    { "controller_story", "pad_modern_head_cam_toggle", OPT_CHOICE, "lb", "lb", NULL, PADB_CHOICES, NULL },
    { "controller_story", "pad_modern_zoom", OPT_CHOICE, "rs", "rs", NULL, PADB_CHOICES, NULL },
    { "controller_story", "pad_modern_pause", OPT_CHOICE, "start", "start", NULL,
      "a b x y lb rb lt rt ls rs start", NULL },
    { "controller_story", "pad_modern_dive", OPT_CHOICE, "b", "b", NULL, PADB_CHOICES, NULL },
    { "controller_story", "pad_modern_swim_up", OPT_CHOICE, "a", "a", NULL, PADB_CHOICES, NULL },
    { "controller_story", "pad_modern_swim_down", OPT_CHOICE, "b", "b", NULL, PADB_CHOICES, NULL },
    { "controller_story", "pad_modern_bat_launch", OPT_CHOICE, "a", "a", NULL, PADB_CHOICES, NULL },
    { "controller_story", "pad_modern_bat_up", OPT_CHOICE, "a", "a", NULL, PADB_CHOICES, NULL },
    { "controller_story", "pad_modern_bat_down", OPT_CHOICE, "b", "b", NULL, PADB_CHOICES, NULL },
    { "controller_story", "pad_modern_bat_poop", OPT_CHOICE, "rt", "rt", NULL, PADB_CHOICES, NULL },
    { "controller_story", "pad_modern_bat_aim_toggle", OPT_CHOICE, "none", "none", NULL, PADB_CHOICES, NULL },
    { "controller_story", "pad_modern_bat_aim_hold", OPT_CHOICE, "lt", "lt", NULL, PADB_CHOICES, NULL },
#undef PADB_CHOICES
    { "controls_multiplayer", "mp_mouse_x", OPT_NUM, "100", "100", NULL, NULL,
      N_("Keys and mouse in multiplayer (the game's Emily layout); F3 changes them.\n"
      "Mouse sensitivity left and right, 10 to 400 percent (default 100)."),
      10.0f, 400.0f },
    { "controls_multiplayer", "mp_mouse_y", OPT_NUM, "100", "100", NULL, NULL,
      "Mouse sensitivity up and down, 10 to 400 percent (default 100).",
      10.0f, 400.0f },
    { "controls_multiplayer", "mp_invert_y", OPT_BOOL, "0", "0", NULL, NULL,
      "1 = moving the mouse forward looks down (default 0)." },
    { "controls_multiplayer", "mp_move_forward", OPT_KEY, "w", "w", NULL, NULL,
      "Up to three keys per action, a list: space, mouse4, shift+e (a\n"
      "combo: hold shift, then press e). F3 says what each does (menus\n"
      "have fixed keys: WASD/arrows, Space/E/Enter, Q/Backspace, Esc).\n"
      "Key names: a-z, 0-9, num0-num9, space, enter, backspace, tab, esc,\n"
      "shift, ctrl, alt, capslock, up, down, left, right, insert, delete,\n"
      "home, end, pageup, pagedown, f4-f8, f10, f12, semicolon, equals,\n"
      "comma, minus, period, slash, backquote, lbracket, backslash,\n"
      "rbracket, quote, nummul, numadd, numsub, numdot, numdiv, mouse1\n"
      "(left), mouse2 (right), mouse3 (middle), mouse4, mouse5, wheelup,\n"
      "wheeldown, none." },
    { "controls_multiplayer", "mp_move_back", OPT_KEY, "s", "s", NULL, NULL, NULL },
    { "controls_multiplayer", "mp_move_left", OPT_KEY, "a", "a", NULL, NULL, NULL },
    { "controls_multiplayer", "mp_move_right", OPT_KEY, "d", "d", NULL, NULL, NULL },
    { "controls_multiplayer", "mp_walk", OPT_KEY, "shift", "shift", NULL, NULL, NULL },
    { "controls_multiplayer", "mp_jump", OPT_KEY, "space", "space", NULL, NULL, NULL },
    { "controls_multiplayer", "mp_fire", OPT_KEY, "mouse1", "mouse1", NULL, NULL, NULL },
    { "controls_multiplayer", "mp_zoom", OPT_KEY, "mouse2", "mouse2", NULL, NULL, NULL },
    { "controls_multiplayer", "mp_zoom_mode", OPT_CHOICE, "toggle", "toggle", NULL,
      "toggle hold",
      N_("How the zoom key zooms on foot: toggle (default; press to zoom in,\n"
      "press again to zoom out, as the controller) or hold (zoomed in while\n"
      "the key is held). In a vehicle it is always as the controller.") },
    { "controls_multiplayer", "mp_reload", OPT_KEY, "r", "r", NULL, NULL, NULL },
    { "controls_multiplayer", "mp_interact", OPT_KEY, "e", "e", NULL, NULL, NULL },
    { "controls_multiplayer", "mp_weapon_mode", OPT_KEY, "x", "x", NULL, NULL, NULL },
    { "controls_multiplayer", "mp_ability", OPT_KEY, "f", "f", NULL, NULL,
      "mp_ability / mp_ability_wheel (to-do 356): the same key (default F) taps\n"
      "for the abilities and held opens their wheel, as the controller's X;\n"
      "different keys: mp_ability only taps, mp_ability_wheel only opens the\n"
      "wheel (the mouse steers it); mp_ability_wheel none = mp_ability does both." },
    { "controls_multiplayer", "mp_ability_wheel", OPT_KEY, "f", "f", NULL, NULL, NULL },
    { "controls_multiplayer", "mp_weapon", OPT_KEY, "q", "q", NULL, NULL, NULL },
    { "controls_multiplayer", "mp_crouch", OPT_KEY, "ctrl", "ctrl", NULL, NULL,
      "mp_crouch: a tap crouches as the game's B; the Long Ranger with the\n"
      "Widowmaker: held, prone (kneel when already prone)." },
    /* To-do 63 (the user's design notes, src/mp_keys.c). */
    { "controls_multiplayer", "mp_weapon1", OPT_KEY, "1", "1", NULL, NULL,
      "mp_weapon1-5: the class's weapon for that key (the Sky Jockey has\n"
      "no 3; the Sneeker's 4 swaps between the Hacking Device and the\n"
      "Snoopa); its key again = its weapon mode (as the left\n"
      "trigger). mp_grenade: a tap throws the class's grenade and goes back,\n"
      "held it picks the kind the tap throws. mp_weapon_next / _prev: the next or the\n"
      "previous weapon (default the mouse wheel). mp_prone: the Long Ranger\n"
      "with the Widowmaker lies down (kneels when already lying)." },
    { "controls_multiplayer", "mp_weapon2", OPT_KEY, "2", "2", NULL, NULL, NULL },
    { "controls_multiplayer", "mp_weapon3", OPT_KEY, "3", "3", NULL, NULL, NULL },
    { "controls_multiplayer", "mp_weapon4", OPT_KEY, "4", "4", NULL, NULL, NULL },
    { "controls_multiplayer", "mp_weapon5", OPT_KEY, "5", "5", NULL, NULL, NULL },
    { "controls_multiplayer", "mp_grenade", OPT_KEY, "g", "g", NULL, NULL, NULL },
    { "controls_multiplayer", "mp_weapon_next", OPT_KEY, "wheeldown", "wheeldown", NULL, NULL,
      NULL },
    { "controls_multiplayer", "mp_weapon_prev", OPT_KEY, "wheelup", "wheelup", NULL, NULL, NULL },
    { "controls_multiplayer", "mp_prone", OPT_KEY, "c", "c", NULL, NULL, NULL },
    { "controls_multiplayer", "mp_voice_team", OPT_KEY, "t", "t", NULL, NULL, NULL },
    { "controls_multiplayer", "mp_voice_world", OPT_KEY, "y", "y", NULL, NULL, NULL },
    { "controls_multiplayer", "mp_chat", OPT_KEY, "u", "u", NULL, NULL, NULL },
    { "controls_multiplayer", "mp_scoreboard", OPT_KEY, "tab", "tab", NULL, NULL, NULL },
    { "controls_multiplayer", "mp_pause", OPT_KEY, "esc", "esc", NULL, NULL, NULL },
    { "controls_multiplayer", "mp_back_button", OPT_KEY, "none", "none", NULL, NULL, NULL },
    { "controls_multiplayer", "mp_dpad_up", OPT_KEY, "up", "up", NULL, NULL, NULL },
    { "controls_multiplayer", "mp_dpad_down", OPT_KEY, "down", "down", NULL, NULL, NULL },
    { "controls_multiplayer", "mp_dpad_left", OPT_KEY, "left", "left", NULL, NULL, NULL },
    { "controls_multiplayer", "mp_dpad_right", OPT_KEY, "right", "right", NULL, NULL, NULL },
    { "controls_multiplayer", "mp_look_up", OPT_KEY, "none", "none", NULL, NULL, NULL },
    { "controls_multiplayer", "mp_look_down", OPT_KEY, "none", "none", NULL, NULL, NULL },
    { "controls_multiplayer", "mp_look_left", OPT_KEY, "none", "none", NULL, NULL, NULL },
    { "controls_multiplayer", "mp_look_right", OPT_KEY, "none", "none", NULL, NULL, NULL },
    { "controls_photo", "photo_toggle", OPT_KEY, "f4", "f4", NULL, NULL,
      "Photo mode (F3 > Photo mode) and F3 > Shortcuts (report_key,\n"
      "cheats_key, bullet_key, bat_key, outfit_key, menu_key, noclip_key,\n"
      "mark_key): photo_toggle, pause_key, report_key, cheats_key and menu_key\n"
      "work everywhere (pause_key freezes the game, report_key opens Report\n"
      "Bug, cheats_key opens the Debug menu with --debug, menu_key the Back +\n"
      "Start list); the rest of Photo mode's only in photo\n"
      "mode. Key names as for single player; the controller's photo\n"
      "buttons are fixed, its chords in [chords] above." },
    { "controls_photo", "pause_key", OPT_KEY, "p", "p", NULL, NULL, NULL },
    { "controls_photo", "report_key", OPT_KEY, "f10", "f10", NULL, NULL, NULL },
    { "controls_photo", "cheats_key", OPT_KEY, "f8", "f8", NULL, NULL, NULL },
    { "controls_photo", "noclip_key", OPT_KEY, "z", "z", NULL, NULL, NULL },
    /* T since 0.8.1 (to-do 60, the user 2026-12-01): B became Bat mode's. */
    { "controls_photo", "bullet_key", OPT_KEY, "t", "t", NULL, NULL, NULL },
    { "controls_photo", "bat_key", OPT_KEY, "b", "b", NULL, NULL, NULL },
    /* The Outfits menu (to-do 59, the user 2026-12-04: "by pressing O"). */
    { "controls_photo", "outfit_key", OPT_KEY, "o", "o", NULL, NULL, NULL },
    /* The Back + Start list (to-do 354, the user 2026-12-05: "opened with M on the keyboard"). */
    { "controls_photo", "menu_key", OPT_KEY, "m", "m", NULL, NULL, NULL },
    { "controls_photo", "mark_key", OPT_KEY, "f7", "f7", NULL, NULL, NULL },
    { "controls_photo", "photo_forward", OPT_KEY, "w", "w", NULL, NULL, NULL },
    { "controls_photo", "photo_back", OPT_KEY, "s", "s", NULL, NULL, NULL },
    { "controls_photo", "photo_left", OPT_KEY, "a", "a", NULL, NULL, NULL },
    { "controls_photo", "photo_right", OPT_KEY, "d", "d", NULL, NULL, NULL },
    { "controls_photo", "photo_up", OPT_KEY, "space", "space", NULL, NULL, NULL },
    { "controls_photo", "photo_down", OPT_KEY, "ctrl", "ctrl", NULL, NULL, NULL },
    { "controls_photo", "photo_roll_left", OPT_KEY, "q", "q", NULL, NULL, NULL },
    { "controls_photo", "photo_roll_right", OPT_KEY, "e", "e", NULL, NULL, NULL },
    { "controls_photo", "photo_slow", OPT_KEY, "alt", "alt", NULL, NULL, NULL },
    { "controls_photo", "photo_fast", OPT_KEY, "shift", "shift", NULL, NULL, NULL },
    { "controls_photo", "photo_zoom_in", OPT_KEY, "wheelup", "wheelup", NULL, NULL, NULL },
    { "controls_photo", "photo_zoom_out", OPT_KEY, "wheeldown", "wheeldown", NULL, NULL,
      NULL },
    { "controls_photo", "photo_take", OPT_KEY, "mouse1", "mouse1", NULL, NULL, NULL },
    { "controls_photo", "photo_leave", OPT_KEY, "esc", "esc", NULL, NULL, NULL },
    { "controls_photo", "photo_reset", OPT_KEY, "r", "r", NULL, NULL, NULL },
    { "controls_photo", "photo_hud", OPT_KEY, "h", "h", NULL, NULL, NULL },
    { "controls_photo", "photo_conker", OPT_KEY, "c", "c", NULL, NULL, NULL },
    { "controls_photo", "photo_step", OPT_KEY, "f", "f", NULL, NULL, NULL },
    { "controls_photo", "photo_resume", OPT_KEY, "1", "1", NULL, NULL, NULL },
    { "controls_photo", "photo_panel", OPT_KEY, "tab", "tab", NULL, NULL, NULL },
    { "controls_photo", "photo_cutscene_blur", OPT_KEY, "b", "b", NULL, NULL,
      NULL },
    { "controls_photo", "freecam_swap", OPT_KEY, "g", "g", NULL, NULL, NULL },
    /* Online play's MP-2 / MP-3 (to-do 66; src/net_xnet.c); on by default
     * since 1.0.0 (the user 2026-12-10: "online should be on by default"; off
     * from 2026-11-22 while it was built). Its unset value stays "0": an
     * explicit system_link = 0 sets no variable and net_system_link() reads
     * that as off; the default "1" sets RECOMP_SYSTEM_LINK=1. */
    { "network", "system_link", OPT_BOOL, "1", "0", "RECOMP_SYSTEM_LINK", NULL,
      "Online play and System Link: the multiplayer menu's Online item (Join /\n"
      "Host), over the internet and with copies of the game on this network,\n"
      "over the UDP port below. Windows asks once to let the game through its\n"
      "firewall. 1 = on (default), 0 = off." },
    { "network", "system_link_port", OPT_NUM, "3074", "3074", "RECOMP_NET_PORT",
      NULL, "UDP port System Link uses (the next free of 8 when taken).\n"
      "--net-port on the command line wins.", 1024.0f, 65535.0f },
    /* Online play MP-5 (to-do 66): hosting for the internet. */
    { "network", "system_link_upnp", OPT_BOOL, "1", "1", "RECOMP_NET_UPNP", NULL,
      "Let players from the internet join a game you host: asks the router to\n"
      "open the UDP port (UPnP, else NAT-PMP) while you host, and closes it\n"
      "after. 1 = on (default; the user 2026-12-02: Online > Host opens it by\n"
      "itself), 0 = off: this network and join-by-address only." },
    { "network", "system_link_stun", OPT_BOOL, "1", "1", "RECOMP_NET_STUN", NULL,
      "When the router answers neither: ask a STUN server (Cloudflare) once\n"
      "which address the internet sees, for the room code and the CGNAT\n"
      "warning. 1 = on (default), 0 = never." },
    { "network", "system_link_key", OPT_NUM, "0", "0", "RECOMP_NET_KEY", NULL,
      "The room's key (from a room code; the launcher writes it). Players\n"
      "with another key are refused. 0 = none.", 0.0f, 8191.0f },
    /* Online play MP-4 (to-do 66): join a host on another network. */
    { "network", "system_link_join", OPT_PATH, "", "", "RECOMP_NET_JOIN", NULL,
      "A host to join by address: <address>[:port] (a name or an IPv4\n"
      "address; port 3074 when left out). System Link's search also asks\n"
      "there, so a game on another network shows in the list. Empty = only\n"
      "this network. --join on the command line wins." },
    /* To-do 367: the server browser (src/lobby_client.c, src/server_browser.cpp). */
    { "network", "lobby_url", OPT_PATH, "https://api.berri.live",
      "https://api.berri.live", "RECOMP_LOBBY_URL", NULL,
      "The server list (public games): the lobby server's address. An http://\n"
      "address (a test server on this PC) goes without TLS." },
    { "network", "server_public", OPT_BOOL, "0", "0", NULL, NULL,
      "Kept by the game: Host Game's Public (list the game on the Servers page)." },
    { "network", "server_name", OPT_PATH, "", "", NULL, NULL,
      "Kept by the game: Host Game's Server Name." },
    { "network", "server_key", OPT_PATH, "", "", NULL, NULL,
      "Kept by the game: this PC's own server key, made when you first host a\n"
      "public game. Players who starred your server find it again by a tag made\n"
      "from it; the key itself is never shown to anyone." },
    { "network", "servers_favourites", OPT_PATH, "", "", NULL, NULL,
      "Kept by the game: the Servers page's starred servers (their tags)." },
    { "network", "servers_recent", OPT_PATH, "", "", NULL, NULL,
      "Kept by the game: the servers played last (their tags, the newest first)." },
    /* To-do 367 round 4: the Servers page's filters (X) and sort (LT / RT, a column title's click). */
    { "network", "servers_hide_full", OPT_BOOL, "0", "0", NULL, NULL,
      "Kept by the game: the Servers page's filter Hide full games." },
    { "network", "servers_hide_empty", OPT_BOOL, "0", "0", NULL, NULL,
      "Kept by the game: the Servers page's filter Hide empty games." },
    { "network", "servers_hide_password", OPT_BOOL, "0", "0", NULL, NULL,
      "Kept by the game: the Servers page's filter Hide games with a password." },
    { "network", "servers_hide_versions", OPT_BOOL, "0", "0", NULL, NULL,
      "Kept by the game: the Servers page's filter Hide other versions (else\n"
      "shown greyed out: they can't be joined)." },
    { "network", "servers_sort", OPT_PATH, "", "", NULL, NULL,
      "Kept by the game: the Servers page's sort: a column (name map mode\n"
      "players ping version status region) and + or - (\"ping+\"); empty = the\n"
      "list's own order." },
    /* To-do 429: voice chat (voice_chat.c). */
    { "network", "voice_chat", OPT_BOOL, "1", "1", NULL, NULL,
      "Voice chat in online and System Link games (the microphone is only open\n"
      "while you are in one). Takes effect at the next start." },
    { "network", "voice_talk_mode", OPT_CHOICE, "hold", "hold", NULL, "hold toggle",
      "The voice keys: hold = push to talk, toggle = a press opens the\n"
      "microphone, the next one closes it." },
    { "network", "voice_device", OPT_PATH, "", "", NULL, NULL,
      "The microphone by its name; empty = the system's default one." },
    { "network", "voice_mic_volume", OPT_NUM, "100", "100", NULL, NULL,
      "Your microphone's volume in percent, 0 to 300.", 0.0f, 300.0f },
    { "network", "voice_volume", OPT_NUM, "100", "100", NULL, NULL,
      "How loud you hear the others in percent, 0 to 200.", 0.0f, 200.0f },
    { "network", "voice_names", OPT_BOOL, "1", "1", NULL, NULL,
      "The names of the players you hear talking, above the radar." },
    /* To-do 428: text chat (text_chat.c; the user 2026-12-25: a switch, on by default). */
    { "network", "text_chat", OPT_BOOL, "1", "1", NULL, NULL,
      "Text chat in online and System Link games (mp_chat opens the box, Enter too\n"
      "in a match): 1 = on (default), 0 = no messages shown and the keys do\n"
      "nothing. Applies at once." },
    /* To-do 434: Auto Balance (auto_balance.c). */
    { "network", "auto_balance", OPT_BOOL, "0", "0", NULL, NULL,
      "Kept by the game: Configure Game's Auto Balance, for the matches you host\n"
      "or play alone: even teams (bots change sides first, then the newest\n"
      "player at his next respawn). Free for All and Gun Game have no teams." },
    /* To-do 430: votes (votes.c). */
    { "network", "vote_map", OPT_BOOL, "0", "0", NULL, NULL,
      "Kept by the game: Configure Game's Map Vote for the games you host: after\n"
      "a match the players pick the next map from three, or the same again." },
    { "network", "vote_skip", OPT_BOOL, "0", "0", NULL, NULL,
      "Kept by the game: Configure Game's Vote Skip for the games you host: more\n"
      "than half of the players (at least 2) can end the match as a draw." },
    { "network", "vote_kick", OPT_BOOL, "0", "0", NULL, NULL,
      "Kept by the game: Configure Game's Vote Kick for the games you host: more\n"
      "than half of the players (at least 2) can put a player out for 10\n"
      "minutes, never the host." },
    /* To-do 427: Free for All (game_modes.c). */
    { "network", "game_mode", OPT_CHOICE, "tdm", "tdm", "RECOMP_GAME_MODE", "map tdm ffa gg infection juggernaut",
      "Kept by the game: X Configure's Gamemode for the matches you host or\n"
      "play against bots when it is a deathmatch: tdm = Team Deathmatch,\n"
      "ffa = Free for All, gg = Gun Game, infection = Infection, juggernaut =\n"
      "Juggernaut (map = the map's own game)." },
    { "network", "kill_limit", OPT_NUM, "20", "20", "RECOMP_KILL_LIMIT", NULL,
      "Kept by the game: Free for All's Kill Limit (0 = Off, 5-50).", 0.0f, 50.0f },
    { "network", "team_kill_limit", OPT_NUM, "0", "0", "RECOMP_TEAM_KILL_LIMIT", NULL,
      "Kept by the game: Team Deathmatch's Kill Limit, a whole team's kills\n"
      "(0 = Off, 5-100).", 0.0f, 100.0f },
    /* To-do 425: Gun Game (game_modes.c). */
    { "network", "gg_order", OPT_CHOICE, "normal", "normal", "RECOMP_GG_ORDER", "normal reverse",
      "Kept by the game: Gun Game's Weapon Order (normal = Bazooka first,\n"
      "reverse = Sabre first; both end with the Dagger)." },
    { "network", "gg_abilities", OPT_BOOL, "1", "1", "RECOMP_GG_ABILITIES", NULL,
      "Kept by the game: Gun Game's Abilities (the Med Gun and the Hacker\n"
      "for every player)." },
    /* To-do 523: Juggernaut (juggernaut.c). */
    { "network", "juggernaut_points", OPT_NUM, "20", "20", "RECOMP_JUGGERNAUT_POINTS", NULL,
      "Kept by the game: Juggernaut's Points to Win (0 = Off, 5-50).", 0.0f, 50.0f },
    /* To-do 439: Infection (infection.c). */
    { "network", "infection_start", OPT_CHOICE, "quarter", "quarter", "RECOMP_INFECTION_START", "one quarter third half",
      "Kept by the game: Infection's Infected at Start: how many players begin\n"
      "as Tediz (one player, or a quarter, a third, half of them)." },
    { "network", "infection_instant", OPT_BOOL, "0", "0", "RECOMP_INFECTION_INSTANT", NULL,
      "Kept by the game: Infection's Instant Infection: the infected's Dagger\n"
      "kills with one hit (1 = on)." },
    /* To-do 550: Friendly Fire (game_modes.c). */
    { "network", "friendly_fire", OPT_BOOL, "1", "1", "RECOMP_FRIENDLY_FIRE", NULL,
      "Kept by the game: Configure Game's Friendly Fire for the matches you\n"
      "host or play alone: teammates' hits hurt (1 = on, as the original)." },
    /* To-do 438: weapon sets (game_modes.c). */
    { "network", "weapon_set", OPT_CHOICE, "normal", "normal", "RECOMP_WEAPON_SET",
      "normal snipers melee explosives pistols automatics",
      "Kept by the game: Configure Game's Weapon Set for the Free for All and\n"
      "Team Deathmatch matches you host or play alone (normal = every class\n"
      "its own weapons)." },
    /* To-do 511: party mutators (game_modes.c). */
    { "network", "mutators", OPT_NUM, "0", "0", "RECOMP_MUTATORS", NULL,
      "Kept by the game: Configure Game's party mutators for the matches you\n"
      "host or play alone, added up: 1 Big Heads, 2 Low Gravity, 4 One Shot,\n"
      "8 Vampire (0 = none).", 0.0f, 15.0f },
    { "paths", "game_dir", OPT_PATH, "", "", NULL, NULL,
      "Folder holding default.xbe (the extracted disc); it is only read.\n"
      "Empty = the default: a \"game\" folder next to the .exe (the launcher\n"
      "imports the disc there). --game-dir on the command line wins." },
    { "paths", "decensor_dir", OPT_PATH, "", "", NULL, NULL,
      "Folder holding the decensor patch, unpacked as it comes (it holds\n"
      "a dvddata folder); it is only read. Empty = a \"decensor\" folder\n"
      "next to the .exe. Applies when the game is started again." },
    { "game", "cheat_menu", OPT_BOOL, "0", "0", NULL, NULL,
      "Kept by the game (SPEC 10.3)." },
    /* One bit a cheat (cheats.h): room for 24, the most a float range
     * holds exactly (65535 lost the Mouse and Bear, bits 16-17). */
    { "game", "cheats_unlocked", OPT_NUM, "0", "0", NULL, NULL, NULL,
      0.0f, 16777215.0f },
    { "game", "cheats_on", OPT_NUM, "0", "0", NULL, NULL, NULL,
      0.0f, 16777215.0f },
    /* The cheats from the 25th on (bits 24-31 of the same masks; to-do 61). */
    { "game", "cheats_unlocked_hi", OPT_NUM, "0", "0", NULL, NULL, NULL,
      0.0f, 255.0f },
    { "game", "cheats_on_hi", OPT_NUM, "0", "0", NULL, NULL, NULL,
      0.0f, 255.0f },
    /* To-do 61 (the user 2026-12-25: "Add a debug setting so users can change this if they want"). */
    { "game", "spawn_max", OPT_NUM, "8", "8", "RECOMP_SPAWN_MAX", NULL,
      "Kept by the game: how many characters the spawn menu (--debug) can have\n"
      "in a level at once (1-32). From the next level load.", 1.0f, 32.0f },
    { "game", "cheat_cash_1", OPT_NUM, "-1", "-1", NULL, NULL, NULL,
      -1.0f, 2000000000.0f },
    { "game", "cheat_cash_2", OPT_NUM, "-1", "-1", NULL, NULL, NULL,
      -1.0f, 2000000000.0f },
    { "game", "cheat_cash_3", OPT_NUM, "-1", "-1", NULL, NULL, NULL,
      -1.0f, 2000000000.0f },
    { "game", "cheats_window", OPT_RECT, "", "", NULL, NULL, NULL },
    /* The Weapon Selector's pick (to-do 192, docs/weapon-selector.md): kept through
     * loads and restarts; game = the level's own weapon. Not an F2 row (the wheel). */
    { "game", "cheat_weapon", OPT_CHOICE, "game", "game", NULL, "game pan bat slingshot flaming knives toilet shotgun smg crossbow bazooka pee open",
      "Weapon Selector cheat: the weapon picked on its wheel (game = each level's own;\n"
      "RECOMP_WEAPON_PICK=<word> wins)." },
    /* The first-time setup (to-do 320; docs/menus-1.0.0.md, report c section 4):
     * new = never run (what a new file gets, from the game or the launcher),
     * again = run it at the next start (the launcher's Set Up Wizard box; a file
     * written before this line existed, see settings_load), done = ran. */
    { "game", "first_setup", OPT_CHOICE, "new", "new", NULL, "new again done",
      "First-time setup: new (runs at the next start), again (runs again at the\n"
      "next start: the launcher's Set Up Wizard box) or done." },
    /* The boss rush's "Cutscenes" toggle on its start page (to-do 243; the user
     * 2026-11-22: off by default, remembered): 0 = every scene skipped during the
     * rush, 1 = played (skippable). Not an F2 row. */
    { "game", "boss_rush_cutscenes", OPT_BOOL, "0", "0", NULL, NULL,
      "Boss rush: 1 = its cutscenes play (skippable), 0 = skipped (default)." },
    /* The boss rush's difficulty and the name its leaderboard puts with a time (to-dos 340, 342; the
     * user 2026-12-03). Start page rows, not F2 rows. */
    { "game", "boss_rush_difficulty", OPT_CHOICE, "easy", "easy", NULL, "easy medium hard oneshot",
      "Boss rush difficulty: easy (default; picked chocolate comes back after 30 s),\n"
      "medium (it doesn't), hard (no chocolate) or oneshot (no chocolate, one hit ends the run)." },
    { "game", "boss_rush_name", OPT_PATH, "", "", NULL, NULL,
      "Boss rush: the name the leaderboard puts with a run's time." },
    /* The Outfits menu's pick (to-do 59, docs/outfits.md; the user 2026-12-04: one for
     * every save, Story the default). Not an F2 row; the unlocks are outfits.txt. */
    { "game", "outfit", OPT_CHOICE, "story", "story", NULL, "story default hunter soldier theone custom suit",
      "Outfits menu (O, or Back + Start): story (default: the outfit each chapter gives\n"
      "him), default, hunter, soldier or theone (looks only, every save); custom = the\n"
      "parts below differ; suit = the Vault suit (he is the suit, as in the Heist's last fight)." },
    /* Step 5, mix and match (docs/outfits.md decisions 21-24): each part's outfit, read only
     * while the outfit line above says custom (any other outfit line sets all three, so an
     * older settings.ini keeps its pick). */
    { "game", "outfit_head", OPT_CHOICE, "story", "story", NULL, "story default hunter soldier theone",
      "Outfits menu > Head: the outfit his head (and neck) comes from (story = the chapter's)." },
    { "game", "outfit_body", OPT_CHOICE, "story", "story", NULL, "story default hunter soldier theone",
      "Outfits menu > Body: the outfit his top half, hands and any long coat come from." },
    { "game", "outfit_legs", OPT_CHOICE, "story", "story", NULL, "story default hunter soldier theone",
      "Outfits menu > Legs: the outfit his legs and feet come from." },
    /* The Outfits menu's Accessories page (to-do 59 step 4, docs/outfits.md decisions 13-19):
     * one hat, the cigar (the Soldier's own cigar its own choice), the gas mask, the sunglasses.
     * Not F2 rows; their unlocks are in outfits.txt too. */
    { "game", "outfit_hat", OPT_CHOICE, "none", "none", NULL, "none minershelmet wolfhat armyhelmet crown",
      "Outfits menu > Accessories: the hat he wears (none by default; looks only)." },
    { "game", "outfit_cigar", OPT_BOOL, "0", "0", NULL, NULL,
      "Outfits menu > Accessories: 1 = the cigar on every outfit but the Soldier." },
    { "game", "outfit_soldier_cigar", OPT_BOOL, "1", "1", NULL, NULL,
      "Outfits menu > Accessories: 1 (default) = the Soldier's own cigar (on again when he is picked)." },
    { "game", "outfit_gasmask", OPT_BOOL, "0", "0", NULL, NULL,
      "Outfits menu > Accessories: 1 = the gas mask (not with the cigar or the sunglasses)." },
    { "game", "outfit_sunglasses", OPT_BOOL, "0", "0", NULL, NULL,
      "Outfits menu > Accessories: 1 = The One's sunglasses." },
};
#define NUM_OPTIONS (sizeof(s_options) / sizeof(s_options[0]))

/* Quality presets (to-do 202, #22; values the user's, 2026-11-11): the costly
 * options set at once from F2 or the launcher. High is the defaults above
 * (checked at start-up), so a new file shows High. Any of these changed by
 * hand and no preset matches: "Custom". */
/* N_: F2 shows them in the menu language (to-do 229); the file and the log
 * keep these. */
static const char *const s_preset_names[SETTINGS_PRESETS] = {
    N_("Low"), N_("Medium"), N_("High"), N_("Ultra"),
};
static const struct {
    const char *key;
    const char *v[SETTINGS_PRESETS];
} s_presets[] = {
    { "frame_rate",           { "30",       "60",      "60",     "60"      } },
    { "render_scale",         { "67",       "100",     "100",    "200"     } },
    { "upscaler",             { "fsr",      "fsr",     "fsr",    "fsr"     } },
    { "antialiasing",         { "fxaa",     "fxaa",    "smaa",   "smaa"    } },
    { "shadow_resolution",    { "original", "2x",      "4x",     "8x"      } },
    /* User 2026-11-16 (to-do 219): Low picks Low (was the original). */
    { "character_foliage_detail",
                              { "low",      "extended", "extended", "extended" } },
    { "smooth_world_shadows", { "0",        "1",       "1",      "1"       } },
    /* User 2026-11-25 (to-do 52). */
    { "ambient_occlusion",    { "0",        "0",       "1",      "1"       } },
    /* User 2026-11-25 (to-do 51): off only on Low. */
    { "per_pixel_lighting",   { "0",        "1",       "1",      "1"       } },
    /* User 2026-12-26 / -28 (to-do 529): off in Low and Medium. */
    { "rim_light",            { "0",        "0",       "30",     "30"      } },
    /* User 2026-11-16 / -28 (to-do 55): Ultra takes Ultra Clear (user
     * 2026-11-28); Ripples (step 4) on High and Ultra (user 2026-11-28). */
    { "water",                { "original", "clear",   "clear",  "ultra"   } },
    { "water_detail",         { "half",     "half",    "full",   "full"    } },
    { "water_ripples",        { "0",        "0",       "1",      "1"       } },
    /* User 2026-12-25 (to-do 525): on in High and Ultra. */
    { "water_light",          { "0",        "0",       "40",     "40"      } },
    { "cutscene_blur",        { "original", "updated", "updated", "updated" } },
    { "texture_filter",       { "original", "aniso4",  "aniso8", "aniso16" } },
    { "hrtf",                 { "0",        "1",       "1",      "1"       } },
    /* User 2026-11-17: Low turns Automatic resolution (to-do 220) on, the
     * others off. */
    { "auto_resolution",      { "1",        "0",       "0",      "0"       } },
};
#define NUM_PRESET_KEYS ((int)(sizeof(s_presets) / sizeof(s_presets[0])))

static char s_path[MAX_PATH];                    /* settings.ini */
static char s_dir[MAX_PATH];                     /* the save folder */
static char s_value[NUM_OPTIONS][MAX_PATH];      /* in the file now */
static char s_started[NUM_OPTIONS][MAX_PATH];    /* when the game started */
static int  s_env_set[NUM_OPTIONS];              /* env overrode the file */
static int  s_debug;

static int find(const char *key)
{
    size_t i;
    for (i = 0; i < NUM_OPTIONS; i++)
        if (!_stricmp(s_options[i].key, key))
            return (int)i;
    return -1;
}

const char *settings_game_dir(void)
{
    int i = find("game_dir");
    return i >= 0 && s_started[i][0] ? s_started[i] : NULL;
}

const char *settings_save_dir(void)
{
    return s_dir;
}

const char *settings_get(const char *key)
{
    int i = find(key);
    return i < 0 ? NULL : s_value[i];
}

const char *settings_default(const char *key)
{
    int i = find(key);
    return i < 0 ? NULL : s_options[i].def;
}

const char *settings_started(const char *key)
{
    int i = find(key);
    return i < 0 ? NULL : s_started[i];
}

void settings_mark_started(const char *key)
{
    int i = find(key);
    if (i >= 0)
        strcpy_s(s_started[i], MAX_PATH, s_value[i]);
}

const char *settings_live(const char *key)
{
    const char *env = settings_env_override(key);
    const char *v = env ? getenv(env) : NULL;
    return v && *v ? v : settings_get(key);
}

const char *settings_env_override(const char *key)
{
    int i = find(key);
    return i < 0 || !s_env_set[i] ? NULL : s_options[i].env;
}

void settings_set_debug(int on)
{
    s_debug = on;
}

/* settings_hide_debug: --debug reads as off on this thread only (options_rows
 * collects F2's rows without the debug ones while the game runs with them). */
#ifdef _MSC_VER
static __declspec(thread) int s_hide_debug;
#else
static _Thread_local int s_hide_debug;
#endif

void settings_hide_debug(int on)
{
    s_hide_debug = on;
}

/* To-do 405: in a System Link / online game --debug reads as off unless the host's Debug lets this copy
 * (net_rules.c). settings_debug_launch: --debug as started, whatever the game (the host's Debug row). */
int settings_debug(void)
{
    return s_debug && !s_hide_debug && net_rules_debug_ok();
}

int settings_debug_launch(void)
{
    return s_debug;
}

int settings_preview(void)
{
    return 1;                           /* 0.9.0: the new menus for everyone (user 2026-12-03) */
}

static char *trim(char *s)
{
    char *end;
    while (*s && isspace((unsigned char)*s))
        s++;
    end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1]))
        *--end = '\0';
    return s;
}

/* Normalise a 0/1 option. Accepts the spellings people actually type. */
static const char *parse_bool(const char *v)
{
    if (!strcmp(v, "1") || !_stricmp(v, "on") || !_stricmp(v, "true")
            || !_stricmp(v, "yes"))
        return "1";
    if (!strcmp(v, "0") || !_stricmp(v, "off") || !_stricmp(v, "false")
            || !_stricmp(v, "no"))
        return "0";
    return NULL;
}

/* Is v one of the space-separated words in list (case-insensitive)? */
static int in_choices(const char *v, const char *list)
{
    size_t n = strlen(v);
    while (*list) {
        const char *sp = strchr(list, ' ');
        size_t len = sp ? (size_t)(sp - list) : strlen(list);
        if (len == n && !_strnicmp(v, list, n))
            return 1;
        list += len;
        while (*list == ' ')
            list++;
    }
    return 0;
}

/* Check value for option o and write its stored form to out (MAX_PATH).
 * Returns 0, with the reason logged, when the option does not take it;
 * where says where the value came from. */
static int normalize(const Option *o, const char *value, char *out,
                     const char *where)
{
    const char *v = value;
    unsigned w, h;
    char extra;
    size_t n;
    char conv[MAX_PATH * 3];        /* OPT_PATH from the PC's code page */
    WCHAR wide[MAX_PATH];

    switch (o->kind) {
    case OPT_BOOL:
        v = parse_bool(value);
        if (!v) {
            fprintf(stderr, "[SETTINGS] %s: %s = %s ignored: want 0 or 1\n",
                    where, o->key, value);
            return 0;
        }
        break;
    case OPT_CHOICE:
        if (!in_choices(value, o->choices)) {
            fprintf(stderr, "[SETTINGS] %s: %s = %s ignored: want one of "
                    "%s\n", where, o->key, value, o->choices);
            return 0;
        }
        break;
    case OPT_RES:
        /* Only the shape is checked here; the runtime checks the range and
         * logs it if it ignores the value ([FBWIN]). */
        if (_stricmp(value, "auto") && _stricmp(value, "auto-4:3")
                && _stricmp(value, "native")
                && sscanf(value, "%ux%u%c", &w, &h, &extra) != 2) {
            fprintf(stderr, "[SETTINGS] %s: %s = %s ignored: want auto, "
                    "auto-4:3, native or WxH (like 1920x1080)\n", where,
                    o->key, value);
            return 0;
        }
        break;
    case OPT_RECT: {
        /* Empty, or four fractions of the picture. */
        float x, y, w, h;
        if (!*value)
            break;
        if (sscanf(value, "%f , %f , %f , %f %c", &x, &y, &w, &h, &extra) != 4
                || x < 0.0f || y < 0.0f || x >= 1.0f || y >= 1.0f
                || w <= 0.0f || h <= 0.0f || w > 1.0f || h > 1.0f) {
            fprintf(stderr, "[SETTINGS] %s: %s = %s ignored: want empty or "
                    "left,top,width,height as parts of the picture (like "
                    "0.02,0.02,0.3,0.5)\n", where, o->key, value);
            return 0;
        }
        sprintf_s(out, MAX_PATH, "%.3f,%.3f,%.3f,%.3f", x, y, w, h);
        return 1;
    }
    case OPT_WIN: {
        /* Empty, or a window's left,top,width,height in pixels [,max]. */
        int x, y, w2, h2;
        char mx[8] = "";
        if (!*value)
            break;
        if (sscanf(value, "%d , %d , %d , %d , %7s", &x, &y, &w2, &h2, mx) < 4
                || w2 < 100 || h2 < 100 || (mx[0] && _stricmp(mx, "max"))) {
            fprintf(stderr, "[SETTINGS] %s: %s = %s ignored: want empty or "
                    "left,top,width,height in pixels (like 100,80,1280,"
                    "720), with \",max\" for maximized\n", where, o->key,
                    value);
            return 0;
        }
        sprintf_s(out, MAX_PATH, "%d,%d,%d,%d%s", x, y, w2, h2,
                  mx[0] ? ",max" : "");
        return 1;
    }
    case OPT_NUM: {
        /* Stored with at most two decimals and no trailing zeros ("1",
         * "0.85"), so the neutral value always reads the same. */
        char *end;
        double d = strtod(value, &end);
        size_t len;
        while (*end && isspace((unsigned char)*end))
            end++;
        if (!*value || *end || d < o->min - 1e-6 || d > o->max + 1e-6) {
            fprintf(stderr, "[SETTINGS] %s: %s = %s ignored: want a number "
                    "from %g to %g\n", where, o->key, value, o->min, o->max);
            return 0;
        }
        sprintf_s(out, MAX_PATH, "%.2f", d);
        len = strlen(out);
        while (out[len - 1] == '0')
            out[--len] = '\0';
        if (out[len - 1] == '.')
            out[--len] = '\0';
        if (!strcmp(out, "-0"))
            strcpy_s(out, MAX_PATH, "0");
        return 1;
    }
    case OPT_KEY: {
        /* Up to three keys, a list (to-do 38): "space, mouse4". */
        ControlKeys keys;
        if (controls_parse_keys(value, &keys) < 0) {
            fprintf(stderr, "[SETTINGS] %s: %s = %s ignored: not a key name "
                    "(see the comment in [controls_story])\n", where, o->key,
                    value);
            return 0;
        }
        strcpy_s(out, MAX_PATH, controls_keys_name(keys));
        return 1;
    }
    case OPT_PATH:
        /* Folder names are UTF-8, as the game's own calls read them (to-do
         * 262). One an editor saved in the PC's own code page (not valid
         * UTF-8) is read in that code page; F2's next save writes it UTF-8. */
        if (!conker_is_utf8(value)
            && MultiByteToWideChar(conker_legacy_cp(), 0, value, -1, wide,
                                   MAX_PATH) > 0
            && WideCharToMultiByte(CP_UTF8, 0, wide, -1, conv, sizeof conv,
                                   NULL, NULL) > 0) {
            fprintf(stderr, "[SETTINGS] %s: %s isn't UTF-8: read in code "
                    "page %u\n", where, o->key, conker_legacy_cp());
            value = v = conv;
        }
        /* UTF-8 takes up to 3 bytes a letter: too long is ignored, not a
         * stop in strcpy_s below. */
        if (strlen(value) >= MAX_PATH) {
            fprintf(stderr, "[SETTINGS] %s: %s ignored: longer than %u bytes\n",
                    where, o->key, (unsigned)(MAX_PATH - 1));
            return 0;
        }
        /* Quotes are optional around a path with spaces. */
        n = strlen(value);
        if (n >= 2 && value[0] == '"' && value[n - 1] == '"') {
            strncpy_s(out, MAX_PATH, value + 1, n - 2);
            return 1;
        }
        break;
    }
    strcpy_s(out, MAX_PATH, v);
    if (o->kind != OPT_PATH)
        _strlwr(out);
    return 1;
}

/* auto and auto-4:3: the main monitor's height, at most AUTO_MAX_H, at the
 * monitor's shape or at 4:3. The cap keeps 4K monitors at 1440p, where the
 * field still runs at full speed (~25 fps at 4K; architecture gotcha
 * "Render resolution"). The display mode, not GetSystemMetrics: the process
 * is not DPI aware yet, and on a monitor scaled to 150 % that would give a
 * 4K screen as 2560x1440. */
#define AUTO_MAX_H 1440

#ifndef _WIN32
int xbox_DisplayPixels(unsigned *w, unsigned *h);   /* fb_present_sdl3.c */
#endif

static int monitor_size(unsigned *mw, unsigned *mh)
{
#ifndef _WIN32
    /* Native Linux: SDL's primary display, in pixels (the toolkit asks SDL
     * itself when the window is not open yet, as at start-up). Before
     * session 13 this was always "unknown": auto was 640x480 (4:3 on the
     * Steam Deck) and F2 could not go back to auto or native. */
    return xbox_DisplayPixels(mw, mh);
#else
    DEVMODEA dm;

    memset(&dm, 0, sizeof(dm));
    dm.dmSize = sizeof(dm);
    if (!EnumDisplaySettingsA(NULL, ENUM_CURRENT_SETTINGS, &dm)
            || !dm.dmPelsWidth || !dm.dmPelsHeight)
        return 0;
    *mw = dm.dmPelsWidth;
    *mh = dm.dmPelsHeight;
    return 1;
#endif
}

static int auto_resolution(int four_three, char *out, size_t n)
{
    unsigned mw, mh, w, h;

    if (!monitor_size(&mw, &mh))
        return 0;
    h = mh < AUTO_MAX_H ? mh : AUTO_MAX_H;
    w = four_three ? (h * 4 + 1) / 3
                   : (unsigned)(((unsigned long long)mw * h + mh / 2) / mh);
    sprintf_s(out, n, "%ux%u", w, h);
    return 1;
}

int settings_render_size(const char *value, unsigned *w, unsigned *h)
{
    int i = find("render_resolution");
    char res[32], extra;

    *w = *h = 0;
    if (!_stricmp(value, s_options[i].unset))
        return 1;                       /* the title's own 640x480 */
    if (!_strnicmp(value, "auto", 4)) {
        if (!auto_resolution(value[4] != '\0', res, sizeof(res)))
            return 0;
        value = res;
    } else if (!_stricmp(value, "native")) {
        /* The display mode, as for auto: right with or without DPI
         * awareness (the runtime's own native asks once it is aware). */
        return monitor_size(w, h);
    }
    if (sscanf(value, "%ux%u%c", w, h, &extra) != 2) {
        *w = *h = 0;
        return 0;
    }
    return 1;
}

/* Set the runtime switch for option i from its stored value, at start-up. */
static void apply_env(size_t i)
{
    const Option *o = &s_options[i];
    const char *v = s_value[i];
    char res[32];

    /* A host's address or room key never goes into the log (MP-5 rule:
     * Report Bug's zip holds the logs). */
    int hide = o->env && (!strcmp(o->env, "RECOMP_NET_JOIN") || !strcmp(o->env, "RECOMP_NET_KEY"));

    if (!o->env || !_stricmp(v, o->unset))
        return;   /* main.c reads it, or the runtime's own default */
    if (s_env_set[i]) {
        fprintf(stderr, "[SETTINGS] %s = %s ignored: %s is already set (%s)\n",
                o->key, hide ? "(set)" : v, o->env, hide ? "(set)" : getenv(o->env));
        return;
    }
    if (hide) {
        _putenv_s(o->env, v);
        fprintf(stderr, "[SETTINGS] %s = (set) (%s)\n", o->key, o->env);
        return;
    }
    if (o->kind == OPT_RES && !_strnicmp(v, "auto", 4)) {
        if (!auto_resolution(v[4] != '\0', res, sizeof(res))) {
            fprintf(stderr, "[SETTINGS] %s = %s: no monitor size; using "
                    "640x480\n", o->key, v);
            return;
        }
        _putenv_s(o->env, res);
        fprintf(stderr, "[SETTINGS] %s = %s: %s (%s)\n", o->key, v, res,
                o->env);
        return;
    }
    _putenv_s(o->env, v);
    fprintf(stderr, "[SETTINGS] %s = %s (%s)\n", o->key, v, o->env);
}

/* Write every option with its comment and stored value. Written to a
 * temporary file first and moved over the old one, so a failed write never
 * leaves half a file. */
static void write_binds(FILE *f);
static void write_packs(FILE *f);

static int write_file(void)
{
    const char *section = "";
    char tmp[MAX_PATH];
    size_t i;
    FILE *f;

    sprintf_s(tmp, MAX_PATH, "%s.tmp", s_path);
    if (fopen_s(&f, tmp, "w") || !f) {
        fprintf(stderr, "[SETTINGS] could not write %s\n", tmp);
        return 0;
    }
    fputs("; Conker: Live & Reloaded (PC recompilation) settings.\n"
          "; Change them in the game with F2, or here with any text editor\n"
          "; (changes made here apply the next time the game starts). Lines\n"
          "; starting with ; are comments; F2 writes the whole file again,\n"
          "; without lines it does not know. Delete this file to get the\n"
          "; defaults back.\n", f);
    for (i = 0; i < NUM_OPTIONS; i++) {
        const Option *o = &s_options[i];
        const char *c = o->comment ? o->comment : "";
        if (strcmp(section, o->section)) {
            section = o->section;
            fprintf(f, "\n[%s]\n", section);
        } else if (o->comment) {
            fputc('\n', f);
        }
        /* One "; " per comment line. */
        while (*c) {
            const char *nl = strchr(c, '\n');
            size_t len = nl ? (size_t)(nl - c) : strlen(c);
            fprintf(f, "; %.*s\n", (int)len, c);
            c += len + (nl ? 1 : 0);
        }
        fprintf(f, "%s = %s\n", o->key, s_value[i]);
    }
    write_packs(f);
    write_binds(f);
    if (fclose(f) || !MoveFileExA(tmp, s_path, MOVEFILE_REPLACE_EXISTING)) {
        fprintf(stderr, "[SETTINGS] could not write %s\n", s_path);
        DeleteFileA(tmp);
        return 0;
    }
    return 1;
}

/* ---- key binds (--debug console, to-do 157) ------------------------------------
 *
 * settings.ini's last section, [binds]: "<key> = <console command>", any number
 * of them (key names as in F3). Kept apart from the options table: written after
 * it by write_file, read by settings_load. Executor thread, as every write. */
#define MAX_BINDS 48
#define BIND_CMD 200

static char s_bind_key[MAX_BINDS][24];
static char s_bind_cmd[MAX_BINDS][BIND_CMD];
static int s_nbinds;

int settings_bind_count(void)
{
    return s_nbinds;
}

const char *settings_bind_key(int i)
{
    return i >= 0 && i < s_nbinds ? s_bind_key[i] : NULL;
}

const char *settings_bind_command(int i)
{
    return i >= 0 && i < s_nbinds ? s_bind_cmd[i] : NULL;
}

static int bind_find(const char *key)
{
    for (int i = 0; i < s_nbinds; i++)
        if (!_stricmp(s_bind_key[i], key))
            return i;
    return -1;
}

static void bind_put(const char *key, const char *cmd)
{
    int i = bind_find(key);

    if (i < 0) {
        if (s_nbinds == MAX_BINDS)
            return;
        i = s_nbinds++;
        strncpy_s(s_bind_key[i], sizeof s_bind_key[i], key, _TRUNCATE);
    }
    strncpy_s(s_bind_cmd[i], sizeof s_bind_cmd[i], cmd, _TRUNCATE);
}

/* cmd NULL = unbind. 0 when the list is full or the file could not be written. */
int settings_bind_set(const char *key, const char *cmd)
{
    int i = bind_find(key);

    if (!cmd) {
        if (i < 0)
            return 1;
        for (; i + 1 < s_nbinds; i++) {
            memcpy(s_bind_key[i], s_bind_key[i + 1], sizeof s_bind_key[i]);
            memcpy(s_bind_cmd[i], s_bind_cmd[i + 1], sizeof s_bind_cmd[i]);
        }
        s_nbinds--;
    } else {
        if (i < 0 && s_nbinds == MAX_BINDS)
            return 0;
        bind_put(key, cmd);
    }
    return write_file();
}

/* The defaults: none. */
int settings_binds_reset(void)
{
    s_nbinds = 0;
    return write_file();
}

static void write_binds(FILE *f)
{
    fputs("\n[binds]\n; Keys that run a console command (--debug): bind <key> <command>\n"
          "; in the console, unbind <key>, bind reset; or here as key = command.\n", f);
    for (int i = 0; i < s_nbinds; i++)
        fprintf(f, "%s = %s\n", s_bind_key[i], s_bind_cmd[i]);
}

/* ---- texture packs (to-do 288) -------------------------------------------------
 *
 * settings.ini's [texture_packs], before [binds]: one line a pack in the
 * list's order, the top one first (it wins where two packs change the same
 * texture), "on = <folder name>" or "off = <folder name>" (listed, not used).
 * Kept apart from the options table like the binds: a list of any length,
 * where an option's value is at most 259 bytes. tex_packs.c checks the
 * names; here a line is only refused when empty, too long or given twice. */
#define MAX_PACKS 64
#define PACK_NAME 128

static char s_pack_name[MAX_PACKS][PACK_NAME];
static int s_pack_on[MAX_PACKS];
static int s_npacks;

int settings_pack_count(void)
{
    return s_npacks;
}

const char *settings_pack_name(int i)
{
    return i >= 0 && i < s_npacks ? s_pack_name[i] : NULL;
}

int settings_pack_on(int i)
{
    return i >= 0 && i < s_npacks && s_pack_on[i];
}

static int pack_add(const char *name, int on)
{
    if (!*name || strlen(name) >= PACK_NAME || s_npacks == MAX_PACKS)
        return 0;
    for (int i = 0; i < s_npacks; i++)
        if (!_stricmp(s_pack_name[i], name))
            return 0;                   /* twice: the higher place counts */
    strcpy_s(s_pack_name[s_npacks], PACK_NAME, name);
    s_pack_on[s_npacks++] = on;
    return 1;
}

/* A line of the section (settings_load). A name an editor saved in the PC's
 * own code page (not valid UTF-8) is read in that code page, as paths are
 * (to-do 262). */
static void pack_line(const char *key, const char *name, int line)
{
    char conv[PACK_NAME * 3];
    WCHAR wide[PACK_NAME * 2];
    int on = !_stricmp(key, "on");

    if (!on && _stricmp(key, "off")) {
        fprintf(stderr, "[SETTINGS] %s line %d: [texture_packs] takes \"on = <folder>\" or "
                "\"off = <folder>\", not %s: ignored\n", s_path, line, key);
        return;
    }
    if (!conker_is_utf8(name)
        && MultiByteToWideChar(conker_legacy_cp(), 0, name, -1, wide, PACK_NAME * 2) > 0
        && WideCharToMultiByte(CP_UTF8, 0, wide, -1, conv, sizeof conv, NULL, NULL) > 0)
        name = conv;
    if (!pack_add(name, on))
        fprintf(stderr, "[SETTINGS] %s line %d: texture pack \"%s\" ignored (empty, longer than "
                "%d bytes, named twice or past %d packs)\n", s_path, line, name, PACK_NAME - 1,
                MAX_PACKS);
}

int settings_packs_set(int n, const char *const *names, const int *on)
{
    s_npacks = 0;
    for (int i = 0; i < n; i++)
        pack_add(names[i], on[i] != 0);
    return write_file();
}

static void write_packs(FILE *f)
{
    fputs("\n[texture_packs]\n"
          "; Texture packs: folders of PNG textures in textures\\packs next to\n"
          "; conker.exe, one line each, the top one first (it wins where two packs\n"
          "; change the same texture): on = used, off = listed but not used. A new\n"
          "; folder starts off. F2 > Extras > Texture Packs changes them in the\n"
          "; game, at once.\n", f);
    for (int i = 0; i < s_npacks; i++)
        fprintf(f, "%s = %s\n", s_pack_on[i] ? "on" : "off", s_pack_name[i]);
}

int settings_set(const char *key, const char *value)
{
    int i = find(key);
    char v[MAX_PATH];

    if (i < 0 || !normalize(&s_options[i], value, v, "F2 menu"))
        return 0;
    if (!strcmp(v, s_value[i]))
        return 1;
    strcpy_s(s_value[i], MAX_PATH, v);
    if (!write_file())
        return 0;
    /* To-do 467 (find 5): this PC's server key never goes into the log (Report Bug's zip holds the logs, and players
     * put that zip on GitHub): whoever has it can list a server that shows as this player's. */
    fprintf(stderr, "[SETTINGS] %s = %s saved to %s\n", key, strcmp(key, "server_key") ? v : "(set)", s_path);
    fflush(stderr);
    return 1;
}

const char *settings_preset_name(int p)
{
    return p >= 0 && p < SETTINGS_PRESETS ? s_preset_names[p] : "Custom";
}

int settings_preset_key_count(void)
{
    return NUM_PRESET_KEYS;
}

const char *settings_preset_key(int k)
{
    return k >= 0 && k < NUM_PRESET_KEYS ? s_presets[k].key : NULL;
}

const char *settings_preset_value(int p, int k)
{
    if (p < 0 || p >= SETTINGS_PRESETS || k < 0 || k >= NUM_PRESET_KEYS)
        return NULL;
    return s_presets[k].v[p];
}

int settings_preset_current(void)
{
    for (int p = 0; p < SETTINGS_PRESETS; p++) {
        int k;
        for (k = 0; k < NUM_PRESET_KEYS; k++) {
            int i = find(s_presets[k].key);
            if (i < 0 || _stricmp(s_value[i], s_presets[k].v[p]))
                break;
        }
        if (k == NUM_PRESET_KEYS)
            return p;
    }
    return -1;
}

/* Every value the preset sets, then the file written once. */
int settings_preset_apply(int p)
{
    if (p < 0 || p >= SETTINGS_PRESETS)
        return 0;
    for (int k = 0; k < NUM_PRESET_KEYS; k++) {
        int i = find(s_presets[k].key);
        if (i >= 0)
            strcpy_s(s_value[i], MAX_PATH, s_presets[k].v[p]);
    }
    if (!write_file())
        return 0;
    fprintf(stderr, "[SETTINGS] quality preset %s saved to %s\n",
            s_preset_names[p], s_path);
    fflush(stderr);
    return 1;
}

/* Weak-PC defaults (to-do 203, #22): the preset a first start takes on this
 * PC, -1 = the defaults (High). why: what decided it, for the log. A PC that
 * gives the game 4 threads or fewer (the process's affinity, so a test can
 * hold the game to fewer), or whose main graphics card (the high-performance
 * chip where Windows 10 1803+ can name it, else DXGI adapter 0: the one the
 * renderer's D3D11CreateDevice(NULL) takes, which a laptop with two chips
 * moves to the fast one for the .exe's NvOptimusEnablement /
 * AmdPowerXpressRequestHighPerformance exports, to-do 205) has under 2 GB of its own
 * video memory (integrated graphics: Intel reports ~128 MB, AMD APUs their
 * shared frame buffer) or is the software renderer, gets Low. The Steam Deck
 * (AMD 1002:163F LCD, 1002:1435 OLED) gets Medium (60 fps; user 2026-11-18,
 * was Low since 2026-11-11), named in the line; that rule wins over the others.
 * Returns the preset's index (0 Low, 1 Medium). RECOMP_WEAK_PC=1 / 0 forces
 * Low / the defaults (tests). */
#ifndef _WIN32
/* Native Linux: the same rules from what Linux tells. Threads: the process's
 * CPU affinity (so a test can hold the game to fewer, as on Windows). The
 * Steam Deck: its DMI product name (Jupiter = LCD, Galileo = OLED), which
 * also holds over SSH or from a terminal, where SteamDeck=1 is not set.
 * The graphics card's own video memory is not read yet (it comes with the
 * DXVK renderer, piece N3.9): until then only the threads decide Low. */
int settings_first_start_preset(char *why, size_t n)
{
    const char *force = getenv("RECOMP_WEAK_PC");
    char prod[64] = "";
    int threads = 0, deck = 0;
    cpu_set_t set;
    FILE *f;

    if (force && *force) {
        snprintf(why, n, "RECOMP_WEAK_PC=%s", force);
        return strcmp(force, "0") ? 0 : -1;
    }
    if (sched_getaffinity(0, sizeof set, &set) == 0)
        threads = CPU_COUNT(&set);
    if (threads <= 0)
        threads = (int)sysconf(_SC_NPROCESSORS_ONLN);
    f = fopen("/sys/devices/virtual/dmi/id/product_name", "r");
    if (f) {
        if (fgets(prod, sizeof prod, f))
            prod[strcspn(prod, "\r\n")] = 0;
        fclose(f);
    }
    deck = !strcmp(prod, "Jupiter") || !strcmp(prod, "Galileo");
    snprintf(why, n, "%d threads, %s", threads,
             deck ? "Steam Deck" : "graphics card not checked on Linux yet");
    return deck ? 1 : threads <= 4 ? 0 : -1;
}
#else
int settings_first_start_preset(char *why, size_t n)
{
    typedef HRESULT (WINAPI *CreateFactoryFn)(REFIID, void **);
    static const GUID iid_factory1 = { 0x770aae78, 0xf26f, 0x4dba,
        { 0xa8, 0x29, 0x25, 0x3c, 0x83, 0xd1, 0xb3, 0x87 } };
    static const GUID iid_factory6 = { 0xc1b6694f, 0xff09, 0x44a9,
        { 0xb0, 0x3c, 0x77, 0x90, 0x0a, 0x0a, 0x1d, 0x17 } };
    static const GUID iid_adapter1 = { 0x29038f61, 0x3839, 0x4626,
        { 0x91, 0xfd, 0x08, 0x68, 0x79, 0x01, 0x1a, 0x05 } };
    IDXGIFactory6 *fac6 = NULL;
    const char *force = getenv("RECOMP_WEAK_PC");
    DWORD_PTR mask = 0, sys = 0;
    int threads = 0, low = 0, deck = 0;
    char gpu[160] = "graphics card unknown";
    HMODULE dx;
    CreateFactoryFn create;
    IDXGIFactory1 *fac = NULL;
    IDXGIAdapter1 *ad = NULL;

    if (force && *force) {
        snprintf(why, n, "RECOMP_WEAK_PC=%s", force);
        return strcmp(force, "0") ? 0 : -1;
    }
    if (GetProcessAffinityMask(GetCurrentProcess(), &mask, &sys))
        for (; mask; mask &= mask - 1)
            threads++;
    if (threads <= 0)
        threads = (int)GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);

    dx = LoadLibraryA("dxgi.dll");
    create = dx ? (CreateFactoryFn)(void *)GetProcAddress(dx, "CreateDXGIFactory1")
                : NULL;
    if (create && SUCCEEDED(create(&iid_factory1, (void **)&fac)) && fac) {
        /* The fast chip first (a laptop's NVIDIA / AMD one), else adapter 0. */
        if (SUCCEEDED(IDXGIFactory1_QueryInterface(fac, &iid_factory6, (void **)&fac6))
            && fac6) {
            if (FAILED(IDXGIFactory6_EnumAdapterByGpuPreference(fac6, 0,
                    DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, &iid_adapter1, (void **)&ad)))
                ad = NULL;
            IDXGIFactory6_Release(fac6);
        }
        if (ad || IDXGIFactory1_EnumAdapters1(fac, 0, &ad) == S_OK) {
            DXGI_ADAPTER_DESC1 d;
            if (SUCCEEDED(IDXGIAdapter1_GetDesc1(ad, &d))) {
                char name[128];
                double gb = (double)d.DedicatedVideoMemory
                            / (1024.0 * 1024.0 * 1024.0);
                deck = d.VendorId == 0x1002
                       && (d.DeviceId == 0x163F || d.DeviceId == 0x1435);
                WideCharToMultiByte(CP_UTF8, 0, d.Description, -1, name,
                                    sizeof name, NULL, NULL);
                snprintf(gpu, sizeof gpu, "%s%s, %.1f GB video memory",
                         deck ? "Steam Deck: " : "", name, gb);
                if ((d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)
                    || d.DedicatedVideoMemory < (SIZE_T)2048 << 20)
                    low = 1;
            }
            IDXGIAdapter1_Release(ad);
        }
        IDXGIFactory1_Release(fac);
    }
    if (threads <= 4)
        low = 1;
    snprintf(why, n, "%d threads, %s", threads, gpu);
    return deck ? 1 : low ? 0 : -1;
}
#endif /* _WIN32 */

/* The "presets" member of --dump-settings: each preset's name and the
 * values it sets, for the launcher's preset buttons; then "first_start":
 * the preset a new settings.ini takes on this PC (null = the defaults), so
 * a file the launcher writes first gets it too. */
void settings_dump_presets(FILE *f)
{
    char why[256];
    int first = settings_first_start_preset(why, sizeof why);

    fputs("  \"presets\": [\n", f);
    for (int p = 0; p < SETTINGS_PRESETS; p++) {
        fputs("    { \"name\": ", f);
        settings_json_string(f, s_preset_names[p]);
        fputs(", \"values\": {", f);
        for (int k = 0; k < NUM_PRESET_KEYS; k++) {
            fputs(k ? ", " : " ", f);
            settings_json_string(f, s_presets[k].key);
            fputs(": ", f);
            settings_json_string(f, s_presets[k].v[p]);
        }
        fprintf(f, " } }%s\n", p + 1 < SETTINGS_PRESETS ? "," : "");
    }
    fputs("  ],\n  \"first_start\": ", f);
    if (first >= 0) {
        fputs("{ \"preset\": ", f);
        settings_json_string(f, s_preset_names[first]);
        fputs(", \"why\": ", f);
        settings_json_string(f, why);
        fputs(" }", f);
    } else {
        fputs("null", f);
    }
}

/* A quality-preset option with no line in an existing settings.ini (new
 * since the file was written; ambient_occlusion in 0.7.0, to-do 52): the
 * value of the one preset all the file's other preset options match, so a
 * player on Low or Medium keeps that preset and does not get a dearer
 * option switched on by an update. No match, or more than one: the default.
 * The launcher does the same (SettingsViewModel.Reload). */
static void preset_fill_new(const char *seen)
{
    int match = -1, matches = 0;

    for (int p = 0; p < SETTINGS_PRESETS; p++) {
        int ok = 1, any = 0;
        for (int k = 0; k < NUM_PRESET_KEYS && ok; k++) {
            int o = find(s_presets[k].key);
            if (o < 0 || !seen[o])
                continue;
            any = 1;
            ok = !_stricmp(s_value[o], s_presets[k].v[p]);
        }
        if (ok && any) {
            match = p;
            matches++;
        }
    }
    if (matches != 1)
        return;
    for (int k = 0; k < NUM_PRESET_KEYS; k++) {
        int o = find(s_presets[k].key);
        if (o < 0 || seen[o] || !_stricmp(s_value[o], s_presets[k].v[match]))
            continue;
        strcpy_s(s_value[o], MAX_PATH, s_presets[k].v[match]);
        fprintf(stderr, "[SETTINGS] %s: no %s line (new option), the %s "
                "preset's %s\n", s_path, s_presets[k].key,
                s_preset_names[match], s_presets[k].v[match]);
    }
}

void settings_load(const char *save_dir)
{
    char buf[1024], section[64] = "";
    FILE *f;
    int line = 0, old_windowed = 0, mode_seen = 0;
    const char *old_popin = NULL;       /* grass_full_detail, before 0.3.4 */
    int detail_seen = 0;
    char seen[NUM_OPTIONS] = { 0 };     /* the option has a line in the file */
    size_t i;

    /* The Pop-in Fix's old switch (scripts): RECOMP_GRASS_FULL=0 is detail
     * distance original, 1 extended, unless the new one is set too. */
    {
        const char *g = getenv("RECOMP_GRASS_FULL");
        if (g && *g && !getenv("RECOMP_CHARACTER_FOLIAGE_DETAIL"))
            _putenv_s("RECOMP_CHARACTER_FOLIAGE_DETAIL",
                      *g == '0' ? "original" : "extended");
    }
    /* What the environment holds before the file sets anything. */
    for (i = 0; i < NUM_OPTIONS; i++) {
        strcpy_s(s_value[i], MAX_PATH, s_options[i].def);
        s_env_set[i] = s_options[i].env && getenv(s_options[i].env);
    }

    strcpy_s(s_dir, MAX_PATH, save_dir);
    sprintf_s(s_path, MAX_PATH, "%s\\settings.ini", save_dir);
    if (fopen_s(&f, s_path, "r") || !f) {
        /* The save folder itself may not exist yet on a first start. */
        char why[256];
        int first = settings_first_start_preset(why, sizeof why);
        CreateDirectoryA(save_dir, NULL);
        if (first >= 0) {
            for (int k = 0; k < NUM_PRESET_KEYS; k++) {
                int o = find(s_presets[k].key);
                if (o >= 0)
                    strcpy_s(s_value[o], MAX_PATH, s_presets[k].v[first]);
            }
            fprintf(stderr, "[SETTINGS] first start%s (%s): the %s preset\n",
                    first == 0 ? " on a weak PC" : "", why,
                    s_preset_names[first]);
        } else {
            fprintf(stderr, "[SETTINGS] first start (%s): the defaults\n",
                    why);
        }
        if (write_file())
            fprintf(stderr, "[SETTINGS] wrote defaults to %s\n", s_path);
        else
            fprintf(stderr, "[SETTINGS] using defaults\n");
    } else {
        fprintf(stderr, "[SETTINGS] reading %s\n", s_path);
        while (fgets(buf, sizeof(buf), f)) {
            char *s = buf, *eq, *key, where[MAX_PATH + 16];
            int o = -1;
            line++;
            /* Notepad may save a UTF-8 byte order mark. */
            if (line == 1 && !strncmp(s, "\xEF\xBB\xBF", 3))
                s += 3;
            s = trim(s);
            if (!*s || *s == ';' || *s == '#')
                continue;
            if (*s == '[') {
                char *end = strchr(s, ']');
                if (end) {
                    *end = '\0';
                    strncpy_s(section, sizeof(section), trim(s + 1), _TRUNCATE);
                    continue;
                }
            }
            eq = strchr(s, '=');
            if (!eq) {
                fprintf(stderr, "[SETTINGS] %s line %d: not \"key = value\", "
                        "ignored\n", s_path, line);
                continue;
            }
            *eq = '\0';
            key = trim(s);
            if (!_stricmp(section, "binds")) {
                bind_put(key, trim(eq + 1));
                continue;
            }
            if (!_stricmp(section, "texture_packs")) {
                pack_line(key, trim(eq + 1), line);
                continue;
            }
            for (i = 0; i < NUM_OPTIONS; i++)
                if (!_stricmp(s_options[i].section, section)
                        && !_stricmp(s_options[i].key, key))
                    o = (int)i;
            /* The old full screen switch: 0 was a window. */
            if (o < 0 && !_stricmp(section, "display")
                    && !_stricmp(key, "fullscreen")) {
                const char *b = parse_bool(trim(eq + 1));
                old_windowed = b && !strcmp(b, "0");
                continue;
            }
            if (o >= 0 && !strcmp(s_options[o].key, "display_mode"))
                mode_seen = 1;
            /* The Pop-in Fix's switch until 0.3.4 (to-do 219). */
            if (o < 0 && !_stricmp(section, "display")
                    && !_stricmp(key, "grass_full_detail")) {
                old_popin = parse_bool(trim(eq + 1));
                continue;
            }
            if (o >= 0 && !strcmp(s_options[o].key, "character_foliage_detail"))
                detail_seen = 1;
            if (o < 0 && !_stricmp(key, "widescreen")) {
                fprintf(stderr, "[SETTINGS] %s line %d: widescreen is no "
                        "longer an option (render_resolution sets the "
                        "shape), ignored\n", s_path, line);
                continue;
            }
            if (o < 0) {
                fprintf(stderr, "[SETTINGS] %s line %d: unknown option [%s] "
                        "%s, ignored\n", s_path, line, section, key);
                continue;
            }
            sprintf_s(where, sizeof(where), "%s line %d", s_path, line);
            normalize(&s_options[o], trim(eq + 1), s_value[o], where);
            seen[o] = 1;
        }
        fclose(f);
        preset_fill_new(seen);
        if (old_windowed && !mode_seen) {
            int o = find("display_mode");
            strcpy_s(s_value[o], MAX_PATH, "windowed");
            fprintf(stderr, "[SETTINGS] %s: fullscreen = 0 (the old switch) "
                    "read as display_mode = windowed\n", s_path);
        }
        if (old_popin && !detail_seen) {
            int o = find("character_foliage_detail");
            const char *v = old_popin[0] == '0' ? "original" : "extended";
            strcpy_s(s_value[o], MAX_PATH, v);
            fprintf(stderr, "[SETTINGS] %s: grass_full_detail = %s (the Pop-in "
                    "Fix's old switch) read as character_foliage_detail = %s\n",
                    s_path, old_popin, v);
        }
        /* Fast Load on by default from 0.3.4 (to-do 265, user 2026-11-18:
         * once for every player). Every file the game writes holds every
         * option, so one without character_foliage_detail (new in 0.3.4)
         * was written before 0.3.4: its fast_loads = 0 was the old default,
         * read as on. Saved so once anything writes the file (F2 writes it
         * whole; the launcher adds both lines, SettingsViewModel). */
        if (!detail_seen) {
            int o = find("fast_loads");
            if (o >= 0 && strcmp(s_value[o], "1")) {
                strcpy_s(s_value[o], MAX_PATH, "1");
                fprintf(stderr, "[SETTINGS] %s: written before 0.3.4, Fast Load "
                        "switched on (the new default; F2 Fixes turns it off)\n",
                        s_path);
            }
        }
        /* Bullet time's key T from 0.8.1, B before (to-do 60, the user
         * 2026-12-01: once for every player). A file without bat_key (new in
         * 0.8.1) was written before: its bullet_key = b was the old default,
         * read as t, or B would do both cheats. Saved once anything writes
         * the file. */
        {
            int ob = find("bat_key"), ou = find("bullet_key");
            if (ob >= 0 && ou >= 0 && !seen[ob] && seen[ou] && !_stricmp(s_value[ou], "b")) {
                strcpy_s(s_value[ou], MAX_PATH, "t");
                fprintf(stderr, "[SETTINGS] %s: written before 0.8.1, Bullet time's key "
                        "B moved to T (B is Vampire Rat's now; F3 > Shortcuts sets both)\n",
                        s_path);
            }
        }
        /* The controller's own scheme (to-do 369, new on the multiplayer
         * branch): a file without story_pad_scheme had one scheme for both,
         * so the controller keeps the keys' (nobody's controller changes).
         * Saved once anything writes the file. */
        {
            int op = find("story_pad_scheme"), ok = find("story_scheme");
            if (op >= 0 && ok >= 0 && !seen[op]) {
                strcpy_s(s_value[op], MAX_PATH, s_value[ok]);
                fprintf(stderr, "[SETTINGS] %s: no story_pad_scheme line: the controller "
                        "keeps the keys' scheme (%s)\n", s_path, s_value[ok]);
            }
        }
        /* The first-time setup (to-do 320, F1: a returning player sees it once
         * after updating): a file without first_setup was written before the
         * line existed, so its player has played: again. Saved once anything
         * writes the file. */
        {
            int fs = find("first_setup");
            if (fs >= 0 && !seen[fs]) {
                strcpy_s(s_value[fs], MAX_PATH, "again");
                fprintf(stderr, "[SETTINGS] %s: no first_setup line (written before it "
                        "existed): first_setup = again\n", s_path);
            }
        }
    }

    for (i = 0; i < NUM_OPTIONS; i++) {
        strcpy_s(s_started[i], MAX_PATH, s_value[i]);
        apply_env(i);
    }
    for (int k = 0; k < NUM_PRESET_KEYS; k++) {
        int o = find(s_presets[k].key);
        if (o < 0 || _stricmp(s_options[o].def, s_presets[k].v[2]))
            fprintf(stderr, "[SETTINGS] BUG: the High preset's %s is not "
                    "the default\n", s_presets[k].key);
    }
    fprintf(stderr, "[SETTINGS] quality preset: %s\n",
            settings_preset_name(settings_preset_current()));
}

void settings_use_defaults(const char *save_dir)
{
    size_t i;

    strcpy_s(s_dir, MAX_PATH, save_dir);
    sprintf_s(s_path, MAX_PATH, "%s\\settings.ini", save_dir);
    for (i = 0; i < NUM_OPTIONS; i++) {
        strcpy_s(s_value[i], MAX_PATH, s_options[i].def);
        strcpy_s(s_started[i], MAX_PATH, s_options[i].def);
        s_env_set[i] = 0;
    }
}

void settings_json_string(FILE *f, const char *s)
{
    fputc('"', f);
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\')
            fprintf(f, "\\%c", c);
        else if (c == '\n')
            fputs("\\n", f);
        else if (c < 0x20)
            fprintf(f, "\\u%04x", c);
        else
            fputc(c, f);
    }
    fputc('"', f);
}

/* One object per option, in the file's order. comment: the lines written
 * above it in the file, when it has its own. help: the comment it falls
 * under (a key list shares the one above it), its line breaks, which only
 * fit the file's width, turned into spaces. */
void settings_dump_options(FILE *f)
{
    static const char *const kinds[] = {
        "bool", "choice", "resolution", "path", "rect", "number", "key",
        "window",
    };
    const char *help = "";
    size_t i;

    fputs("  \"options\": [\n", f);
    for (i = 0; i < NUM_OPTIONS; i++) {
        const Option *o = &s_options[i];
        char text[2048], *p;

        if (o->comment)
            help = o->comment;
        strcpy_s(text, sizeof(text), help);
        for (p = text; *p; p++)
            if (*p == '\n')
                *p = ' ';
        fputs("    { \"section\": ", f);
        settings_json_string(f, o->section);
        fputs(", \"key\": ", f);
        settings_json_string(f, o->key);
        fprintf(f, ", \"kind\": \"%s\", \"default\": ", kinds[o->kind]);
        settings_json_string(f, o->def);
        if (o->choices) {
            const char *c = o->choices;
            fputs(", \"choices\": [", f);
            while (*c) {
                const char *sp = strchr(c, ' ');
                size_t len = sp ? (size_t)(sp - c) : strlen(c);
                fprintf(f, "%s\"%.*s\"", c == o->choices ? "" : ", ",
                        (int)len, c);
                c += len;
                while (*c == ' ')
                    c++;
            }
            fputc(']', f);
        }
        if (o->kind == OPT_NUM)
            fprintf(f, ", \"min\": %g, \"max\": %g", o->min, o->max);
        if (o->comment) {
            /* As written in the file, for a launcher writing a new one. */
            fputs(", \"comment\": ", f);
            settings_json_string(f, o->comment);
        }
        fputs(", \"help\": ", f);
        settings_json_string(f, text);
        fprintf(f, " }%s\n", i + 1 < NUM_OPTIONS ? "," : "");
    }
    fputs("  ]", f);
}
