/**
 * The F2 settings menu (SPEC 10.1), drawn with Dear ImGui over the game.
 *
 * Two toolkit hooks carry it (fork branch feat/overlay-hooks):
 *
 * - the window's message hook (window thread) turns F2 (menu), the pause
 *   key (P), photo mode (F4; both keys from F3's photo table) and F1 (FPS
 *   counter) on and off and, while the menu is open, takes the keyboard and
 *   mouse and queues them;
 * - the D3D11 back end's overlay hook (executor thread) draws the menu into
 *   the back buffer before each Present. The game keeps running under the
 *   menu. P pauses it, menu or not: the hook asks the back end to hold the
 *   flip, the executor keeps presenting the same frame (with the menu or a
 *   "Paused" label on it) and the game soon waits for the GPU. All ImGui
 *   and D3D11 work happens on the executor thread; the window thread only
 *   fills a locked queue.
 *
 * The pad follows the menu's focus: while the menu has it (on opening, or
 * after a click on it) the pad drives the menu (read here with XInput) and
 * the toolkit blocks it for the game; a click outside the menu gives the
 * pad back to the game, once every button is let go. During a P pause or
 * photo mode the sound stops too unless settings.ini says pause_silence = 0.
 * Photo mode (photo_mode.c) keeps the pad blocked; its corner note (main
 * keys, the last photo's outcome) is drawn here like the pause label, and
 * so is its photo panel (Tab / Start, a third menu, MENU_PHOTO). A photo is
 * the back buffer at the top of the hook, before any ImGui, written as a
 * PNG by a thread of its own (take_shot, write_shot: WIC). The panel's
 * folder buttons run the Windows folder dialog and Explorer on a thread of
 * their own too (folder_job), so the picture keeps drawing.
 *
 * Back + LB on the pad (Back + Black on an Xbox pad) opens F2 as the F2 key
 * does (pad_opens_menu, polled at each present while no menu is up). Back +
 * Start opens a short list of all the menus (to-do 125; since to-do 354 a
 * game-style page, pad_list_page, shown as MENU_GAME); the game never sees that
 * Start (pad_filter in recomp_manual.c).
 *
 * Report Bug (to-do 12, SPEC 9.2; F10 = F3's report_key, caught in the
 * window hook with its key-up, or F2's "Report Bug..." button) is a menu of
 * its own, MENU_REPORT: the picture of that moment grabbed as a photo is,
 * the game frozen as under P, a description and Create Report, the zip
 * written by bug_report.c on a thread of its own, then Open Folder / Open
 * GitHub Issue (build_report and the jobs above it).
 *
 * The cheat menu (to-do 22, SPEC 10.3; since to-do 355 a game-style page,
 * cheat_menu.c): F8 = F3's cheats_key once its unlock code was entered
 * (cheats.c), Back + Start's list, or the Debug menu's button.
 *
 * With --debug only (to-do 14, SPEC 10.3): the console (MENU_CONSOLE, the key
 * left of 1 by its scan code, any layout; commands in console.c), which takes
 * the keyboard and leaves the pad to the game; a click outside it gives the
 * game the keyboard and mouse too while it stays up (s_console_free), and that
 * key takes them back. And the Debug menu (MENU_DEBUG;
 * F8 = F3's cheats_key): Cheats, level warp, soak test, Rare's debug pages. F1's top level
 * then also shows memory (metrics 2; mem_tick).
 *
 * The menu is a small window, top left by default, that can be moved by
 * its title bar and resized by its edges; where it is goes to settings.ini
 * (menu_window, as parts of the picture) once the mouse lets go.
 *
 * "Close game" at the bottom asks first, then closes the window as its X
 * button does.
 *
 * F3 opens the controls menu instead (one menu at a time; F2 and F3 switch
 * between them): keyboard and mouse on or off, and for single player and
 * multiplayer each the mouse sensitivity and one key per action
 * (controls.c). Clicking an action's key waits for the next key, mouse
 * button or wheel notch; every key is taken then, Esc too, so the question
 * has its own buttons for no key and cancel. Saved and handed to the
 * toolkit at once. While the game is paused, or a menu is open and has the
 * focus, the keyboard and mouse are not the game's (xbox_KbmSetActive); a
 * click outside an open menu gives the keys back to the game, as the pad,
 * but not the mouse (xbox_KbmSetKeysOnly): the pointer stays free for the
 * menu.
 *
 * The FPS counter (F1 steps off / fps / fps + frame times; not in the
 * menu; remembered as fps_counter in settings.ini) sits in the top left
 * corner: the
 * game's own presents per second, then also the average time between them
 * and the longest, over half a second. A held frame
 * (P) is not a present; the count starts again after one. Drawn by ImGui
 * after the filter chain, so never filtered.
 *
 * Every change is written to settings.ini at once. The display mode, the
 * render resolution and render scale (xbox_SetRenderRes,
 * xbox_SetRenderScale; the back end switches at its next present; the
 * menu shows the size drawn at, xbox_RenderScaleSize), the upscaler
 * (xbox_SetUpscaler), texture filtering (xbox_SetTextureFilter, from the
 * next draw) and the Picture options (anti-aliasing, the sliders and
 * CRT / scanlines: xbox_SetAntiAlias, xbox_SetPicture, xbox_SetSharpen and
 * xbox_SetCrt, the toolkit's
 * filter chain; from the next present, also while paused; the glow slider,
 * conker_SetGlow, scales the game's own glow from its next frame, and
 * cutscene blur, conker_SetCutsceneBlur, likewise; shadow quality,
 * conker_SetShadowRes in shadows.c, from each shadow's next draw; the
 * frame rate, the dip fix, character & foliage detail, fog, screen haze,
 * vignette and screen drops, conker_SetFrameRate, conker_SetDipFix, conker_SetDetailDistance,
 * conker_SetFog, conker_SetUnderwaterFog, conker_SetScreenHaze, conker_SetVignette, conker_SetScreenDrops,
 * conker_SetUnderwaterOverlay, conker_SetPooFix and
 * conker_SetMainMenuSpeed, conker_SetSubmenuSpeed, conker_SetCutsceneSkip
 * and conker_SetSkipHold
 * in recomp_manual.c, from the
 * game's next frame; uncensored text, decensor_set, from the next
 * level that loads) also
 * apply at once; the rest
 * apply at the next start and say so. A slider is saved once let go, not
 * at every step of a drag. The menu's text and spacing follow the picture's height, so a new
 * resolution rebuilds the style and puts the window back where
 * menu_window says. The menu needs the GPU back end: with RECOMP_GPU=sw
 * nothing draws it and F2 does nothing.
 */

#include <windows.h>
#include <d3d11.h>
#include <dxgi1_4.h>
#include <psapi.h>
#include <wincodec.h>
#include <xinput.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <share.h>
#include <stdio.h>
#include <time.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <intrin.h>

#include <deque>
#include <string>
#include <vector>

#include "imgui.h"
#include "imgui_internal.h"         /* ClearActiveID: Report Bug's Esc */
#include "backends/imgui_impl_dx11.h"

#include "settings.h"
#include "touch_filter.h"
#include "cheats.h"
#include "debug_tools.h"
#include "spawn_tour.h"
#include "id_tool.h"                /* the ID Tool (to-do 173) */
#include "wireframe.h"              /* to-do 58: the collision and trigger wireframe over the picture */
#include "speedrun.h"
#include "warp.h"
#include "edit_save.h"
#include "console.h"
#include "controls.h"
#include "chords.h"
#include "pad_binds.h"
#include "photo_mode.h"
#include "decensor.h"
#include "precompile.h"
#include "bug_report.h"
#include "menu_mouse.h"
#include "mp_options_menu.h"   /* to-do 375 (multiplayer branch) */
#include "hud_colour.h"        /* to-do 545 */
#include "quick_options_page.h"   /* to-do 376 (multiplayer branch) */
#include "dev_logs.h"
#include "gpu_busy.h"
#include "audio_fx.h"               /* Processing (to-do 50, --debug) */
#include "speaker_test.h"           /* to-do 231 (--debug) */
#include "motion_blur.h"            /* to-do 235 */
#include "char_lighting.h"          /* to-do 51 */
#include "water.h"                  /* to-do 55 */
#include "wet_look.h"               /* to-do 526 */
#include "addons.h"                 /* Extras (0.6.0's Recomp Addons) */
#include "swing.h"                  /* Extras: the swing piece */
#include "tex_packs.h"              /* Extras: Texture Packs (to-do 288) */
#include "room_reverb.h"            /* to-do 232 (--debug) */
#include "legacy_cp.h"              /* WM_CHAR's code page (to-do 262) */
#include "ui_text.h"                /* T(), TL(), N_(): the menu language (to-do 229) */
#include "game_page.h"              /* the 1.0.0 menus' game-style pages (to-dos 320-322) */
#include "online_menus.h"           /* the lobby's room code line (to-do 66, multiplayer branch) */
#include "outfit.h"                 /* the Outfits menu (to-do 59) */
#include "photo_pose.h"             /* photo mode's poses (to-do 515) */
#include "photo_pose_list.h"
#include "jukebox.h"                /* the Jukebox (to-do 518) */
#include "game_modes.h"             /* the score line (to-do 465) */
#include "mp_detail.h"              /* Detailed multiplayer characters (to-do 314) */
#include "cheat_menu.h"             /* the cheat menu's page (to-do 355) */
#include "first_setup.h"           /* the setup's camera drags (to-do 351) */
#include "boss_rush.h"              /* the boss rush's timer (to-do 341) */
#include "weapon_select.h"          /* the Weapon Selector's wheel (to-do 192) */
#include "options.h"                /* options_set: F2's apply for those pages */
#include "menu_layout.h"            /* the Debug menu's Boss Rush unlock (to-do 243) */
#include "mp_keys.h"                /* to-do 368: the keys used last (mp_keys_kbm_seen) */
#include "voice_chat.h"             /* to-do 429 */
#include "text_chat.h"              /* to-do 428 */
#include "votes.h"                  /* to-do 430 */
#include "match_awards.h"           /* to-do 510 */

extern "C" {
void xbox_KbmSetActive(int on);
void xbox_KbmSetKeysOnly(int on);
void xbox_KbmWheel(int notches);      /* the console's wheel (to-do 63's tests) */
int xbox_KbmWantsMouse(void);
typedef int (*xbox_GpuOverlayFn)(void *dev, void *ctx, void *back_rtv,
                                 unsigned w, unsigned h);
void xbox_SetGpuOverlay(xbox_GpuOverlayFn fn);
typedef int (*xbox_WindowMessageHook)(void *hwnd, unsigned msg, uintptr_t w,
                                      intptr_t l, intptr_t *result);
void xbox_SetWindowMessageHook(xbox_WindowMessageHook hook);
void xbox_FramebufferWindowSetDisplayMode(int mode);
int xbox_FramebufferWindowGpuViewRect(int *x, int *y, int *w, int *h);
void xbox_InputSetBlocked(int on);
int xbox_InputFirstHostPad(void);
DWORD xbox_InputHostPadRead(DWORD slot, XINPUT_STATE *st);
#define XBOX_INPUT_HOST_PADS 8      /* xinput_xbox.h: 4 XInput, 4 PlayStation */
void xbox_InputSetBackgroundPads(int on);
void xbox_ApuSetPaused(int on);
int xbox_SetRenderRes(unsigned w, unsigned h);
int xbox_SetTextureFilter(int mode);
void xbox_SetGpuFrameTiming(int on);
double xbox_GpuFrameMs(unsigned *frames);
unsigned long conker_GameThreadId(void);
int xbox_SetPicture(float gamma, float contrast, float saturation);
int xbox_SetBlackLevel(float percent);
int xbox_SetSharpen(float percent);
int xbox_SetAntiAlias(int mode);
int xbox_SetRenderScale(int percent);
int xbox_RenderScaleSize(unsigned *w, unsigned *h);
/* To-do 514 (nv2a_draw_d3d11.c). */
int xbox_RenderScaleSizeAt(int percent, unsigned *w, unsigned *h, int *limit);
int xbox_RenderScaleFits(int percent);
int xbox_GrabFrame(unsigned max_w, unsigned max_h,
                   void (*fn)(void *user, const void *bgra, unsigned w, unsigned h, unsigned pitch, const char *why),
                   void *user);
void xbox_GrabCancel(void);
int xbox_SetUpscaler(int mode);
void xbox_PrepareUpscaler(void);
int xbox_SetVsync(int mode);
int xbox_SetCrt(int mode, float strength);
int xbox_SetLook(int look, float strength);  /* to-do 516; 0-6, 0-100 */
int xbox_SetGrain(float percent);
void xbox_SetGrainFrame(unsigned frame);     /* the grain's pattern: the same number, the same grain */
int xbox_SetFringe(float percent);
int xbox_SetColourBlind(int mode, float strength);  /* to-do 494; strength 0-100, below 0: as it is */
int xbox_SetHdr(int mode);
int xbox_SetHdrLevels(float paper, float peak, float stretch);
int xbox_HdrDisplay(float *peak, float *sdr_white);
int xbox_HdrActive(void);
void *xbox_GpuOverlayTarget(void);
void conker_SetGlow(float pct);
void conker_SetScreenShake(float pct);   /* to-do 496 */
int conker_AirMeter(float *left, float *anchor, float *unit_x_share);  /* to-do 493: 1 while the oxygen head shows */
long long conker_SaveIconAge(void);       /* to-do 492: ms since the last save write, -1 none */
void conker_SetSoundChannel(int ch, float pct, int mute);
void conker_SetSoundSolo(int ch);
int conker_SoundSolo(void);
void conker_SetMasterVolume(float pct);
void conker_SetMasterMute(int on);
void conker_SetCutsceneVolume(float pct);
void conker_SetCutsceneBlur(int mode);
void conker_SetShadowRes(unsigned factor);
void conker_SetShadowSoftness(float pct);
void conker_SetFieldOfView(float deg);
float conker_FovAcross(float deg);
void conker_SetSmoothLightmaps(int on);
void conker_SetWorldShadowDepth(float pct);   /* to-do 531 */
void conker_SetFrameRate(int fps);
int conker_TargetFps(void);
void conker_SetDipFix(int on);
void conker_SetMainMenuSpeed(int on);
void conker_SetSubmenuSpeed(int on);
void conker_SetPhys30(int on);
void conker_SetCutsceneSkip(int on);
void conker_SetSkipHold(int on);
float conker_SkipRing(void);
int conker_QuickMatchStarting(void);   /* to-do 240: the quick match's cover is up */
float conker_SkipCover(void);
float conker_LoadCover(void);
int conker_MainMenuBoard(void);
int conker_CheatScreen(void);
int overlay_cheat_keys_free(void);
void conker_SetLoadingScreen(int on);
void conker_SetFastLoads(int on);
int xbox_FramebufferWindowIsFullscreen(void);
int xbox_FramebufferWindowPlacement(int *x, int *y, int *w, int *h,
                                    int *maximized);
void conker_SetDetailDistance(int level);   /* low, original, extended */
void conker_SetMpFullAnim(int on);          /* to-do 65 */
void conker_SetMpKillfeedScale(int pct);    /* to-do 242: 0 = Off */
void conker_SetMpTagScale(int pct);
void conker_SetPopinPart(int part, int on);
void conker_SetParticleDensity(float percent);
void conker_SetFog(int on);
void conker_SetUnderwaterFog(int on);
void conker_SetScreenHaze(int on);
void conker_SetVignette(int on);
void conker_SetScreenDrops(int on);
void conker_SetUnderwaterOverlay(int on);
void conker_SetPooFix(int on);
void xbox_SetMovieStretch(int on);
void xbox_SetMovieUpscale(int on);
void conker_SetCutscene43(int on);
void conker_SetIdleDemo(int on);
void conker_SetUnlockedCamera(int on);
void conker_BulletToggle(void);
void conker_BatToggle(void);            /* to-do 60 */
void conker_InputDisplayState(unsigned short *buttons, unsigned char analog[8],
                              short sticks[4]);
void conker_SetHideHud(int on);
void conker_SetMpHideHud(int on);         /* to-do 480 */
void conker_SetMpHideCrosshair(int on);
void conker_SetHideBubbles(int on);
void conker_SetWideBubbles(int mode);   /* 0 auto, 1 on, 2 off (to-do 53) */
void conker_SetHudShape(int shape);     /* 0 stretched, 1 4:3 (to-do 237) */
void conker_SetBubbleShape(int shape);  /* 0 stretched, 1 4:3 (to-do 237) */
void conker_SetPauseScreen(int shape);  /* 0 stretched, 1 4:3 (to-do 237) */
void conker_SetHudArea(float pct);      /* 0-100 (to-do 237) */
void conker_SetSharpGui(int on);        /* src/tex_packs.c (to-do 53 step 5) */
int conker_HideHud(void);
void conker_StartSoak(void);
int conker_SoakState(void);
void conker_SetDebugPage(int page);
int conker_DebugPage(void);
void overlay_init(void);
}

/* ---- shared between the window thread and the executor -------------------- */

static volatile LONG s_gpu_seen;    /* the overlay hook has run: F2 can work */
static volatile LONG s_place_dirty; /* the game window was moved or resized */
/* Which menu: none, F2's settings, F3's controls or photo mode's panel. */
/* MENU_QUIT: only the quit question, from B / Esc on the main menu's
 * boards (to-do 28). */
/* MENU_REPORT: Report Bug's window (to-do 12; F10 or F2's button). */
/* MENU_DEBUG and MENU_CONSOLE: --debug only (to-do 14). */
/* MENU_GAME: a game-style page of the 1.0.0 menus (game_page.h; to-dos 320-322),
 * since to-dos 354 / 355 also the Back + Start list and the cheat menu. */
enum { MENU_NONE, MENU_SETTINGS, MENU_CONTROLS, MENU_PHOTO, MENU_QUIT,
       MENU_REPORT, MENU_DEBUG, MENU_CONSOLE, MENU_GAME,
       MENU_CHAT,               /* to-do 428: text chat's box: the keys are its own, the pad stays the game's (as
                                   under the console; the user: "Not usable with controller") */
       MENU_KINDS };
static volatile LONG s_want_open;   /* F2/F3 state; the executor follows it */
/* The console's typing line has text: a key that types a letter or digit is
 * that, not the key that closes it (the key left of 1 is 0 on a Hungarian
 * keyboard). The executor sets it. */
static volatile LONG s_console_has_text;
/* The console is up but the game has the keyboard and mouse (a click outside
 * it, user 2026-11-08; ~ takes them back): to the input code, no menu is up.
 * Its window in back-buffer pixels, resize borders included, for that click;
 * the pointer ImGui asks for over it. The executor sets those two. */
static volatile LONG s_console_free;
static volatile LONG s_console_refocus;
static volatile LONG s_console_rect[4];
static volatile LONG s_console_cursor;

static bool console_free(void)
{
    return s_want_open == MENU_CONSOLE && s_console_free;
}

/* The console has the keyboard: what would be a key of ours may be typing. */
static bool console_typing(void)
{
    return s_want_open == MENU_CONSOLE && !s_console_free;
}

static volatile LONG s_keys_to_game; /* a menu is up without the focus: keys
                                      * pass on to the game (executor sets) */

/* The console or a page's on-screen keyboard (the cheat menu's Enter Cheat, the boss
 * rush's name) has the keyboard: a key that makes a letter is typing there, not the
 * key of ours it may also be (P in a code word). */
static bool s_debug_typing;            /* the jukebox's filter has the keys */
static bool s_console_copy;            /* Ctrl+C in the console (to-do 185) */

static void pad_list_open(void);       /* to-do 354: the Back + Start list's page */
static int pad_list_page(void *user, unsigned w, unsigned h);
static bool asking_quit(void);         /* "Do you want to close the game?" is up */

static bool menu_typing(void)
{
    return console_typing() || s_want_open == MENU_CHAT || (s_want_open == MENU_GAME && game_page_typing())
           || (s_want_open == MENU_DEBUG && s_debug_typing);
}

/* A menu asked for by a button or the game, not its own key: opens unless a
 * menu is up. A console the game has the keys under gives way. */
static void open_if_free(LONG which)
{
    if (console_free())
        InterlockedExchange(&s_want_open, which);
    else
        InterlockedCompareExchange(&s_want_open, which, MENU_NONE);
}
static volatile LONG s_want_pause;  /* the pause key's state (P; F4 before
                                     * photo mode), likewise */
static volatile LONG s_pause_asked; /* GetTickCount when it was asked */
static volatile LONG s_want_fps;    /* F1 state (0-3, fps_counter), likewise */
static HWND volatile s_hwnd;        /* the frame window */
/* Setting a key in F3 (executor; the window hook leaves the pause and
 * photo keys alone meanwhile): this set's action, else -1. */
static int s_capture_set = -1;
static volatile int s_capture_idx = -1;
static volatile LONG s_bb_w = 640, s_bb_h = 480;   /* back buffer size */
/* Report Bug (to-do 12): a picture of this moment wanted (taken at the next
 * present, before any ImGui); the window was opened by its key (the
 * description box then takes the typing); a report is being written (the
 * window cannot close). */
static volatile LONG s_report_shot_want;
static volatile LONG s_report_by_key;
static volatile LONG s_report_busy;
/* Which way the window was opened, for its log line and report.txt's "Made:"
 * (a report opened from the Recomp Menu said "F10 in the game", Deck run G7). */
enum { REPORT_FROM_F2, REPORT_FROM_KEY, REPORT_FROM_PAD_MENU };
static volatile LONG s_report_from;

/* Input for ImGui, queued on the window thread. Mouse positions are already
 * in back-buffer pixels. A full queue drops events: nobody types 256 keys
 * in one 16 ms frame. */
struct Event {
    UINT msg;
    WPARAM w;
    LPARAM l;
    float x, y;
};
static CRITICAL_SECTION s_lock;
static Event s_queue[256];
static unsigned s_queue_n;

static void push_event(UINT msg, WPARAM w, LPARAM l, float x, float y)
{
    EnterCriticalSection(&s_lock);
    if (s_queue_n < sizeof(s_queue) / sizeof(s_queue[0]))
        s_queue[s_queue_n++] = Event{msg, w, l, x, y};
    LeaveCriticalSection(&s_lock);
}

/* A mouse position in the frame window's client area, in back-buffer
 * pixels: the swap chain sits on a child view, stretched to it. */
static void to_back_buffer(LPARAM l, float *x, float *y)
{
    int vx, vy, vw, vh;
    float mx = (float)(short)LOWORD(l), my = (float)(short)HIWORD(l);
    if (!xbox_FramebufferWindowGpuViewRect(&vx, &vy, &vw, &vh)) {
        *x = mx;
        *y = my;
        return;
    }
    *x = (mx - vx) * (float)s_bb_w / (float)vw;
    *y = (my - vy) * (float)s_bb_h / (float)vh;
}

/* ---- the pause key -------------------------------------------------------- */

/* To-do 117 (user 2026-11-06): the pause key freezes the game as photo
 * mode does (photo_mode.c enter_pause: the game's own pause flag and sound
 * pause, nothing to catch up on afterwards), only where photo mode can
 * freeze. The old pause held the flip: the game stopped at its next frame,
 * then caught up on up to 1 s of time when it resumed, a jump of a few
 * frames, and a cutscene's sound fell behind its pictures. old_pause (the F8
 * Debug menu, --debug only) brings it back: it pauses everywhere. */
static bool old_pause_on(void)
{
    return settings_debug() && strcmp(settings_get("old_pause"), "0") != 0;
}

static void want_pause(bool on)
{
    if (on)
        InterlockedExchange(&s_pause_asked, (LONG)GetTickCount());
    InterlockedExchange(&s_want_pause, on ? 1 : 0);
}

extern "C" int overlay_pause_wanted(unsigned *age_ms)
{
    if (!s_want_pause || old_pause_on())
        return 0;
    *age_ms = (unsigned)(GetTickCount() - (DWORD)s_pause_asked);
    return 1;
}

extern "C" void overlay_pause_refused(void)
{
    InterlockedExchange(&s_want_pause, 0);
}

/* ---- window thread ---------------------------------------------------------- */

/* No new picture for this long = Report Bug's key means the game froze. */
#define FREEZE_MS 2000
static volatile LONG64 s_last_present;  /* GetTickCount64 at the last hook call */
static int s_report_key_down;           /* the key whose last press the hook took
                                         * (to-do 38: a row's keys or combos) */
/* Key binds (to-do 157, --debug): the bound keys' codes for the window thread, made
 * again on the executor when they change; a press asks the executor to run the
 * key's command (s_bind_hit = its number + 1). */
#define MAX_BIND_VK 48
static volatile LONG s_bind_vk[MAX_BIND_VK], s_bind_n, s_bind_hit, s_binds_dirty = 1;
static volatile LONG s_mark_hit;    /* the mark key was pressed (to-do 168) */
extern "C" void conker_freeze_report(unsigned stale_ms);    /* main.c */

/* A press less than FREEZE_MS after the last picture asks the next picture for
 * the window. If none comes, nothing would ever draw it: this waits for the
 * window to open, and otherwise makes it the freeze path. So any press works,
 * however soon after the picture stopped (user's try 2026-11-08). */
static volatile LONG s_report_watching;
static bool report_window_up(void);

static DWORD WINAPI report_watch_job(void *)
{
    for (;;) {
        ULONGLONG ago;
        Sleep(100);
        if (report_window_up())
            break;                      /* it is up: the game is alive */
        if (s_want_open != MENU_REPORT)
            break;                      /* closed again by the key */
        ago = GetTickCount64() - (ULONGLONG)s_last_present;
        if (ago >= FREEZE_MS) {
            InterlockedCompareExchange(&s_want_open, MENU_NONE, MENU_REPORT);
            conker_freeze_report((unsigned)ago);
            break;
        }
    }
    InterlockedExchange(&s_report_watching, 0);
    return 0;
}

/* Report Bug's key (window thread): opens the window with a picture of
 * this moment, from any menu; closes it again unless a report is being
 * written. */
static void report_key(void)
{
    if (s_want_open == MENU_REPORT) {
        if (!s_report_busy)
            InterlockedCompareExchange(&s_want_open, MENU_NONE, MENU_REPORT);
        return;
    }
    InterlockedExchange(&s_report_by_key, 1);
    InterlockedExchange(&s_report_from, REPORT_FROM_KEY);
    InterlockedExchange(&s_report_shot_want, 1);
    InterlockedExchange(&s_want_open, MENU_REPORT);
    if (!InterlockedExchange(&s_report_watching, 1)) {
        HANDLE t = CreateThread(NULL, 0, report_watch_job, NULL, 0, NULL);
        if (t)
            CloseHandle(t);
        else
            InterlockedExchange(&s_report_watching, 0);
    }
}

/* Does this key message press a hotkey row's keys (to-do 38: up to three,
 * combos)? A plain key or a combo on WM_KEYDOWN; on WM_SYSKEYDOWN with Alt
 * down only an Alt combo (Alt+F4 still closes the window), without Alt a
 * key Windows sends that way (F10). */
static bool hot_press(unsigned m, uintptr_t w, intptr_t l, ControlKeys k)
{
    if (m == WM_KEYDOWN)
        return controls_keys_pressed(CONTROLS_PHOTO, k, (int)w) != 0;
    if (m == WM_SYSKEYDOWN)
        return (HIWORD(l) & KF_ALTDOWN) ? controls_keys_alt_pressed(k, (int)w) != 0
                                        : controls_keys_pressed(CONTROLS_PHOTO, k, (int)w) != 0;
    return false;
}

/* Unlocked Camera's zoom (to-do 41): a wheel notch or key press on F3's
 * "Camera zoom in / out" while single player's keys are on is a notch for
 * the camera (recomp_manual.c). The message goes on to the game's keys, so
 * a key bound to both does both. */
extern "C" void conker_CameraZoomNotch(int notches);

static void cam_zoom_input(unsigned m, uintptr_t w)
{
    ControlKeys zin, zout;
    int input, n = 1;

    if (!controls_cam_zoom(&zin, &zout))
        return;
    if (m == WM_MOUSEWHEEL) {
        int d = GET_WHEEL_DELTA_WPARAM(w);
        input = d > 0 ? 256 : 257;          /* XBOX_KBM_WHEEL_UP / _DOWN */
        n = (d > 0 ? d : -d) / WHEEL_DELTA;
        if (n < 1)
            n = 1;
    } else {
        input = (int)w;
    }
    if (controls_keys_pressed(CONTROLS_STORY, zin, input))
        conker_CameraZoomNotch(n);
    if (controls_keys_pressed(CONTROLS_STORY, zout, input))
        conker_CameraZoomNotch(-n);
}

/* Multiplayer's next / previous weapon on the wheel (to-do 63): a notch on
 * mp_weapon_next / _prev while multiplayer's keys are on is a notch for
 * mp_keys.c (its keys it reads itself). From the window only with the mouse
 * the game's (held in the window, the window in front); the console's wheel
 * (overlay_wheel_as_typed) is a test copy's, without the focus. */
extern "C" void mp_keys_notch(int notches);
extern "C" int xbox_FramebufferInFront(void);
extern "C" int net_rules_networked(void);   /* to-do 490 (net_rules.h) */

static void mp_wheel_input(int delta, bool typed)
{
    int input = delta > 0 ? 256 : 257;      /* XBOX_KBM_WHEEL_UP / _DOWN */
    int n = (delta > 0 ? delta : -delta) / WHEEL_DELTA;

    if (controls_mode() != CONTROLS_MP
        || (!typed && (!xbox_KbmWantsMouse() || !xbox_FramebufferInFront())))
        return;
    if (n < 1)
        n = 1;
    if (controls_keys_pressed(CONTROLS_MP, controls_mp_keys(CONTROLS_MPK_NEXT), input))
        mp_keys_notch(n);
    if (controls_keys_pressed(CONTROLS_MP, controls_mp_keys(CONTROLS_MPK_PREV), input))
        mp_keys_notch(-n);
}

/* The console's wheel (to-do 63's tests): notches as the window takes a
 * wheel message with the mouse held (no photo mode, no menu of ours). */
extern "C" void overlay_wheel_as_typed(int notches)
{
    const int delta = notches * WHEEL_DELTA;
    if (!notches || s_want_open || photo_active())
        return;
    cam_zoom_input(WM_MOUSEWHEEL, (uintptr_t)MAKEWPARAM(0, (WORD)(short)delta));
    mp_wheel_input(delta, true);
    xbox_KbmWheel(notches);
}

/* To-do 270: touch-made mouse messages and Proton's second copy of a tap:
 * touch_filter.c (shared with Report Bug's small window). */

/* To-do 270's check (RECOMP_TOUCH_LOG=1; log only): a [TOUCH] line per mouse
 * message and per touch / pointer message the game window gets, with
 * Windows' own marks of a touch-made mouse message (GetMessageExtraInfo's
 * signature, the input source) and the time since the last one, to see
 * whether Proton passes the marks on, and if not, what else tells a tap;
 * then what touch_filter made of it (touch, dropped). */
static void touch_log(unsigned m, uintptr_t w, intptr_t l, int touch, int drop)
{
    typedef BOOL (WINAPI *SourceFn)(int *src);  /* INPUT_MESSAGE_SOURCE */
    static int on = -1;
    static SourceFn source;
    static LONG last_t;
    static bool have_last;
    static const char *const devs[] = { "unavailable", "keyboard", "mouse", "?",
                                        "touch", "?", "?", "?", "pen" };
    const char *name, *dev, *mark;
    char buf[24];
    int src[2] = { 0, 0 };          /* device type, origin */
    DWORD extra;
    LONG t;

    if (on < 0) {
        const char *e = getenv("RECOMP_TOUCH_LOG");
        on = e && *e && *e != '0';
        if (on) {
            source = (SourceFn)(void *)GetProcAddress(GetModuleHandleA("user32.dll"),
                                                      "GetCurrentInputMessageSource");
            fprintf(stderr, "[TOUCH] log on (GetCurrentInputMessageSource %s)\n",
                    source ? "found" : "missing");
        }
    }
    if (!on)
        return;
    switch (m) {
    case WM_MOUSEMOVE:      name = "move"; break;
    case WM_LBUTTONDOWN:    name = "ldown"; break;
    case WM_LBUTTONUP:      name = "lup"; break;
    case WM_LBUTTONDBLCLK:  name = "ldouble"; break;
    case WM_RBUTTONDOWN:    name = "rdown"; break;
    case WM_RBUTTONUP:      name = "rup"; break;
    case WM_MBUTTONDOWN:    name = "mdown"; break;
    case WM_MBUTTONUP:      name = "mup"; break;
    case WM_MOUSEWHEEL:     name = "wheel"; break;
    case 0x0119:            name = "WM_GESTURE"; break;
    case 0x0240:            name = "WM_TOUCH"; break;
    case 0x0245:            name = "WM_POINTERUPDATE"; break;
    case 0x0246:            name = "WM_POINTERDOWN"; break;
    case 0x0247:            name = "WM_POINTERUP"; break;
    default:
        if (m < 0x0240 || m > 0x024F)
            return;
        snprintf(buf, sizeof buf, "pointer 0x%03X", m);
        name = buf;
        break;
    }
    extra = (DWORD)GetMessageExtraInfo();
    t = GetMessageTime();
    if (source && !source(src))
        src[0] = src[1] = -1;
    if ((extra & 0xFFFFFF00u) == 0xFF515700u)
        mark = (extra & 0x80) ? "marked touch" : "marked pen";
    else
        mark = "unmarked";
    if (src[0] == -1)
        dev = "failed";
    else if (src[0] == 16)
        dev = "touchpad";
    else if (src[0] >= 0 && src[0] <= 8)
        dev = devs[src[0]];
    else
        dev = "?";
    fprintf(stderr, "[TOUCH] %s %d,%d w=0x%llX extra=0x%08lX %s source=%s%s dt=%ld ms%s\n",
            name, (int)(short)LOWORD(l), (int)(short)HIWORD(l),
            (unsigned long long)w, (unsigned long)extra, mark, dev,
            src[1] == 1 ? "/hardware" : src[1] == 2 ? "/injected"
                : src[1] == 4 ? "/system" : "",
            have_last ? (long)(t - last_t) : -1L,
            drop ? " -> dropped" : touch ? " -> touch" : "");
    last_t = t;
    have_last = true;
}

/* To-do 351, the user's follow-up 2026-12-03 ("when you are doing the left click mouse
 * nudge and right click rotate the mouse cursor 1: doesn't move 2: disappears"): the
 * first-time setup's camera drags, as a mouse look. A left or right press right of the
 * setup's page (first_setup_cam_takes) is the camera's: the page never sees it (a right
 * press is not its Back), the pointer is hidden and, while the window is in front, put
 * back where it was pressed after every move, each move's way going to the camera
 * (back-buffer pixels); let go, it shows again on the same spot. A window in the
 * background (a test's posted messages) never moves the real pointer. Window thread. */
static int s_cam_grab;                  /* 0, or the drag's button: 1 left, 2 right */
static bool s_cam_held;                 /* the pointer is held and hidden (the window in front) */
static POINT s_cam_at;                  /* where it was pressed (client pixels) */
static POINT s_cam_last;                /* where the pointer was at the last move (client pixels) */
static float s_cam_way[2];              /* the left drag's way so far (back-buffer pixels) */
static int s_cam_owner;                 /* whose drag: 1 the setup's camera, 2 the Outfits menu's (to-do 59) */

static void cam_grab_end(void)
{
    const int kind = s_cam_grab;
    s_cam_grab = 0;
    if (s_cam_held)
        ReleaseCapture();
    s_cam_held = false;
    if (s_cam_owner == 2)
        outfit_cam_end(kind);
    else
        first_setup_cam_end(kind);
    SetCursor(LoadCursorA(NULL, IDC_ARROW));
}

static int setup_cam_grab(HWND h, unsigned m, intptr_t l, intptr_t *result)
{
    float x, y, x0, y0;

    if (!s_cam_grab) {
        if (m != WM_LBUTTONDOWN && m != WM_RBUTTONDOWN)
            return 0;
        to_back_buffer((LPARAM)l, &x, &y);
        if (first_setup_cam_takes(x, y, m == WM_LBUTTONDOWN ? 1 : 2))
            s_cam_owner = 1;
        else if (outfit_cam_takes(x, y, m == WM_LBUTTONDOWN ? 1 : 2))
            s_cam_owner = 2;            /* to-do 59: right of the Outfits page, the view turns round him */
        else
            return 0;
        s_cam_grab = m == WM_LBUTTONDOWN ? 1 : 2;
        s_cam_at.x = (short)LOWORD(l);
        s_cam_at.y = (short)HIWORD(l);
        s_cam_last = s_cam_at;
        s_cam_way[0] = s_cam_way[1] = 0.0f;
        s_cam_held = GetForegroundWindow() == h;
        if (s_cam_held) {
            SetCapture(h);
            SetCursor(NULL);
        }
        *result = 0;
        return 1;
    }
    switch (m) {
    case WM_MOUSEMOVE: {
        const LONG mx = (short)LOWORD(l), my = (short)HIWORD(l);
        if (mx == s_cam_last.x && my == s_cam_last.y)
            break;                      /* no way moved (our own put-back) */
        to_back_buffer((LPARAM)l, &x, &y);
        to_back_buffer(MAKELPARAM(s_cam_last.x, s_cam_last.y), &x0, &y0);
        s_cam_way[0] += x - x0;
        s_cam_way[1] += y - y0;
        if (s_cam_owner == 2 ? !outfit_cam_drag(s_cam_grab, x - x0, y - y0)
                             : !first_setup_cam_drag(s_cam_grab, s_cam_grab == 1 ? s_cam_way[0] : x - x0,
                                                     s_cam_grab == 1 ? s_cam_way[1] : 0.0f)) {
            cam_grab_end();
            break;
        }
        if (s_cam_held) {
            POINT p = s_cam_at;
            ClientToScreen(h, &p);
            SetCursorPos(p.x, p.y);     /* the move's way taken: back to the press */
            s_cam_last = s_cam_at;
        } else {
            s_cam_last.x = mx;
            s_cam_last.y = my;
        }
        break;
    }
    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
        if ((m == WM_LBUTTONUP) == (s_cam_grab == 1))
            cam_grab_end();
        break;
    case WM_SETCURSOR:
        if (LOWORD(l) != HTCLIENT || !s_cam_held)
            return 0;
        SetCursor(NULL);
        *result = TRUE;
        return 1;
    case WM_KILLFOCUS:
        cam_grab_end();
        return 0;
    case WM_LBUTTONDOWN: case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN: case WM_MBUTTONUP:
        break;                          /* the other buttons wait for the drag's end */
    default:
        return 0;
    }
    *result = 0;
    return 1;
}

/* To-do 428, text chat's keys, on the window's thread: true = the message goes no further.
 * - The key that opens the box (Text Chat's, U; Enter in a match) also makes a letter, and one more for as long as it is
 *   held: neither is typed, and a held Enter does not send at once. (Linux gives no key with a letter, and may bring it a
 *   moment after the key is up: the first one after the opening goes too, unless another key came.)
 * - A key pressed in the box and still held when it closes (the Enter that sent, Esc) is not the game's until it is let
 *   go: its repeats would open the box again, press Ready in the lobby, or open the pause.
 * Keys held when the box opens (walking) are let go for the game by xbox_KbmSetActive, and go on if still held after. */
static bool chat_keys(unsigned m, uintptr_t w, intptr_t l)
{
    static int held_vk, char_vk;        /* the opening key: while it is held; while its letters are to be taken */
    static bool ate;
    static DWORD opened_at;
    static bool boxed[256];
    const bool up = s_want_open == MENU_CHAT, repeat = (l & (1L << 30)) != 0;

    if (m == WM_KILLFOCUS) {
        held_vk = char_vk = 0;
        memset(boxed, 0, sizeof boxed);
        return false;
    }
    if (m == WM_CHAR || m == WM_DEADCHAR) {
        if (!char_vk || (!held_vk && (ate || GetTickCount() - opened_at > 300u)))
            return false;
        ate = true;
        return true;
    }
    if (w >= 256)
        return false;
    if (m == WM_KEYUP || m == WM_SYSKEYUP) {
        boxed[w] = false;
        if ((int)w == held_vk)
            held_vk = 0;
        return false;                   /* on to the game: a key held since before the box is let go there */
    }
    if (m != WM_KEYDOWN && m != WM_SYSKEYDOWN)
        return false;
    if (repeat && ((int)w == held_vk || (boxed[w] && !up)))
        return true;
    if (!repeat)
        char_vk = 0;
    if (up) {
        boxed[w] = true;
        if (w == VK_ESCAPE && !repeat)
            text_chat_cancel();         /* the box closes in drain_events; what was written goes with it */
        return false;
    }
    boxed[w] = false;
    if (m != WM_KEYDOWN || repeat || (s_want_open && !console_free()) || photo_active() || !text_chat_key((int)w))
        return false;
    open_if_free(MENU_CHAT);
    held_vk = char_vk = (int)w;
    ate = false;
    opened_at = GetTickCount();
    return true;
}

static int window_hook(void *hwnd, unsigned m, uintptr_t w, intptr_t l,
                       intptr_t *result)
{
    float x = 0, y = 0;
    int touch, drop = touch_filter(m, &touch);

    touch_log(m, w, l, touch, drop);
    /* To-do 272's check: the window's own focus changes. */
    if ((m == WM_ACTIVATE || m == WM_ACTIVATEAPP || m == WM_SETFOCUS
         || m == WM_KILLFOCUS) && dev_log(DLOG_MENUFOCUS))
        fprintf(stderr, "[MENUFOCUS] window: %s (a menu %s)\n",
                m == WM_ACTIVATE ? (LOWORD(w) == WA_INACTIVE ? "deactivated"
                                    : LOWORD(w) == WA_CLICKACTIVE ? "activated by a click"
                                    : "activated")
                : m == WM_ACTIVATEAPP ? (w ? "app activated" : "app deactivated")
                : m == WM_SETFOCUS ? "keyboard focus in" : "keyboard focus out",
                s_want_open ? "up" : "not up");
    if (drop) {
        *result = 0;
        return 1;
    }

    s_hwnd = (HWND)hwnd;   /* for Close game */
    /* To-do 368: the keys or the mouse used (the multiplayer scheme of the keyboard's
     * player follows the input used last; mp_keys.c). Any press: one in a menu of ours
     * counts too (the controller's next press hands its scheme back at once). */
    if (m == WM_KEYDOWN || m == WM_SYSKEYDOWN || m == WM_LBUTTONDOWN || m == WM_RBUTTONDOWN
        || m == WM_MBUTTONDOWN || m == WM_XBUTTONDOWN || m == WM_MOUSEWHEEL)
        mp_keys_kbm_seen();
    /* --precompile-shaders (precompile.c): no menus and no keys for the
     * game; Esc stops the pass, as closing the window does (the result
     * file says so). F11, Alt+Enter and Alt+F4 stay the window's. */
    if (precompile_on()) {
        *result = 0;
        if (m == WM_CLOSE)
            precompile_stop();
        if (m == WM_KEYDOWN && w == VK_ESCAPE) {
            precompile_stop();
            PostMessageA((HWND)hwnd, WM_CLOSE, 0, 0);
            return 1;
        }
        if ((m == WM_KEYDOWN || m == WM_KEYUP || m == WM_CHAR)
            && w != VK_F11)
            return 1;
        return 0;
    }
    /* To-do 29: the window moved or resized (or maximized) by the player,
     * not full screen's own changes; saved at the next frame. */
    if (m == WM_EXITSIZEMOVE
        || (m == WM_SIZE && (w == SIZE_MAXIMIZED || w == SIZE_RESTORED)
            && !xbox_FramebufferWindowIsFullscreen()))
        InterlockedExchange(&s_place_dirty, 1);
    /* Report Bug's key with no new picture for a while (SPEC 9.2 "Freeze"):
     * nothing would draw a window of ours (and maybe no picture yet at all),
     * so the small one of its own, with where the threads are in the log. */
    {
        ULONGLONG ago = GetTickCount64() - (ULONGLONG)s_last_present;
        ControlKeys rk = controls_hotkeys(PHOTO_REPORT);
        if (hot_press(m, w, l, rk) && ago >= FREEZE_MS) {
            *result = 0;
            s_report_key_down = (int)w;
            if (!(l & (1L << 30)))
                conker_freeze_report((unsigned)ago);
            return 1;
        }
    }
    if (!s_gpu_seen)
        return 0;
    *result = 0;
    /* To-do 351: the setup's camera drags, before the page or the game's menus see
     * the mouse (setup_cam_grab). */
    if (setup_cam_grab((HWND)hwnd, m, l, result))
        return 1;
    *result = 0;
    /* Mouse in menus (to-do 40, menu_mouse.cpp): the pointer over the game's
     * own menus. Keys are only looked at there (they hide the pointer). */
    {
        LRESULT r = 0;
        if (m >= WM_MOUSEFIRST && m <= WM_MOUSELAST && m != WM_MOUSEWHEEL)
            to_back_buffer(l, &x, &y);
        if (m == WM_LBUTTONDOWN && !s_want_open && online_overlay_click(x, y))
            return 1;                   /* to-do 66: "Copy" on the lobby's room code line */
        if (menu_mouse_message((HWND)hwnd, m, w, l, x, y, touch, &r)) {
            *result = r;
            return 1;
        }
    }
    /* The profile name keyboard (to-do 40 step 5d): while it is up, the keys
     * that type are its own (before every letter hotkey: P, Z ...), unless a
     * menu of ours has the keys. */
    if ((!s_want_open || console_free()) && menu_mouse_name_key((HWND)hwnd, m, w, l))
        return 1;
    if (chat_keys(m, w, l))             /* to-do 428 */
        return 1;
    /* To-do 430: 7, 8, 9 and 0 answer a vote while one waits for it; not while something of ours has the keys (the chat box). */
    if (m == WM_KEYDOWN && (!s_want_open || console_free()) && !photo_active()) {
        static int voted_vk;
        if (l & (1L << 30)) {
            if ((int)w == voted_vk)
                return 1;               /* its repeats */
        } else {
            voted_vk = votes_key_down((int)w) ? (int)w : 0;
            if (voted_vk)
                return 1;
        }
    }
    /* Either Ctrl held on the Options screen or the pause menu: the cheat codes
     * (cheats.c, SPEC 10.3), and the game gets none of it. */
    if ((m == WM_KEYDOWN || m == WM_KEYUP || m == WM_SYSKEYDOWN || m == WM_CHAR
         || m == WM_SYSCHAR || m == WM_DEADCHAR || m == WM_KILLFOCUS)
        && cheats_key_message(m, w, l, conker_CheatScreen()
                                       && overlay_cheat_keys_free()))
        return 1;
    /* The console (--debug; to-do 14): the key left of 1, by its scan code,
     * so on any layout. With the typing cursor in the console it closes it;
     * otherwise it opens it, or takes the keys back from the game. The
     * character that key makes is taken too, and a dead key's (^ on a German
     * keyboard) forgotten, or it would land on the next letter typed. Not
     * while a key is being set or over Report Bug's window; with text on the
     * typing line a key that makes a letter or digit types it. */
    if (settings_debug() && ((l >> 16) & 0x1FF) == 0x29
        && !(s_want_open && s_capture_idx >= 0)
        && s_want_open != MENU_REPORT) {
        static bool types;
        if (m == WM_KEYDOWN) {
            UINT c = MapVirtualKeyA((UINT)w, MAPVK_VK_TO_CHAR) & 0x7FFFFFFFu;
            types = console_typing() && s_console_has_text
                    && c < 0x80 && isalnum((int)c);
            if (!types) {
                if (!(l & (1L << 30))) {
                    if (console_typing()) {
                        InterlockedExchange(&s_want_open, MENU_NONE);
                    } else {
                        if (console_free())
                            InterlockedExchange(&s_console_refocus, 1);
                        InterlockedExchange(&s_console_free, 0);
                        InterlockedExchange(&s_want_open, MENU_CONSOLE);
                    }
                }
                return 1;
            }
        } else if (m == WM_DEADCHAR || (m == WM_CHAR && !types)) {
            if (m == WM_DEADCHAR) {
                BYTE keys[256] = { 0 };
                WCHAR out[4];
                ToUnicode(VK_SPACE, MapVirtualKeyA(VK_SPACE, MAPVK_VK_TO_VSC),
                          keys, out, 4, 0);
            }
            return 1;
        }
    }
    /* F2 the settings, F3 the controls; the open one's key closes it. Not
     * over Report Bug's window: it is closed by its own buttons. */
    if ((m == WM_KEYDOWN || m == WM_SYSKEYDOWN) && (w == VK_F2 || w == VK_F3)) {
        LONG which = w == VK_F2 ? MENU_SETTINGS : MENU_CONTROLS;
        if (!(l & (1L << 30)) && s_want_open != MENU_REPORT)  /* not repeat */
            InterlockedExchange(&s_want_open,
                                s_want_open == which ? MENU_NONE : which);
        return 1;
    }
    /* Report Bug's key (F10 by default, F3's photo table; to-do 12). F10
     * is Windows' menu key: it comes as WM_SYSKEYDOWN, and DefWindowProc
     * would turn its key-up into the window's menu loop (SC_KEYMENU), which
     * takes the keys that follow; so the key-up of a press taken here is
     * taken too. Not while a key is being set (the press is the answer),
     * and with the report window up a key that types a character is the
     * description's. */
    {
        ControlKeys rk = controls_hotkeys(PHOTO_REPORT);
        if ((m == WM_KEYUP || m == WM_SYSKEYUP) && s_report_key_down
            && s_report_key_down == (int)w) {
            s_report_key_down = 0;
            return 1;
        }
        if (hot_press(m, w, l, rk)
            && !(s_want_open && s_capture_idx >= 0)
            && !((s_want_open == MENU_REPORT || menu_typing())
                 && MapVirtualKeyA((UINT)w, MAPVK_VK_TO_CHAR) != 0)) {
            s_report_key_down = (int)w;
            if (!(l & (1L << 30)))
                report_key();
            return 1;
        }
    }
    /* One key (F8, F3's photo table; SPEC 10.3): the Debug menu with --debug,
     * the cheat menu in a normal game once unlocked. Not over Report Bug's
     * window, and where keys type a key that types is typing. */
    if (cheats_menu_ok() && hot_press(m, w, l, controls_hotkeys(PHOTO_MENU))
        && !(s_want_open && s_capture_idx >= 0) && s_want_open != MENU_REPORT
        && !(menu_typing()
             && MapVirtualKeyA((UINT)w, MAPVK_VK_TO_CHAR) != 0)) {
        if (!(l & (1L << 30))) {
            if (settings_debug())
                InterlockedExchange(&s_want_open, s_want_open == MENU_DEBUG ? MENU_NONE
                                                                            : MENU_DEBUG);
            /* To-do 355: the cheat menu is a game page. Up: closes; over a menu of
             * ours: in its place; over another page (Outfits, Advanced): nothing (that
             * page has things to put back when it closes, its camera). */
            else if (cheat_menu_up())
                cheat_menu_close();
            else if (s_want_open != MENU_GAME) {
                if (s_want_open && !console_free())
                    InterlockedExchange(&s_want_open, MENU_NONE);
                cheat_menu_open("F8");
            }
        }
        return 1;
    }
    /* Noclip's key (--debug; F3's photo table, default Z). */
    if (settings_debug() && hot_press(m, w, l, controls_hotkeys(PHOTO_NOCLIP))
        && !(s_want_open && s_capture_idx >= 0) && s_want_open != MENU_REPORT
        && !(menu_typing()
             && MapVirtualKeyA((UINT)w, MAPVK_VK_TO_CHAR) != 0)) {
        if (!(l & (1L << 30)))
            conker_NoclipKey();
        return 1;
    }
    /* The mark key (to-do 168, --debug; F3's photo table, default F7): the
     * console's mark, run on the executor (overlay_frame). */
    if (settings_debug() && hot_press(m, w, l, controls_hotkeys(PHOTO_MARK))
        && !(s_want_open && s_capture_idx >= 0) && s_want_open != MENU_REPORT
        && !(menu_typing()
             && MapVirtualKeyA((UINT)w, MAPVK_VK_TO_CHAR) != 0)) {
        if (!(l & (1L << 30)))
            InterlockedExchange(&s_mark_hit, 1);
        return 1;
    }
    /* Bullet time's key (to-do 161; F3's photo table, default T since 0.8.1, B
     * from to-do 184, F7 before): only while the cheat is on, else the key is the
     * game's. Not in photo mode. */
    if (hot_press(m, w, l, controls_hotkeys(PHOTO_BULLET)) && !photo_active()
        && (cheats_active() & CHEAT_BIT(CHEAT_BULLET))
        && !(s_want_open && s_capture_idx >= 0) && s_want_open != MENU_REPORT
        && !menu_typing()) {
        if (!(l & (1L << 30)))
            conker_BulletToggle();
        return 1;
    }
    /* Bat mode's key (to-do 60; F3's photo table, default B): the same rules.
     * Not in photo mode, whose cutscene blur key is B too. */
    if (hot_press(m, w, l, controls_hotkeys(PHOTO_BAT)) && !photo_active()
        && (cheats_active() & CHEAT_BIT(CHEAT_BAT))
        && !(s_want_open && s_capture_idx >= 0) && s_want_open != MENU_REPORT
        && !menu_typing()) {
        if (!(l & (1L << 30)))
            conker_BatToggle();
        return 1;
    }
    /* The Outfits menu's key (to-do 59; F3's Shortcuts, default O): opens it in
     * single player, with no menu of ours up; the key closes it again. Not where O
     * is the game's own (the pause screen's Options, the front end's Y: the user
     * 2026-12-04), not in photo mode. */
    if (hot_press(m, w, l, controls_hotkeys(PHOTO_OUTFIT)) && !photo_active()
        && !(s_want_open && s_capture_idx >= 0) && s_want_open != MENU_REPORT
        && !menu_typing()) {
        const int mode = controls_mode();
        if (outfit_menu_up()) {
            if (!(l & (1L << 30)))
                game_page_close();
            return 1;
        }
        if (!s_want_open && outfit_menu_ok() && mode != CONTROLS_MENU && mode != CONTROLS_PAUSE
            && mode != CONTROLS_MENU_GAME && mode != CONTROLS_MP && mode != CONTROLS_MULE_GUN) {
            if (!(l & (1L << 30)))
                outfit_menu_open("its key");
            return 1;
        }
    }
    /* The Back + Start list's key (to-do 354; the user 2026-12-05: "Can we also make it so
     * this menu can be openeed with M on the keyboard?"; F3's Shortcuts, default M): opens
     * the list as the Recomp Menu chord does, with no menu of ours up (photo mode too); the
     * key closes it again, but not under Close Game's question (as Start / Back). Where keys
     * type, a key that types is typing. */
    if (hot_press(m, w, l, controls_hotkeys(PHOTO_LIST))
        && !(s_want_open && s_capture_idx >= 0) && s_want_open != MENU_REPORT
        && !(menu_typing() && MapVirtualKeyA((UINT)w, MAPVK_VK_TO_CHAR) != 0)) {
        if (game_page_is(pad_list_page)) {
            if (!(l & (1L << 30)) && !asking_quit()) {
                game_page_close();
                fprintf(stderr, "[OVERLAY] Recomp Menu: closed (its key)\n");
            }
            return 1;
        }
        if (!s_want_open || console_free()) {
            if (!(l & (1L << 30))) {
                pad_list_open();
                fprintf(stderr, "[OVERLAY] its key: the list of menus\n");
            }
            return 1;
        }
    }
    /* Spawns' keys (to-do 474, --debug): the arrows and Page Up / Down while it steps. */
    if (m == WM_KEYDOWN && spawn_tour_on() && !(s_want_open && s_capture_idx >= 0) && s_want_open != MENU_REPORT
        && !menu_typing() && (!s_want_open || console_free()) && spawn_tour_key((int)w))
        return 1;
    /* A key bound to a console command (to-do 157, --debug). */
    if (m == WM_KEYDOWN && settings_debug() && !(l & (1L << 30))
        && !(s_want_open && s_capture_idx >= 0) && s_want_open != MENU_REPORT
        && !menu_typing()) {
        for (LONG i = 0; i < s_bind_n; i++)
            if (s_bind_vk[i] == (LONG)w) {
                InterlockedExchange(&s_bind_hit, i + 1);
                return 1;
            }
    }
    /* The pause key (P) and the photo mode key (F4), from F3's photo
     * table, unless a key is being set (the press is the answer) or Report
     * Bug's window is up or the console has the keys (they are letters to
     * type there). WM_SYSKEYDOWN with Alt only for an Alt combo (hot_press):
     * Alt+F4 still closes the window. */
    if (!(s_want_open && s_capture_idx >= 0)
        && s_want_open != MENU_REPORT
        && !(menu_typing()
             && MapVirtualKeyA((UINT)w, MAPVK_VK_TO_CHAR) != 0)
        && (hot_press(m, w, l, controls_hotkeys(PHOTO_PAUSE))
            || hot_press(m, w, l, controls_hotkeys(PHOTO_TOGGLE)))) {
        if (!(l & (1L << 30))) {
            if (hot_press(m, w, l, controls_hotkeys(PHOTO_PAUSE)))
                want_pause(s_want_pause == 0);
            else
                photo_request_toggle();
        }
        return 1;
    }
    /* Esc on the main menu's boards: the quit question (to-do 28). The
     * game never sees this Esc (there it would be B, which does nothing). */
    if (m == WM_KEYDOWN && w == VK_ESCAPE && !s_want_open && !s_want_pause
        && !photo_active() && (conker_MainMenuBoard() || conker_PubWalk())) {  /* to-do 296 */
        if (!(l & (1L << 30)))
            InterlockedCompareExchange(&s_want_open, MENU_QUIT, MENU_NONE);
        return 1;
    }
    /* Off, fps, fps and frame times, what limits, off again. */
    if (m == WM_KEYDOWN && w == VK_F1) {
        if (!(l & (1L << 30)))
            InterlockedExchange(&s_want_fps, (s_want_fps + 1) % 4);
        return 1;
    }
    /* Photo mode's zoom: the wheel kept from the game's keys. */
    if (m == WM_MOUSEWHEEL && (!s_want_open || console_free()) && photo_active()) {
        photo_wheel(GET_WHEEL_DELTA_WPARAM(w));
        return 1;
    }
    if ((m == WM_MOUSEWHEEL || m == WM_KEYDOWN) && !s_want_open && !photo_active())
        cam_zoom_input(m, w);
    if (m == WM_MOUSEWHEEL && !s_want_open && !photo_active())
        mp_wheel_input(GET_WHEEL_DELTA_WPARAM(w), false);
    /* To-do 181: a menu of ours up with the keys the game's (a click back in
     * the game): a key that presses the game's Start (Esc) still reaches the
     * menu, which it closes, but not the game, which it paused. Held back until
     * let go, so its repeats after the menu has closed don't pause either
     * (with the menu focused too: a held Esc's repeats came after it). */
    {
        static bool held_back[256];
        if (w < 256 && held_back[w]) {
            if (m == WM_KEYDOWN || m == WM_SYSKEYDOWN)
                return 1;
            if (m == WM_KEYUP || m == WM_SYSKEYUP)
                held_back[w] = false;   /* the key up goes on as usual */
        }
        if (m == WM_KEYDOWN && w < 256 && overlay_blocks_pause()
            && !(s_want_open && s_capture_idx >= 0)
            && controls_start_key((int)w)) {
            held_back[w] = true;
            push_event(m, w, l, 0, 0);
            return 1;
        }
    }
    /* A console the game has the keys under: everything is the game's. */
    if (!s_want_open || console_free())
        return 0;
    /* A left click outside the console: gameplay again, the console staying
     * up. The keys and mouse change here, not at the next picture, so the
     * window goes on to use this click up as any click that takes the mouse:
     * it doesn't fire or take a photo. */
    if (s_want_open == MENU_CONSOLE && m == WM_LBUTTONDOWN) {
        to_back_buffer(l, &x, &y);
        if (x < (float)s_console_rect[0] || y < (float)s_console_rect[1]
            || x >= (float)s_console_rect[2] || y >= (float)s_console_rect[3]) {
            InterlockedExchange(&s_console_free, 1);
            xbox_KbmSetKeysOnly(0);
            xbox_KbmSetActive(1);
            return 0;
        }
    }

    switch (m) {
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        push_event(m, w, l, 0, 0);
        /* F11, Alt+Enter and Alt+F4 still belong to the window, and every
         * key does when the game has the keys (a click outside the menu). */
        return !(w == VK_F11 || m == WM_SYSKEYDOWN || s_keys_to_game);
    case WM_KEYUP:
    case WM_SYSKEYUP:
        /* Passed on as well, so a key held when the menu opened is not left
         * down in the game's keyboard state. */
        push_event(m, w, l, 0, 0);
        return 0;
    case WM_CHAR:
        push_event(m, w, l, 0, 0);
        return 1;
    case WM_MOUSEMOVE:
    case WM_LBUTTONDOWN: case WM_LBUTTONUP:
    case WM_RBUTTONDOWN: case WM_RBUTTONUP:
    case WM_MBUTTONDOWN: case WM_MBUTTONUP:
        to_back_buffer(l, &x, &y);
        push_event(m, w, l, x, y);
        return 1;
    case WM_MOUSEWHEEL:
        push_event(m, w, l, 0, 0);
        return 1;
    case WM_XBUTTONDOWN: case WM_XBUTTONUP:
        /* For a key being set in the controls menu. */
        push_event(m, w, l, 0, 0);
        *result = TRUE;
        return 1;
    case WM_SETCURSOR:
        /* Full screen hides the pointer; the menu wants it. Over the console's
         * edges it says they can be dragged. */
        if (LOWORD(l) == HTCLIENT) {
            LPCSTR shape = IDC_ARROW;
            if (s_want_open == MENU_CONSOLE)
                switch (s_console_cursor) {
                case ImGuiMouseCursor_TextInput:  shape = IDC_IBEAM; break;
                case ImGuiMouseCursor_ResizeNS:   shape = IDC_SIZENS; break;
                case ImGuiMouseCursor_ResizeEW:   shape = IDC_SIZEWE; break;
                case ImGuiMouseCursor_ResizeNESW: shape = IDC_SIZENESW; break;
                case ImGuiMouseCursor_ResizeNWSE: shape = IDC_SIZENWSE; break;
                }
            SetCursor(LoadCursorA(NULL, shape));
            *result = TRUE;
            return 1;
        }
        return 0;
    case WM_KILLFOCUS:
        push_event(m, w, l, 0, 0);
        return 0;
    }
    return 0;
}

/* ---- executor thread ------------------------------------------------------- */

static bool s_ready;          /* ImGui and its D3D11 objects made */
static bool s_open;           /* a menu is showing */
static int s_menu;            /* which one (MENU_SETTINGS, MENU_CONTROLS) */

static bool report_window_up(void)
{
    return s_open && s_menu == MENU_REPORT;
}
static int s_capture_got = -1;  /* the input pressed for it, once pressed */
static bool s_capture_hover;  /* the mouse was over a button last frame:
                               * a click there is for the button */
static char s_capture_msg[96];  /* why the last key was not taken */
static bool s_capture_cancel;   /* Esc pressed: the question closes, nothing set
                                 * (user 2026-11-14: Esc can't be bound) */
static int s_capture_first;     /* a key held while setting one: alone when let
                                 * go, a combo's hold key when another follows */
static int s_ask_reset = -1;  /* "Reset all ...?" is up for this set */
static bool s_packs_open;     /* Extras' Texture Packs window (to-do 288) is up */
static int s_slot_opts = -1;  /* F3 Slots: this slot's Options window is up */
static int s_goto_slot_opts = -1; /* F3 to open on Slots with this slot's Options */
/* F3 Slots > Chords (to-do 39): the window up, and "press the chord" for one
 * function: feed_pad hands the pad to capture_chord meanwhile. */
static bool s_chords_open;
static int s_chord_capture = -1;    /* the function asked for, -1 none */
static int s_chord_cap_got = -1;    /* the chord pressed, once */
static unsigned s_chord_cap_held;   /* buttons held since all were let go */
static bool s_chord_cap_ready;      /* all let go since the question opened */
static bool s_chord_cap_cancel;     /* B alone: no change */
static char s_chord_msg[160];       /* why the last press was not taken */
static bool s_chords_ask_reset;     /* "Reset all chords?" showing */
/* F3 Controls > Single player's Controller column (controller binds, to-do
 * 39): "press a button" for one action of the scheme shown; feed_pad hands
 * the pad to capture_bind meanwhile. */
static int s_bind_capture = -1;     /* the action asked for (PADB_*), -1 none */
static unsigned s_bind_cap_got;     /* the button pressed, once (0 none) */
static bool s_bind_cap_ready;       /* all let go since the question opened */
static bool s_bind_cap_cancel;      /* Back: no change */
static char s_bind_msg[200];        /* the last change's swap / why it was refused */
static bool s_binds_ask_reset;      /* "Reset the controller buttons?" showing */
static bool s_paused;         /* the pause key: the flip is held */
static bool s_apu_held;       /* the sound is paused with it */
static bool s_pad_menu;       /* the pad drives the menu, not the game */
static bool s_popup_open;     /* a list or question was open last frame */
static bool s_item_active;    /* a slider was held or typed in last frame:
                               * B and Esc are its, not the menu's */
static bool s_ask_quit;       /* "Do you want to close the game?" is up */
static bool asking_quit(void)
{
    return s_ask_quit;
}
/* To-do 272: the question takes no answer in its first QUIT_ARM_SEC, and the
 * menu under it no press in the QUIT_ARM_SEC after its No (ask_quit). On the
 * Steam Deck, with Steam's on-screen keyboard up behind the game, each A also
 * types a Space a frame later: it answered No at once, and after an A on No
 * it pressed Close Game under the question again. */
#define QUIT_ARM_SEC 0.25
static double s_quit_closed_at = -1.0e9;    /* ImGui's time of the last No */
/* To-do 298 (user 2026-11-29): the question from the main menu (MENU_QUIT: the Pub Menu
 * walk's Start / Esc, the boards' B / Esc / right click) is the game's own page
 * (recomp_manual.c qp_*); here only its answer (ask_quit_game). F2's Close game keeps the
 * ImGui question. RECOMP_QUIT_PAGE=0 = the ImGui question there too. */
static bool s_quit_game;            /* this question is the game's page */
static bool s_quit_yes;             /* its cursor on Yes (No first) */
static double s_quit_opened_at;     /* ImGui's time it opened */
static double s_quit_going_at = -1.0;   /* ... its No: fading out until QUIT_ARM_SEC later */
static bool s_report_unfocus; /* Report Bug: Esc / B in the description: the
                               * box lets go of the keys, its text kept */
static bool s_focus;          /* give the menu the focus next frame */
static WORD s_pad_prev;       /* pad buttons last frame, for presses */
static WORD s_pad_latch;      /* held at opening, kept from ImGui until let go */
static bool s_stick_latch;    /* the left stick likewise, until back at rest */
static WORD s_opens_prev;     /* pad_opens_menu: the pad at its last look */
extern "C" void prompt_set_poll(void);     /* prompt_set.c */
extern "C" int prompt_set_file(const char *name, char *out, size_t size);
extern "C" int prompt_set_generation(void);
static int s_tab_step;        /* F2's tabs: LB (-1) or RB (+1) this frame */
static int s_tab_cur;         /* the F2 tab shown */
static LARGE_INTEGER s_last_frame;
static char s_error[160];     /* last save failure, shown in the menu */
static ImVec2 s_win_pos, s_win_size;   /* the menu's window last frame */
static bool s_win_dragged;    /* moved or resized with the mouse down */
static unsigned s_style_h;    /* picture height the style was made for */
static bool s_replace[MENU_KINDS];   /* put a menu window back from settings.ini */
static bool s_held;           /* the last call held the flip: this one
                               * presents the same frame again */
static int s_fps;             /* F1: 0 off, 1 fps, 2 fps and frame times,
                               * 3 also what limits (to-do 204) */
static bool s_fps_restart;    /* start counting afresh at the next present */
static LARGE_INTEGER s_fps_prev, s_fps_t0;
static unsigned s_fps_n;      /* presents since s_fps_t0 */
static double s_fps_max;      /* longest of them, ms */
static bool s_fps_have;       /* the three below are made */
static double s_fps_rate, s_fps_ms, s_fps_long;
static float s_fps_bottom;    /* the label's lower edge, for the pause label */

/* F1 level 3, "what's limiting me" (to-do 204, #22): each frame's time on the
 * game thread (game logic), on the executor thread (graphics translation:
 * this hook's thread) and on the GPU, per fps window. CPU time from the
 * threads' cycle counts, turned into ms by the TSC's rate over the window
 * (some waits spin, so they count waiting for the GPU too, and the two
 * threads overlap: at a 120 fps cap game + graphics read 130 %); GPU time
 * from Windows' GPU usage counter (gpu_busy.c: the 3D engine's busy share
 * times the frame), else the toolkit's first-to-last timestamps of each
 * frame (which count the GPU's idle gaps). */
static bool s_lim_have, s_lim_started;
static double s_lim_game, s_lim_exec, s_lim_gpu;      /* ms a frame */
static double s_lim_span;            /* the timestamps' span, ms a frame */
static double s_lim_busy = -1.0;     /* the GPU's busy share; -1 = none */
static const char *s_lim_verdict, *s_lim_hint;
static HANDLE s_lim_game_h;
static unsigned long s_lim_game_tid;
static ULONG64 s_lim_game_c0, s_lim_exec_c0;
static unsigned __int64 s_lim_tsc0;
static LARGE_INTEGER s_lim_qpc0;
static ULONGLONG s_lim_logged;

/* Automatic resolution (to-do 220, #22; auto_resolution, RECOMP_AUTO_RES):
 * the same measures every half second, also with F1 off, move the render
 * scale between AR_LOWEST and the player's render_scale (s_ar_top). The
 * GPU's work a frame is its busy share from Windows' counter (gpu_busy.c)
 * times the frame. Down when the frame rate is under 95 % of the target
 * (conker_TargetFps) for AR_DOWN_WINDOWS windows and the GPU is busy
 * AR_BUSY_DOWN of the time or more: to the highest step at which the
 * frame, less the GPU work the step saves (scaled by the pixels), fits in
 * AR_DOWN_TO of the budget (1000 / the target fps). Up one step when the
 * frame rate is at the target and the next step's GPU work fits in
 * AR_UP_BELOW of the budget for AR_UP_WAIT windows in a row. Of the CPU
 * threads only one at AR_THREAD_FULL of the frame or more stops a step
 * down: that thread is the limit (user's second check, It's War at 2.5x:
 * six of seven steps down with the graphics thread at 94-97 % didn't make
 * the frame faster; the ones that did had it at 55-72 %, and a frame the
 * GPU holds back left both threads at ~30 %). Their sum is not asked: it
 * counts spinning waits and the threads overlap, so it read 110-160 %
 * both at a 120 fps cap with room to spare and at 4x, 80 fps, where the
 * GPU was the limit (user's first check: the first version waited for it
 * to be under 70 % and never lowered).
 * A scale change remakes the frame's surfaces, so the scale moves seldom:
 * the window after a change is not judged (its first frames rebuild), a
 * step up waits AR_UP_AFTER_DOWN ms after a step down, and a step up that
 * has to be undone soon doubles the wait for the next. A step down after
 * which the frame is not AR_HELPED faster (nor at the target) is undone
 * and steps down stop for AR_BLOCK ms, doubled for each such step in a row
 * up to AR_BLOCK_MAX, or until the next level load: the resolution was not
 * what slowed it (a movie, drawn at the window's size; the CPU). Nothing
 * is judged during a level load and AR_AFTER_LOAD ms after it (its shader
 * builds and uploads stall frames: a 4x -> 1.5x step was taken on one in
 * the first test). Without the counter (Wine) the frame span stands in for
 * the GPU's work (xbox_GpuFrameMs; it counts the GPU's idle gaps, so steps
 * up may not come; the undo rule guards steps down). */
#define AR_LOWEST         50
#define AR_AFTER_LOAD     3000
#define AR_SLOW           1.05       /* frame time over the budget: below
                                        95 % of the target frame rate */
#define AR_BUSY_DOWN      0.80       /* the GPU's busy share for a step down */
#define AR_THREAD_FULL    0.90       /* a CPU thread's share: no step down */
#define AR_DOWN_AT        0.90       /* the frame span of the budget, for a
                                        step down without the counter */
#define AR_DOWN_TO        0.80
#define AR_UP_BELOW       0.70
#define AR_DOWN_WINDOWS   2          /* half seconds in a row */
#define AR_UP_WAIT        6
#define AR_UP_WAIT_MAX    120
#define AR_UP_AFTER_DOWN  5000
#define AR_UP_UNDONE      10000      /* a step down this soon after a step up */
#define AR_HELPED         0.95       /* frame time after a step down, at most */
#define AR_BLOCK          15000
#define AR_BLOCK_MAX      120000
#define AR_CALM           60000      /* no step down this long: waits reset */
static int s_ar = -1;                /* on; -1 = RECOMP_AUTO_RES not read yet */
static int s_ar_top, s_ar_cur;       /* percents; 0 = not started */
static int s_ar_skip, s_ar_hot, s_ar_cool, s_ar_up_wait = AR_UP_WAIT;
static int s_ar_check_from;          /* the step down being checked: its from */
static int s_ar_fails;               /* steps down in a row that didn't help */
static double s_ar_check_ms;         /* and the frame's ms before it */
static ULONGLONG s_ar_down_t, s_ar_up_t, s_ar_block_until, s_ar_quiet_until;
static bool s_ar_timing;             /* xbox_SetGpuFrameTiming as last set */

static ImGuiKey key_from_vk(WPARAM vk)
{
    switch (vk) {
    case VK_TAB:    return ImGuiKey_Tab;
    case VK_LEFT:   return ImGuiKey_LeftArrow;
    case VK_RIGHT:  return ImGuiKey_RightArrow;
    case VK_UP:     return ImGuiKey_UpArrow;
    case VK_DOWN:   return ImGuiKey_DownArrow;
    case VK_PRIOR:  return ImGuiKey_PageUp;
    case VK_NEXT:   return ImGuiKey_PageDown;
    case VK_HOME:   return ImGuiKey_Home;
    case VK_END:    return ImGuiKey_End;
    case VK_SPACE:  return ImGuiKey_Space;
    case VK_RETURN: return ImGuiKey_Enter;
    case VK_ESCAPE: return ImGuiKey_Escape;
    case VK_BACK:   return ImGuiKey_Backspace;
    case VK_DELETE: return ImGuiKey_Delete;
    case VK_SHIFT:  return ImGuiMod_Shift;
    case VK_CONTROL:return ImGuiMod_Ctrl;
    case VK_MENU:   return ImGuiMod_Alt;
    }
    /* Letters and digits: Ctrl+A / C / V / X / Z in a text box (Report
     * Bug's description). */
    if (vk >= 'A' && vk <= 'Z')
        return (ImGuiKey)(ImGuiKey_A + (int)(vk - 'A'));
    if (vk >= '0' && vk <= '9')
        return (ImGuiKey)(ImGuiKey_0 + (int)(vk - '0'));
    return ImGuiKey_None;
}

/* The first connected pad, as the toolkit picks player 1: an Xbox pad
 * (XInput) or a PlayStation pad (SDL3), in XInput's layout either way. */
/* Slot 1's controller only (user 2026-11-07: no other controller may reach
 * the menus, so none can quit the game through them): the host pad behind
 * controller port 0, whatever F3 Slots gave it. Before, the first connected
 * host pad. False with no controller on slot 1 (the menus then take the
 * keyboard and mouse only). */
static bool read_pad(XINPUT_STATE *st)
{
    /* RECOMP_MENU_PAD=<file> (tests, nobody at the pad): the file's hex
     * XInput buttons are slot 1's controller for the menus (0030 = Back +
     * Start, 1000 = A), then optionally the triggers 0-255 ("0000 0 255" =
     * RT) and the sticks, -32768..32767, left x y then right x y (to-do 287:
     * "0000 0 0 0 -30000" = left stick down). */
    static const char *test_file;
    static bool test_looked;
    if (!test_looked) {
        test_file = getenv("RECOMP_MENU_PAD");
        test_looked = true;
    }
    if (test_file) {
        FILE *f;
        unsigned b = 0, lt = 0, rt = 0;
        int s[4] = { 0, 0, 0, 0 };
        memset(st, 0, sizeof(*st));
        f = _fsopen(test_file, "r", _SH_DENYNO);   /* the test writes to it */
        if (f) {
            int n = fscanf_s(f, "%x %u %u %d %d %d %d", &b, &lt, &rt,
                             &s[0], &s[1], &s[2], &s[3]);
            if (n < 1)
                b = 0;
            if (n < 3)
                lt = rt = 0;
            for (int i = n < 3 ? 0 : n - 3; i < 4; i++)
                s[i] = 0;
            fclose(f);
        }
        st->Gamepad.wButtons = (WORD)b;
        st->Gamepad.bLeftTrigger = (BYTE)(lt > 255u ? 255u : lt);
        st->Gamepad.bRightTrigger = (BYTE)(rt > 255u ? 255u : rt);
        for (int i = 0; i < 4; i++) {
            int v = s[i] < -32768 ? -32768 : s[i] > 32767 ? 32767 : s[i];
            (&st->Gamepad.sThumbLX)[i] = (SHORT)v;
        }
        return true;
    }
    int pad = controls_pad_of_port(0);
    if (pad >= 0 && xbox_InputHostPadRead((DWORD)pad, st) == ERROR_SUCCESS)
        return true;
    memset(st, 0, sizeof(*st));
    return false;
}

/* Text about 1/50 of the picture's height, whatever the render size: the
 * back buffer is stretched to the window, so this is the size on screen
 * too (1/34 at first; the user found the menu too big). Made afresh for
 * each height: ScaleAllSizes multiplies what is there. Between frames, so
 * the next NewFrame takes the new font size. */
static void set_style(unsigned h)
{
    float px = (float)h / 50.0f;
    ImGuiStyle style;                 /* the dark colours */

    if (px < 14.0f)
        px = 14.0f;
    style.FontSizeBase = px;
    style.ScaleAllSizes(px / 13.0f);
    style.WindowRounding = px * 0.4f;
    style.FrameRounding = px * 0.2f;
    style.Colors[ImGuiCol_WindowBg].w = 0.75f;   /* the game shows through */
    ImGui::GetStyle() = style;
    s_style_h = h;
    fprintf(stderr, "[OVERLAY] text %.0f px for a picture %u tall\n", px, h);
}

/* To-do 229: the default font (ProggyForever, the menus' look) has the
 * accented letters of French, German, Italian and Spanish but no Japanese
 * and no typographic extras (oe, quotes). Windows' own fonts fill in, read
 * from the Fonts folder (nothing bundled; user 2026-11-17): Segoe UI for
 * any Latin letter the default lacks, Yu Gothic (else Meiryo, MS Gothic)
 * for Japanese. Merged into the default font: ImGui 1.92 draws each glyph
 * from the first font that has it, made on demand, so the big Japanese
 * font costs memory (~14 MB, read once), no start-up time. */
#ifndef _WIN32
/* Native Linux (N3.10): the desktop's fonts through fontconfig instead of
 * Windows' Fonts folder: its sans-serif for the Latin extras, and the
 * sans-serif it picks for Japanese (Noto Sans CJK on SteamOS) when that one
 * has Japanese. */
static void add_system_fonts(ImFontAtlas *atlas)
{
    static const struct { const char *pattern; bool jp; } fonts[] = {
        { "sans-serif", false }, { "sans-serif:lang=ja", true },
    };
    char path[MAX_PATH * 4], last[MAX_PATH * 4] = "";
    bool jp = false;

    for (size_t i = 0; i < sizeof fonts / sizeof *fonts; i++) {
        if (!conker_font_file(fonts[i].pattern, path, sizeof path)
            || (fonts[i].jp && !conker_font_has(fonts[i].pattern, "lang", "ja")))
            continue;
        if (strcmp(path, last) == 0) {          /* one font for both */
            jp |= fonts[i].jp;
            continue;
        }
        ImFontConfig cfg;
        cfg.MergeMode = true;
        cfg.PixelSnapH = true;
        if (atlas->AddFontFromFileTTF(path, 0.0f, &cfg)) {
            fprintf(stderr, "[OVERLAY] font %s merged%s\n", path,
                    fonts[i].jp ? " (Japanese)" : "");
            jp |= fonts[i].jp;
            snprintf(last, sizeof last, "%s", path);
        }
    }
    if (!jp)
        fprintf(stderr, "[OVERLAY] no Japanese font (fontconfig): Japanese menus in English\n");
    ui_text_set_japanese_font(jp);
}
#else
static void add_system_fonts(ImFontAtlas *atlas)
{
    static const struct { const char *file; bool jp; } fonts[] = {
        { "segoeui.ttf", false },
        { "YuGothM.ttc", true }, { "meiryo.ttc", true }, { "msgothic.ttc", true },
    };
    wchar_t wdir[MAX_PATH];
    char dir[MAX_PATH * 3], path[MAX_PATH * 3 + 32];
    UINT n = GetWindowsDirectoryW(wdir, MAX_PATH);
    bool jp = false;

    if (!n || n >= MAX_PATH
        || !WideCharToMultiByte(CP_UTF8, 0, wdir, -1, dir, sizeof dir, NULL, NULL)) {
        ui_text_set_japanese_font(0);
        return;
    }
    for (size_t i = 0; i < sizeof fonts / sizeof *fonts; i++) {
        if (fonts[i].jp && jp)
            continue;
        snprintf(path, sizeof path, "%s\\Fonts\\%s", dir, fonts[i].file);
        if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES)
            continue;
        ImFontConfig cfg;
        cfg.MergeMode = true;
        cfg.PixelSnapH = true;
        if (atlas->AddFontFromFileTTF(path, 0.0f, &cfg)) {
            fprintf(stderr, "[OVERLAY] font %s merged%s\n", fonts[i].file,
                    fonts[i].jp ? " (Japanese)" : "");
            jp |= fonts[i].jp;
        }
    }
    if (!jp)
        fprintf(stderr, "[OVERLAY] no Japanese font in %s\\Fonts: Japanese menus in English\n",
                dir);
    ui_text_set_japanese_font(jp);
}
#endif

/* To-do 291: a font of its own for our "Back" over the main menu's pages, in
 * the look of the game's title font (a fat-face italic): a bold italic serif
 * of Windows' (nothing bundled), the first found. NULL without one (Proton
 * prefixes may lack them): the menu mouse then leans the default font. Latin
 * only; Japanese draws with the default font's merged Japanese one. */
static ImFont *s_title_font;

#ifndef _WIN32
/* Native Linux (N3.10): fontconfig's bold italic serif, when what it picks
 * really is italic. */
static void add_title_font(ImFontAtlas *atlas)
{
    char path[MAX_PATH * 4];
    if (conker_font_file("serif:bold:italic", path, sizeof path)
        && conker_font_has("serif:bold:italic", "style", "Italic")) {
        ImFontConfig cfg;
        if ((s_title_font = atlas->AddFontFromFileTTF(path, 0.0f, &cfg)) != NULL) {
            fprintf(stderr, "[OVERLAY] title font %s\n", path);
            return;
        }
    }
    fprintf(stderr, "[OVERLAY] no bold italic serif font: the menus' Back leans the default font\n");
}
#else
static void add_title_font(ImFontAtlas *atlas)
{
    static const char *const files[] = { "georgiaz.ttf", "palabi.ttf", "timesbi.ttf" };
    wchar_t wdir[MAX_PATH];
    char dir[MAX_PATH * 3], path[MAX_PATH * 3 + 32];
    UINT n = GetWindowsDirectoryW(wdir, MAX_PATH);

    if (!n || n >= MAX_PATH
        || !WideCharToMultiByte(CP_UTF8, 0, wdir, -1, dir, sizeof dir, NULL, NULL))
        return;
    for (size_t i = 0; i < sizeof files / sizeof *files; i++) {
        snprintf(path, sizeof path, "%s\\Fonts\\%s", dir, files[i]);
        if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES)
            continue;
        ImFontConfig cfg;
        if ((s_title_font = atlas->AddFontFromFileTTF(path, 0.0f, &cfg)) != NULL) {
            fprintf(stderr, "[OVERLAY] title font %s\n", files[i]);
            return;
        }
    }
    fprintf(stderr, "[OVERLAY] no bold italic serif font: the menus' Back leans the default font\n");
}
#endif

ImFont *overlay_title_font(void)
{
    return s_title_font;
}

static bool init_imgui(ID3D11Device *dev, ID3D11DeviceContext *ctx,
                       unsigned h)
{
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = NULL;            /* no imgui.ini next to the .exe */
    io.LogFilename = NULL;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard
                    | ImGuiConfigFlags_NavEnableGamepad;
    /* A drag in the window's body is for its widgets, not for moving it. */
    io.ConfigWindowsMoveFromTitleBarOnly = true;
    io.BackendPlatformName = "conker_overlay";
    /* Lets ImGui offer window edges to drag (ConfigWindowsResizeFromEdges);
     * only the console takes that (overlay_draw, the pointer in window_hook). */
    io.BackendFlags |= ImGuiBackendFlags_HasMouseCursors;

    io.Fonts->AddFontDefaultVector();
    add_system_fonts(io.Fonts);
    add_title_font(io.Fonts);         /* after the merges: the default stays font 0 */
    set_style(h);

    if (!ImGui_ImplDX11_Init(dev, ctx)) {
        fprintf(stderr, "[OVERLAY] ImGui D3D11 back end failed; F2 is off\n");
        ImGui::DestroyContext();
        return false;
    }
    fprintf(stderr, "[OVERLAY] ready (ImGui %s)\n", IMGUI_VERSION);
    return true;
}

static void report_begin(void);
static void report_end(void);

/* A menu opened or switched to: MENU_QUIT asks with the game's page (to-do 298). */
static void quit_game_begin(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_QUIT_PAGE");
        on = !(e && *e == '0');
    }
    s_quit_game = s_menu == MENU_QUIT && on;
    s_quit_yes = false;
    s_quit_opened_at = ImGui::GetTime();
    s_quit_going_at = -1.0;
    if (!s_quit_game)
        conker_QuitPageSet(0, 0);
}

static void open_menu(void)
{
    XINPUT_STATE pad;
    read_pad(&pad);
    s_pad_prev = pad.Gamepad.wButtons;   /* a held button is not a press */
    s_pad_latch = pad.Gamepad.wButtons;  /* nor a key down for ImGui */
    s_stick_latch = true;                /* nor a pushed stick a move */
    s_menu = (int)s_want_open;
    /* The console is keyboard only: the pad stays the game's, not even
     * stopped until its buttons are let go. */
    if (s_menu != MENU_CONSOLE && s_menu != MENU_CHAT) {
        xbox_InputSetBlocked(1);
        s_pad_menu = true;
    }
    /* The last menu's last events, still in ImGui's queue (its frames stop
     * when a menu closes): the Esc that closed F2 came out as a nav cancel
     * in Report Bug's first frame and took its box's focus, so F10's typing
     * went nowhere (to-do 318; found on native Linux, seen on Windows too). */
    ImGui::GetIO().ClearEventsQueue();
    ImGui::GetIO().ClearInputKeys();
    ImGui::GetIO().ClearInputMouse();
    s_error[0] = '\0';
    s_focus = true;
    s_open = true;
    s_ask_quit = s_menu == MENU_QUIT;
    quit_game_begin();
    /* ImGui's clock stands while no menu is up: an earlier No's wait
     * (to-do 272) is not this menu's. */
    s_quit_closed_at = -1.0e9;
    s_capture_idx = -1;
    s_ask_reset = -1;
    s_packs_open = false;
    s_slot_opts = -1;
    s_chords_open = false;
    s_chord_capture = -1;
    s_bind_capture = -1;
    s_binds_ask_reset = false;
    fprintf(stderr, "[OVERLAY] opened%s\n",
            s_menu == MENU_CONTROLS ? " (controls)"
            : s_menu == MENU_PHOTO ? " (photo panel)"
            : s_menu == MENU_QUIT ? " (quit question)"
            : s_menu == MENU_DEBUG ? " (Debug menu)"
            : s_menu == MENU_CONSOLE ? " (console)"
            : s_menu == MENU_GAME ? " (game page)"
            : s_menu == MENU_CHAT ? " (text chat)"
            : s_menu == MENU_REPORT ? " (Report Bug)" : "");
    if (s_menu == MENU_REPORT)
        report_begin();
}

/* F3 with F2's menu open, or the other way round: the other menu, as if
 * just opened, the pad staying where it is. */
static void switch_menu(void)
{
    if (s_menu == MENU_REPORT)
        report_end();
    if (s_menu == MENU_GAME && s_want_open != MENU_GAME)
        game_page_closed();
    s_menu = (int)s_want_open;
    s_error[0] = '\0';
    s_focus = true;
    s_ask_quit = s_menu == MENU_QUIT;
    quit_game_begin();
    s_capture_idx = -1;
    s_ask_reset = -1;
    s_packs_open = false;
    s_slot_opts = -1;
    s_chords_open = false;
    s_chord_capture = -1;
    s_bind_capture = -1;
    s_binds_ask_reset = false;
    fprintf(stderr, "[OVERLAY] switched to the %s menu\n",
            s_menu == MENU_CONTROLS ? "controls"
            : s_menu == MENU_PHOTO ? "photo"
            : s_menu == MENU_QUIT ? "quit question"
            : s_menu == MENU_DEBUG ? "Debug"
            : s_menu == MENU_CONSOLE ? "console"
            : s_menu == MENU_GAME ? "game page"
            : s_menu == MENU_REPORT ? "Report Bug" : "settings");
    if (s_menu == MENU_REPORT)
        report_begin();
}

static void close_menu(void)
{
    if (s_open && s_menu == MENU_REPORT)
        report_end();
    if (s_open && s_menu == MENU_GAME)
        game_page_closed();
    s_open = false;
    s_capture_idx = -1;
    if (s_quit_game) {                  /* the game's question fades out (to-do 298) */
        conker_QuitPageSet(0, 0);
        s_quit_game = false;
    }
    InterlockedExchange(&s_want_open, MENU_NONE);
    if (s_pad_menu)
        xbox_InputSetBlocked(photo_frozen() && !photo_freecam_game());   /* photo mode keeps it */
    s_pad_menu = false;
    /* The B that closed this menu is no new press: on the main menu's boards it
     * opened the quit question at once. */
    {
        XINPUT_STATE st;
        read_pad(&st);
        s_opens_prev = st.Gamepad.wButtons;
    }
    fprintf(stderr, "[OVERLAY] closed\n");
}

/* The pad to the menu while it has the focus, else to the game. Buttons
 * held at the switch count as pressed for neither: feed_pad keeps track of
 * them, and the toolkit waits for them to be let go. */
static void pad_to_menu(bool on)
{
    if (on == s_pad_menu)
        return;
    s_pad_menu = on;
    if (on)
        s_stick_latch = true;
    xbox_InputSetBlocked(on || (photo_frozen() && !photo_freecam_game()));   /* photo mode keeps it */
    fprintf(stderr, "[OVERLAY] pad to the %s\n", on ? "menu" : "game");
}

extern "C" int overlay_pad_last(void)
{
    static int force = -2;
    if (force == -2) {
        const char *e = getenv("RECOMP_PUB_PROMPT_PAD");
        force = e && *e ? (*e == '1' ? 1 : 0) : -1;
    }
    return force >= 0 ? force : menu_mouse_pad_last();
}

/* For photo mode (photo_mode.c, game thread): a menu is up, so the pad and
 * keys are the menu's; the menu has the pad (blocked for the game). */
extern "C" int overlay_menu_open(void)
{
    return s_want_open != 0 && !console_free();
}

/* To-do 196 (game thread): the cheat menu is up (the Options page hides under
 * it), and the Options page's Cheats row opens it. */
extern "C" int overlay_cheats_up(void)
{
    return cheat_menu_up();
}

extern "C" void overlay_open_cheats(void)
{
    cheat_menu_open("the game's Options page or pause screen");
}

extern "C" int overlay_pad_menu(void)
{
    return s_pad_menu ? 1 : 0;
}

/* To-do 181 (user 2026-11-10): with a menu up but the keys or the pad the
 * game's (a click back in the game), Esc closed the menu and paused the game
 * too. Our menus keep the game's pause from it; the console (the game's while
 * free) and the photo panel (photo mode's own Esc) don't. */
extern "C" int overlay_blocks_pause(void)
{
    const LONG w = s_want_open;
    return w == MENU_SETTINGS || w == MENU_CONTROLS || w == MENU_DEBUG
           || w == MENU_REPORT
           || w == MENU_QUIT || w == MENU_GAME;
}

/* The game-style pages (game_page.h): opened by a feature on any thread. */
extern "C" int overlay_open_game_page(void)
{
    open_if_free(MENU_GAME);
    return s_want_open == MENU_GAME;
}

extern "C" int overlay_game_page_up(void)
{
    return s_want_open == MENU_GAME;
}

extern "C" void overlay_close_game_page(void)
{
    InterlockedCompareExchange(&s_want_open, MENU_NONE, MENU_GAME);
}

/* From a menu of ours (the Back + Start list, to-do 59): it gives way to the page. */
extern "C" void overlay_switch_game_page(void)
{
    InterlockedExchange(&s_want_open, MENU_GAME);
}

/* Photo mode's panel key (game thread): opens unless a menu is up. */
extern "C" void overlay_photo_panel(void)
{
    open_if_free(MENU_PHOTO);
}

static volatile LONG s_shot_want;   /* take a photo at the next present */
static volatile LONG s_big_on;      /* to-do 514: a big photo's frame is being drawn (big_start .. big_end) */

/* Any thread. The camera and the world hold still meanwhile (photo_mode.c), as under a menu. */
extern "C" int overlay_photo_busy(void)
{
    return s_big_on != 0;
}

extern "C" void overlay_photo_shot(void)
{
    InterlockedExchange(&s_shot_want, 1);
}

/* The pause key, and whether the sound waits with it (pause_silence, which the menu
 * can change during the pause). */
static void follow_pause(void)
{
    /* The flip is held only for the old pause (debug); the new one is a
     * freeze of the game thread's (photo_frozen). */
    bool paused = s_want_pause != 0 && old_pause_on();
    bool hold_apu = (paused || (photo_frozen() && !photo_world_running()))
                    && strcmp(settings_get("pause_silence"), "0") != 0;

    if (paused != s_paused) {
        s_paused = paused;
        fprintf(stderr, "[OVERLAY] game %s\n", paused ? "paused" : "resumed");
    }
    if (hold_apu != s_apu_held) {
        s_apu_held = hold_apu;
        xbox_ApuSetPaused(hold_apu);
    }
}

/* To-do 490 (ConkerBFDReloaded's comfort option, approved 2026-12-21): F2 Display "Pause in the background"
 * (pause_on_focus_loss, off by default: test games run without the focus and would stop themselves). Leaving the
 * window pauses the game and its sound as P does (want_pause, so photo_mode.c decides where it can; pause_silence
 * still decides the sound); coming back goes on. Behind its own flag, as Report Bug's: a pause the player made with
 * P before leaving stays. A load or a movie refuses it (no game frames): asked again once a second while still in
 * the background, so the pause comes right after. Never in multiplayer (photo_mode.c's can_enter refuses a match,
 * net_rules_networked a System Link / online lobby) or while F3's "Control when out of focus" is on (the player
 * drives the game from the pad with another window in front). Run once a present (overlay_draw). */
static bool s_focus_paused;             /* follow_focus asked the pause */
static DWORD s_focus_asked;

extern "C" int overlay_pause_from_focus(void)
{
    return s_focus_paused ? 1 : 0;
}

static void follow_focus(void)
{
    const char *v = settings_live("pause_on_focus_loss");
    const char *pad = settings_live("control_out_of_focus");
    const bool on = v && *v == '1' && !(pad && *pad == '1');

    if (!on || xbox_FramebufferInFront()) {
        if (s_focus_paused) {
            s_focus_paused = false;
            if (s_want_pause)
                want_pause(false);
            fprintf(stderr, "[PAUSE] the window is in front again: the game goes on\n");
        }
        return;
    }
    if (s_focus_paused) {
        if (s_want_pause || photo_frozen())
            return;                     /* paused (or the game thread has not answered yet) */
        s_focus_paused = false;         /* refused (a load, a menu): asked again below */
    }
    if (s_want_pause || photo_frozen() || net_rules_networked() || GetTickCount() - s_focus_asked < 1000u)
        return;                         /* paused already (P, Report Bug, photo mode), or multiplayer */
    s_focus_asked = GetTickCount();
    want_pause(true);
    s_focus_paused = true;
}

static void save(const char *key, const char *value);
static void follow_photo_picture(void);

/* The console's metrics command: the F1 counter's level. */
extern "C" void overlay_set_metrics(int level)
{
    InterlockedExchange(&s_want_fps, level);
}

extern "C" int overlay_metrics(void)
{
    return (int)s_want_fps;
}

/* Automatic resolution (to-do 220): RECOMP_AUTO_RES as settings.ini's
 * auto_resolution set it at start; the F2 box later (ar_switch). */
static bool ar_on(void)
{
    if (s_ar < 0) {
        const char *e = getenv("RECOMP_AUTO_RES");
        s_ar = e && *e && *e != '0';
        if (s_ar) {
            fprintf(stderr, "[AUTORES] on (RECOMP_AUTO_RES)\n");
            /* FSR made now, not at the first step below 1x (~110 ms). */
            xbox_PrepareUpscaler();
        }
    }
    return s_ar == 1;
}

/* The player's render scale: the highest Automatic resolution goes. */
static int ar_top(void)
{
    const char *v = settings_env_override("render_scale")
                    ? getenv("RECOMP_RENDER_SCALE")
                    : settings_get("render_scale");
    int p = v ? atoi(v) : 100;
    return p < 25 ? 100 : p;
}

/* "0.75x", as the F2 menu shows a scale. */
static const char *ar_x(int pct, char *buf, size_t n)
{
    snprintf(buf, n, "%.3gx", pct / 100.0);
    return buf;
}

/* The GPU's frame times are measured for F1's "what limits" and for
 * Automatic resolution; counting starts afresh when they come on. */
static void gpu_timing_follow(void)
{
    bool want = s_fps == 3 || ar_on();

    if (want == s_ar_timing)
        return;
    s_ar_timing = want;
    xbox_SetGpuFrameTiming(want);
    gpu_busy_want(want);
    s_lim_started = false;
    if (!s_fps)
        s_fps_restart = true;
}

/* The scale the frame is drawn at, from the next present. */
static void ar_set(int pct)
{
    if (pct == s_ar_cur || !xbox_SetRenderScale(pct))
        return;
    s_ar_cur = pct;
    s_ar_skip = 1;
    s_ar_hot = s_ar_cool = 0;
}

/* From the top again: switched on, or the render scale changed (the
 * renderer is at the player's scale then). */
static void ar_start(void)
{
    s_ar_top = ar_top();
    s_ar_cur = s_ar_top;
    s_ar_skip = 1;
    s_ar_hot = s_ar_cool = 0;
    s_ar_up_wait = AR_UP_WAIT;
    s_ar_check_from = 0;
    s_ar_block_until = 0;
    s_ar_down_t = s_ar_up_t = 0;
}

/* The F2 box. Off: back to the player's render scale. */
static void ar_switch(bool on)
{
    char a[16], b[16];

    ar_on();
    s_ar = on ? 1 : 0;
    if (on) {
        ar_start();
        xbox_PrepareUpscaler();
        fprintf(stderr, "[AUTORES] on: render scale between %s and %s\n",
                ar_x(AR_LOWEST, a, sizeof a), ar_x(s_ar_top, b, sizeof b));
    } else {
        int top = ar_top();
        if (s_ar_cur && s_ar_cur != top)
            xbox_SetRenderScale(top);
        s_ar_cur = 0;
        fprintf(stderr, "[AUTORES] off: render scale %s\n",
                ar_x(top, a, sizeof a));
    }
    gpu_timing_follow();
}

static const int AR_STEPS[] = {
    50, 67, 75, 100, 125, 150, 200, 250, 300, 400, 500, 600, 700, 800, 900,
    1000,
};
#define AR_NSTEPS ((int)(sizeof(AR_STEPS) / sizeof(AR_STEPS[0])))

/* A half-second window's measures (lim_window): frame_ms between presents,
 * gs / es the game and executor threads' shares of it (logged only), span
 * the timestamps' first-to-last ms a frame over span_n frames read, busy
 * the GPU's busy share from Windows' counter (-1: none). */
static void ar_window(double frame_ms, double gs, double es, double span,
                      unsigned span_n, double busy)
{
    int target = conker_TargetFps(), cur, i;
    double budget = 0.0, r, gpu_ms;
    bool counter = busy >= 0.0, slow = false, gpu_full = false;
    bool thread_full = gs >= AR_THREAD_FULL || es >= AR_THREAD_FULL;
    ULONGLONG now = GetTickCount64();
    const char *why = "steady";
    char a[16], b[16], g[24];

    if (s_big_on) {             /* to-do 514: the scale is the photo's, and this frame no measure */
        s_ar_hot = s_ar_cool = 0;
        return;
    }
    if (!s_ar_cur)
        ar_start();
    cur = s_ar_cur;
    if (counter)
        snprintf(g, sizeof g, "%.0f %% busy", 100.0 * busy);
    else
        snprintf(g, sizeof g, "frame span");
    gpu_ms = counter ? busy * frame_ms : span_n ? span : -1.0;
    if (!target || gpu_ms < 0.0 || frame_ms <= 0.0) {
        s_ar_hot = s_ar_cool = 0;
        why = !target ? "no target frame rate (uncapped, VSync off)"
                      : "no GPU time read";
        goto out;
    }
    budget = 1000.0 / target;
    slow = frame_ms > budget * AR_SLOW;
    gpu_full = counter ? busy >= AR_BUSY_DOWN : gpu_ms >= AR_DOWN_AT * budget;
    if (conker_LevelLoading()) {
        /* A new level: what didn't help before may now (a menu, where the
         * filters at the window's size cost the most, blocked the field
         * for a minute). */
        s_ar_quiet_until = now + AR_AFTER_LOAD;
        s_ar_block_until = 0;
        s_ar_fails = 0;
    }
    if (now < s_ar_quiet_until) {
        s_ar_hot = s_ar_cool = 0;
        why = "loading";
        goto out;
    }
    if (s_ar_skip > 0) {
        s_ar_skip--;
        why = "skipped after a change";
        goto out;
    }

    /* A step down just made: is the frame faster now? */
    if (s_ar_check_from) {
        int from = s_ar_check_from;
        s_ar_check_from = 0;
        if (slow && frame_ms > s_ar_check_ms * AR_HELPED) {
            ULONGLONG len = (ULONGLONG)AR_BLOCK
                            << (s_ar_fails < 4 ? s_ar_fails : 4);
            if (len > AR_BLOCK_MAX)
                len = AR_BLOCK_MAX;
            s_ar_fails++;
            fprintf(stderr, "[AUTORES] %s didn't help (frame %.1f -> %.1f ms):"
                    " back to %s, no step down for %u s\n",
                    ar_x(cur, a, sizeof a), s_ar_check_ms, frame_ms,
                    ar_x(from, b, sizeof b), (unsigned)(len / 1000));
            fflush(stderr);
            s_ar_block_until = now + len;
            ar_set(from);
            return;
        }
        s_ar_fails = 0;
    }

    /* Down: the frame rate under the target with the GPU (nearly) full and
     * no CPU thread full (that one holds the frame back whatever the GPU
     * does). Held at the target nothing needs lowering (and without the
     * counter the span can't be believed there: with VSync a GPU running
     * ahead waits inside it for a back buffer still on screen;
     * architecture gotchas). */
    if (slow && gpu_full && !thread_full && cur > AR_LOWEST) {
        s_ar_cool = 0;
        if (now < s_ar_block_until) {
            why = "over budget, steps down blocked";
        } else if (++s_ar_hot < AR_DOWN_WINDOWS) {
            why = "over budget";
        } else {
            int to = AR_LOWEST;
            for (i = AR_NSTEPS - 1; i >= 0; i--) {
                double left;
                if (AR_STEPS[i] >= cur || AR_STEPS[i] < AR_LOWEST)
                    continue;
                r = (double)AR_STEPS[i] / cur;
                /* The frame less the GPU work the step saves (the CPU
                 * side and the GPU partly take turns); without the
                 * counter the span alone. */
                left = counter ? frame_ms - gpu_ms * (1.0 - r * r)
                               : gpu_ms * r * r;
                if (left <= AR_DOWN_TO * budget) {
                    to = AR_STEPS[i];
                    break;
                }
            }
            /* A step up undone this soon: wait longer before the next. */
            if (s_ar_up_t && now - s_ar_up_t < AR_UP_UNDONE) {
                s_ar_up_wait *= 2;
                if (s_ar_up_wait > AR_UP_WAIT_MAX)
                    s_ar_up_wait = AR_UP_WAIT_MAX;
            }
            fprintf(stderr, "[AUTORES] %s -> %s: frame %.1f ms of %.1f (%d fps),"
                    " GPU %.1f ms (%s); game %.1f, graphics %.1f ms\n",
                    ar_x(cur, a, sizeof a), ar_x(to, b, sizeof b), frame_ms,
                    budget, target, gpu_ms, g, gs * frame_ms, es * frame_ms);
            fflush(stderr);
            s_ar_check_from = cur;
            s_ar_check_ms = frame_ms;
            s_ar_down_t = now;
            ar_set(to);
            return;
        }
        goto out;
    }
    s_ar_hot = 0;

    /* Up one step: at the target, the next step's GPU work, scaled by its
     * pixels, inside AR_UP_BELOW of the budget for s_ar_up_wait windows in
     * a row. Under the target the CPU side holds the frame back, and more
     * pixels could only add to it. */
    if (cur < s_ar_top) {
        int next = s_ar_top;
        for (i = 0; i < AR_NSTEPS; i++)
            if (AR_STEPS[i] > cur) {
                if (AR_STEPS[i] < s_ar_top)
                    next = AR_STEPS[i];
                break;
            }
        r = (double)next / cur;
        if (now - s_ar_down_t < AR_UP_AFTER_DOWN) {
            s_ar_cool = 0;
            why = "stepped down just now";
        } else if (slow) {
            s_ar_cool = 0;
            why = "under the target frame rate";
        } else if (gpu_ms * r * r <= AR_UP_BELOW * budget) {
            if (++s_ar_cool >= s_ar_up_wait) {
                fprintf(stderr, "[AUTORES] %s -> %s: GPU %.1f ms a frame (%s)"
                        " of %.1f (%d fps), room for more\n",
                        ar_x(cur, a, sizeof a), ar_x(next, b, sizeof b),
                        gpu_ms, g, budget, target);
                fflush(stderr);
                s_ar_up_t = now;
                ar_set(next);
                return;
            }
            why = "room for a step up";
        } else {
            s_ar_cool = 0;
            why = "no room for a step up";
        }
    } else if (slow) {
        why = "under the target, the GPU not full";
    }
    if (slow && gpu_full && thread_full)
        why = gs >= AR_THREAD_FULL ? "the game thread full: a lower scale"
                                     " won't help"
                                   : "the graphics thread full: a lower"
                                     " scale won't help";
    else if (slow && gpu_full && cur <= AR_LOWEST)
        why = "at the lowest step";
    /* A minute without a step down: steps up wait as at first again. */
    if (now - s_ar_down_t > AR_CALM)
        s_ar_up_wait = AR_UP_WAIT;
out:
    if (dev_log(DLOG_AUTORES)) {
        fprintf(stderr, "[AUTORES] %.1f fps (target %d, %.1f ms): GPU %.1f ms"
                " (%s; span %.1f ms, %u frames), game %.0f %%, graphics %.0f %%;"
                " scale %s of %s; down %d, up %d/%d; %s\n", frame_ms > 0.0
                ? 1000.0 / frame_ms : 0.0, target, budget, gpu_ms, g, span,
                span_n, 100.0 * gs, 100.0 * es, ar_x(cur, a, sizeof a),
                ar_x(s_ar_top, b, sizeof b), s_ar_hot, s_ar_cool, s_ar_up_wait,
                why);
        fflush(stderr);
    }
}

/* F1: the counter's level, into settings.ini. Counting starts afresh when
 * it comes on. */
static void follow_fps(void)
{
    static const char *const names[] = { "off", "fps", "fps + frame times",
                                         "fps + what limits" };
    int level = (int)s_want_fps;
    char v[2] = { (char)('0' + level), '\0' };

    gpu_timing_follow();
    if (level == s_fps)
        return;
    if (!s_fps) {
        s_fps_restart = true;
        s_fps_have = false;
    }
    s_fps = level;
    gpu_timing_follow();
    s_lim_started = false;
    s_lim_have = false;
    if (strcmp(settings_get("fps_counter"), v))
        save("fps_counter", v);
    fprintf(stderr, "[OVERLAY] fps counter: %s\n", names[level]);
}

/* The game thread's and this thread's cycle counts now; false when the game
 * thread is not known yet or changed (counting starts again). */
static bool lim_sample(ULONG64 *game, ULONG64 *exec)
{
    unsigned long tid = conker_GameThreadId();

    if (tid != s_lim_game_tid) {
        if (s_lim_game_h)
            CloseHandle(s_lim_game_h);
        s_lim_game_h = tid ? OpenThread(THREAD_QUERY_LIMITED_INFORMATION,
                                        FALSE, tid) : NULL;
        s_lim_game_tid = tid;
        s_lim_started = false;
    }
    *game = *exec = 0;
    if (!s_lim_game_h || !QueryThreadCycleTime(s_lim_game_h, game)
        || !QueryThreadCycleTime(GetCurrentThread(), exec))
        return false;
    return true;
}

static void lim_begin(void)
{
    s_lim_started = lim_sample(&s_lim_game_c0, &s_lim_exec_c0);
    s_lim_tsc0 = __rdtsc();
    QueryPerformanceCounter(&s_lim_qpc0);
    xbox_GpuFrameMs(NULL);              /* from now */
    gpu_busy_take();
}

/* An fps window ended: frames presents in it, frame_ms their mean. */
static void lim_window(unsigned frames, double frame_ms)
{
    ULONG64 g, e;
    unsigned __int64 tsc;
    LARGE_INTEGER now, freq;
    unsigned gpu_n;
    int target;
    bool at_target;
    double wall, per_ms, gs, es, us;
    const char *cpu_hint;
    char gb[24];

    if (!s_lim_started || !frames) {
        lim_begin();
        return;
    }
    if (!lim_sample(&g, &e) || !s_lim_started) {
        lim_begin();
        return;
    }
    tsc = __rdtsc();
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    wall = (double)(now.QuadPart - s_lim_qpc0.QuadPart) * 1000.0
         / (double)freq.QuadPart;
    per_ms = wall > 0.0 ? (double)(tsc - s_lim_tsc0) / wall : 0.0;
    if (per_ms <= 0.0) {
        lim_begin();
        return;
    }
    s_lim_game = (double)(g - s_lim_game_c0) / per_ms / frames;
    s_lim_exec = (double)(e - s_lim_exec_c0) / per_ms / frames;
    s_lim_span = xbox_GpuFrameMs(&gpu_n);
    s_lim_busy = gpu_busy_take();
    s_lim_gpu = s_lim_busy >= 0.0 ? s_lim_busy * frame_ms : s_lim_span;
    s_lim_game_c0 = g;
    s_lim_exec_c0 = e;
    s_lim_tsc0 = tsc;
    s_lim_qpc0 = now;

    /* Shares of the frame. Held at the target frame rate nothing limits
     * (the cap or VSync sets the pace), whatever the shares say: the CPU
     * threads' counts include spinning waits and the threads overlap (130 %
     * together at a 120 fps cap with room). Under it, a CPU thread at
     * AR_THREAD_FULL is the limit (It's War, graphics at 94-97 % with the
     * GPU 81-93 % busy: a lower scale didn't make the frame faster); then
     * the GPU busy AR_BUSY_DOWN of the time; then a thread at 85 %, or both
     * together near 100 % (the game waits for the executor at its flushes).
     * Without the counter the span stands in for the GPU, believed only
     * when the CPU side has room (it counts the GPU's idle gaps). */
    target = conker_TargetFps();
    at_target = target && frame_ms <= 1000.0 / target * AR_SLOW;
    gs = s_lim_game / frame_ms;
    es = s_lim_exec / frame_ms;
    us = s_lim_gpu > 0.0 ? s_lim_gpu / frame_ms : 0.0;
    cpu_hint = s_lim_busy >= 0.5
             ? N_("a lower frame rate helps most; a lower resolution a little")
             : N_("a lower resolution won't help; a lower frame rate will");
    if (at_target) {
        s_lim_verdict = N_("nothing (frame rate cap / VSync)");
        s_lim_hint = N_("the PC keeps up with this frame rate");
    } else if (gs >= AR_THREAD_FULL) {
        s_lim_verdict = N_("CPU (game logic)");
        s_lim_hint = N_("a lower resolution won't help; a lower frame rate will");
    } else if (es >= AR_THREAD_FULL) {
        s_lim_verdict = N_("CPU (graphics translation)");
        s_lim_hint = N_("a lower resolution won't help; a lower frame rate will");
    } else if (s_lim_busy >= AR_BUSY_DOWN) {
        s_lim_verdict = N_("GPU");
        s_lim_hint = N_("a lower render scale, resolution or the Low preset helps");
    } else if (gs >= 0.85) {
        s_lim_verdict = N_("CPU (game logic)");
        s_lim_hint = cpu_hint;
    } else if (es >= 0.85) {
        s_lim_verdict = N_("CPU (graphics translation)");
        s_lim_hint = cpu_hint;
    } else if (gs + es >= 0.9) {
        s_lim_verdict = N_("CPU (game and graphics in turn)");
        s_lim_hint = cpu_hint;
    } else if (s_lim_busy < 0.0 && us >= 0.85) {
        s_lim_verdict = N_("GPU");
        s_lim_hint = N_("a lower render scale, resolution or the Low preset helps");
    } else {
        s_lim_verdict = N_("nothing (frame rate cap / VSync)");
        s_lim_hint = N_("the PC keeps up with this frame rate");
    }
    s_lim_have = true;
    if (ar_on())
        ar_window(frame_ms, gs, es, s_lim_span, gpu_n, s_lim_busy);
    if (s_fps == 3 && GetTickCount64() - s_lim_logged >= 10000) {
        s_lim_logged = GetTickCount64();
        if (s_lim_busy >= 0.0)
            snprintf(gb, sizeof gb, "%.0f %% busy", 100.0 * s_lim_busy);
        else
            snprintf(gb, sizeof gb, "no counter");
        fprintf(stderr, "[LIMIT] %.1f fps, frame %.1f ms: game %.1f ms (%.0f %%),"
                " graphics %.1f ms (%.0f %%), GPU %.1f ms (%s; span %.1f ms,"
                " %u frames) -> limited by %s\n", 1000.0 / frame_ms, frame_ms,
                s_lim_game, 100.0 * gs, s_lim_exec, 100.0 * es, s_lim_gpu, gb,
                s_lim_span, gpu_n, s_lim_verdict);
        fflush(stderr);
    }
}

/* Once per call of the hook: fresh is a game present, not a held frame
 * shown again. Every half second the numbers are made from what was
 * counted. */
static void fps_tick(bool fresh)
{
    LARGE_INTEGER now, freq;
    double ms, span;

    if (!s_fps && !ar_on())
        return;
    if (!fresh) {
        s_fps_restart = true;     /* the pause is no frame of the game's */
        return;
    }
    QueryPerformanceCounter(&now);
    if (s_fps_restart) {
        s_fps_restart = false;
        s_fps_prev = s_fps_t0 = now;
        s_fps_n = 0;
        s_fps_max = 0.0;
        if (s_fps == 3 || ar_on())
            lim_begin();
        return;
    }
    QueryPerformanceFrequency(&freq);
    ms = (double)(now.QuadPart - s_fps_prev.QuadPart) * 1000.0
       / (double)freq.QuadPart;
    s_fps_prev = now;
    s_fps_n++;
    if (ms > s_fps_max)
        s_fps_max = ms;
    span = (double)(now.QuadPart - s_fps_t0.QuadPart) * 1000.0
         / (double)freq.QuadPart;
    if (span < 500.0)
        return;
    s_fps_rate = s_fps_n * 1000.0 / span;
    s_fps_ms = span / s_fps_n;
    s_fps_long = s_fps_max;
    s_fps_have = true;
    if (s_fps == 3 || ar_on())
        lim_window(s_fps_n, s_fps_ms);
    s_fps_t0 = now;
    s_fps_n = 0;
    s_fps_max = 0.0;
}

/* metrics 2 with --debug (to-do 14): what the process and the video card hold,
 * twice a second. Zero when a number cannot be had (an old Windows has no
 * IDXGIAdapter3). */
static unsigned s_mem_ram, s_mem_gpu, s_mem_gpu_budget;  /* MB */

static void mem_tick(ID3D11Device *dev)
{
    static IDXGIAdapter3 *adapter;
    static bool looked;
    static DWORD next;
    PROCESS_MEMORY_COUNTERS pmc;
    DXGI_QUERY_VIDEO_MEMORY_INFO info;

    if (GetTickCount() - next > 0x80000000u)
        return;                     /* not yet */
    next = GetTickCount() + 500;
    if (!looked) {
        IDXGIDevice *dx = NULL;
        IDXGIAdapter *a = NULL;
        looked = true;
        if (SUCCEEDED(dev->QueryInterface(__uuidof(IDXGIDevice), (void **)&dx))) {
            if (SUCCEEDED(dx->GetAdapter(&a))) {
                if (FAILED(a->QueryInterface(__uuidof(IDXGIAdapter3),
                                             (void **)&adapter)))
                    adapter = NULL;
                a->Release();
            }
            dx->Release();
        }
    }
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc)))
        s_mem_ram = (unsigned)(pmc.WorkingSetSize >> 20);
    if (adapter && SUCCEEDED(adapter->QueryVideoMemoryInfo(
            0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info))) {
        s_mem_gpu = (unsigned)(info.CurrentUsage >> 20);
        s_mem_gpu_budget = (unsigned)(info.Budget >> 20);
    }
}

/* Queued keyboard and mouse into ImGui. Escape with no list open closes. */
/* ---- to-do 272's check (RECOMP_MENU_FOCUS_LOG=1, console log menufocus) ------
 *
 * Log only: on the Steam Deck the Close Game question once opened behind the
 * Recomp Menu and A pressed Close Game under it, while Steam's on-screen
 * keyboard was up. [MENUFOCUS] lines: what our menus get (keys, pad presses,
 * the window's focus) and, per change, which ImGui window has the focus and
 * the windows' order; [IMGUI] lines: ImGui's own focus, pop-up and
 * navigation events (its debug log, copied after each frame). */
static bool focus_log(void)
{
    return dev_log(DLOG_MENUFOCUS) != 0;
}

static const char *menu_label(int menu)
{
    return menu == MENU_CONTROLS ? "controls" : menu == MENU_PHOTO ? "photo panel"
         : menu == MENU_QUIT ? "quit question" : menu == MENU_DEBUG ? "Debug"
         : menu == MENU_CONSOLE ? "console"
         : menu == MENU_CHAT ? "text chat"
         : menu == MENU_GAME ? "game page" : menu == MENU_REPORT ? "Report Bug"
         : menu == MENU_SETTINGS ? "settings" : "none";
}

/* One of drain_events' events, as the menu gets it (mouse moves left out). */
static void focus_log_event(const Event &e)
{
    switch (e.msg) {
    case WM_KEYDOWN: case WM_SYSKEYDOWN:
        fprintf(stderr, "[MENUFOCUS] key down 0x%02X%s%s\n", (unsigned)e.w,
                e.msg == WM_SYSKEYDOWN ? " (sys)" : "",
                (e.l & (1L << 30)) ? " (repeat)" : "");
        break;
    case WM_KEYUP: case WM_SYSKEYUP:
        fprintf(stderr, "[MENUFOCUS] key up 0x%02X%s\n", (unsigned)e.w,
                e.msg == WM_SYSKEYUP ? " (sys)" : "");
        break;
    case WM_CHAR:
        fprintf(stderr, "[MENUFOCUS] char 0x%X\n", (unsigned)e.w);
        break;
    case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_RBUTTONDOWN:
    case WM_RBUTTONUP: case WM_MBUTTONDOWN: case WM_MBUTTONUP:
        fprintf(stderr, "[MENUFOCUS] mouse %s %s at %.0f,%.0f\n",
                e.msg == WM_LBUTTONDOWN || e.msg == WM_LBUTTONUP ? "left"
                : e.msg == WM_RBUTTONDOWN || e.msg == WM_RBUTTONUP ? "right" : "middle",
                e.msg == WM_LBUTTONDOWN || e.msg == WM_RBUTTONDOWN
                || e.msg == WM_MBUTTONDOWN ? "down" : "up", e.x, e.y);
        break;
    case WM_MOUSEWHEEL:
        fprintf(stderr, "[MENUFOCUS] wheel %d\n", (int)GET_WHEEL_DELTA_WPARAM(e.w));
        break;
    case WM_KILLFOCUS:
        fprintf(stderr, "[MENUFOCUS] focus lost (ImGui told)\n");
        break;
    }
}

/* Before NewFrame: ImGui's debug log on with the switch (its focus, pop-up
 * and navigation events, not to stdout), back to its defaults without. */
static void focus_log_begin(void)
{
    static bool was;
    bool on = focus_log();
    if (on == was)
        return;
    ImGuiContext &g = *ImGui::GetCurrentContext();
    g.DebugLogFlags = on ? ImGuiDebugLogFlags_EventError | ImGuiDebugLogFlags_EventFocus
                           | ImGuiDebugLogFlags_EventPopup | ImGuiDebugLogFlags_EventNav
                         : ImGuiDebugLogFlags_EventError | ImGuiDebugLogFlags_OutputToTTY;
    g.DebugLogBuf.clear();
    g.DebugLogIndex.clear();
    was = on;
}

/* After Render: ImGui's events of this frame, then a line when the focus,
 * the windows' order (back to front, active root windows), the pop-ups or
 * the question changed. */
static void focus_log_end(void)
{
    static char last[768];
    char now[768], order[384] = "", pops[192] = "";
    size_t n = 0;
    ImGuiContext &g = *ImGui::GetCurrentContext();

    if (!focus_log())
        return;
    if (g.DebugLogBuf.size() > 0) {
        const char *p = g.DebugLogBuf.begin(), *end = g.DebugLogBuf.end();
        while (p < end) {
            const char *nl = (const char *)memchr(p, '\n', (size_t)(end - p));
            int len = (int)((nl ? nl : end) - p);
            if (len > 0)
                fprintf(stderr, "[IMGUI] %.*s\n", len, p);
            p += len + 1;
        }
        g.DebugLogBuf.clear();
        g.DebugLogIndex.clear();
    }
    for (ImGuiWindow *w : g.Windows) {
        if (!w->Active || (w->Flags & ImGuiWindowFlags_ChildWindow))
            continue;
        n += (size_t)snprintf(order + n, n < sizeof(order) ? sizeof(order) - n : 0,
                              "%s\"%s\"%s", n ? " < " : "", w->Name,
                              w->Hidden ? " (hidden)" : "");
        if (n >= sizeof(order))
            break;
    }
    n = 0;
    for (ImGuiPopupData &pd : g.OpenPopupStack) {
        n += (size_t)snprintf(pops + n, n < sizeof(pops) ? sizeof(pops) - n : 0,
                              "%s\"%s\"%s", n ? ", " : "",
                              pd.Window ? pd.Window->Name : "(not drawn yet)",
                              pd.Window && (pd.Window->Flags & ImGuiWindowFlags_Modal)
                              ? " modal" : "");
        if (n >= sizeof(pops))
            break;
    }
    snprintf(now, sizeof(now), "menu %s, focus \"%s\" item 0x%08X%s, order %s, "
             "pop-ups [%s], question %s%s%s%s",
             s_open ? menu_label(s_menu) : "none",
             g.NavWindow ? g.NavWindow->Name : "-", (unsigned)g.NavId,
             g.NavCursorVisible ? "" : " (cursor hidden)", order[0] ? order : "-",
             pops, s_ask_quit ? "up" : "no",
             g.NavWindowingTarget ? ", window switching to \"" : "",
             g.NavWindowingTarget ? g.NavWindowingTarget->Name : "",
             g.NavWindowingTarget ? "\"" : "");
    if (strcmp(now, last)) {
        fprintf(stderr, "[MENUFOCUS] frame %d: %s\n", g.FrameCount, now);
        memcpy(last, now, sizeof(last));
    }
}

/* To-do 272: the Close game question's No was QUIT_ARM_SEC ago or less: a
 * new press (A, Space, Enter, a click) is not yet the menu's under it. Only
 * presses: a release always goes through, so nothing stays held. */
static bool quit_just_closed(void)
{
    return ImGui::GetTime() - s_quit_closed_at < QUIT_ARM_SEC;
}

static void drain_events(bool *close)
{
    Event ev[256];
    unsigned n;
    ImGuiIO &io = ImGui::GetIO();

    EnterCriticalSection(&s_lock);
    n = s_queue_n;
    memcpy(ev, s_queue, n * sizeof(Event));
    s_queue_n = 0;
    LeaveCriticalSection(&s_lock);

    for (unsigned i = 0; i < n; i++) {
        const Event &e = ev[i];
        bool down = true;
        if (e.msg != WM_MOUSEMOVE && focus_log())
            focus_log_event(e);
        if ((((e.msg == WM_KEYDOWN || e.msg == WM_SYSKEYDOWN)
              && (e.w == VK_SPACE || e.w == VK_RETURN))
             || e.msg == WM_LBUTTONDOWN || e.msg == WM_RBUTTONDOWN
             || e.msg == WM_MBUTTONDOWN) && quit_just_closed()) {
            fprintf(stderr, "[OVERLAY] Close game question closed %.0f ms ago: "
                    "%s ignored\n", (ImGui::GetTime() - s_quit_closed_at) * 1000.0,
                    e.msg == WM_KEYDOWN || e.msg == WM_SYSKEYDOWN
                    ? (e.w == VK_SPACE ? "Space" : "Enter") : "a click");
            continue;
        }
        /* Setting a key (to-do 38): a key, mouse button or wheel notch, or a
         * combo: hold one, press another. The first one is taken when it is
         * let go with nothing pressed meanwhile; another pressed while it is
         * held makes the combo; a wheel notch is taken at once (alone, or as
         * a combo's second). Esc cancels (user 2026-11-14). Keys go no
         * further (Space or Enter would also press the question's button);
         * the mouse does, so its buttons work. */
        if (s_capture_idx >= 0 && s_capture_got < 0) {
            int got = -1, in = 0, up = 0, was_first = s_capture_first;
            if ((e.msg == WM_KEYDOWN || e.msg == WM_SYSKEYDOWN)
                && !(e.l & (1L << 30))) {
                if (e.w == VK_ESCAPE) {
                    s_capture_cancel = true;
                    s_capture_first = 0;
                    continue;
                }
                if (e.w == VK_F9 || e.w == VK_F11)
                    snprintf(s_capture_msg, sizeof(s_capture_msg),
                             "F1-F3, F9 and F11 are the port's own keys");
                else if (!controls_key_name((int)e.w)[0])
                    snprintf(s_capture_msg, sizeof(s_capture_msg),
                             "That key cannot be used (key code 0x%02X)",
                             (unsigned)e.w);
                else
                    in = (int)e.w;
            } else if (e.msg == WM_KEYUP || e.msg == WM_SYSKEYUP) {
                in = (int)e.w;
                up = 1;
            } else if (!s_capture_hover || s_capture_first) {
                switch (e.msg) {
                case WM_LBUTTONDOWN: in = VK_LBUTTON; break;
                case WM_RBUTTONDOWN: in = VK_RBUTTON; break;
                case WM_MBUTTONDOWN: in = VK_MBUTTON; break;
                case WM_XBUTTONDOWN:
                    in = HIWORD(e.w) == XBUTTON2 ? VK_XBUTTON2 : VK_XBUTTON1;
                    break;
                case WM_LBUTTONUP: in = VK_LBUTTON; up = 1; break;
                case WM_RBUTTONUP: in = VK_RBUTTON; up = 1; break;
                case WM_MBUTTONUP: in = VK_MBUTTON; up = 1; break;
                case WM_XBUTTONUP:
                    in = HIWORD(e.w) == XBUTTON2 ? VK_XBUTTON2 : VK_XBUTTON1;
                    up = 1;
                    break;
                case WM_MOUSEWHEEL:
                    got = GET_WHEEL_DELTA_WPARAM(e.w) > 0 ? 256 : 257;
                    if (s_capture_first)
                        got = CONTROLS_COMBO(s_capture_first, got);
                    s_capture_first = 0;
                    break;
                }
                /* A button pressed over the question's buttons is a click
                 * on them, unless a key is held for a combo. */
                if (!up && in && s_capture_hover && !s_capture_first)
                    in = 0;
            }
            if (in && !up) {
                if (!s_capture_first) {
                    s_capture_first = in;     /* alone or the hold key: wait */
                    s_capture_msg[0] = '\0';
                } else if (in != s_capture_first) {
                    got = CONTROLS_COMBO(s_capture_first, in);
                    s_capture_first = 0;
                }
            } else if (in && up && in == s_capture_first) {
                got = in;
                s_capture_first = 0;
            }
            if (got >= 0 && !controls_bind_ok(got)) {
#ifndef _WIN32
                snprintf(s_capture_msg, sizeof(s_capture_msg),
                         "Alt+Tab and Alt+F4 are the desktop's own");
#else
                snprintf(s_capture_msg, sizeof(s_capture_msg),
                         "Alt+Tab and Alt+F4 are Windows' own");
#endif
                got = -1;
            }
            if (got >= 0) {
                s_capture_got = got;
                continue;           /* the press is the key, nothing else */
            }
            if (in && !(up && in != was_first))
                continue;           /* part of a key being set; another
                                     * button's release is the menu's */
            /* To-do 356: another key's release goes on to the menu too (a
             * release presses nothing): the Enter that opened the question
             * was left held there, and the next Enter did nothing. */
            if (e.msg == WM_KEYDOWN || e.msg == WM_SYSKEYDOWN || e.msg == WM_CHAR)
                continue;
        }
        switch (e.msg) {
        case WM_KEYUP:
        case WM_SYSKEYUP:
            down = false;
            /* fall through */
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN: {
            ImGuiKey k = key_from_vk(e.w);
            /* Ctrl+C in the console copies its selected lines (to-do 185). */
            {
                static bool ctrl;
                if (e.w == VK_CONTROL)
                    ctrl = down;
                if (down && ctrl && e.w == 'C' && s_menu == MENU_CONSOLE)
                    s_console_copy = true;
            }
            /* Not its repeats: an Esc held after cancelling "Set a key"
             * would close the menu. */
            if (e.w == VK_ESCAPE && down && !(e.l & (1L << 30)) && !s_popup_open
                && !s_item_active && s_capture_idx < 0 && !s_quit_game)   /* to-do 298: its No */
                *close = true;
            /* Report Bug: Esc in the description leaves the box with the
             * text kept; ImGui never gets it (its Esc throws away what was
             * typed since the box was clicked). */
            if (s_menu == MENU_REPORT && e.w == VK_ESCAPE) {
                if (down && s_item_active)
                    s_report_unfocus = true;
                break;
            }
            /* Console: Esc closes (above), the typing line kept; ImGui's Esc
             * would throw it away. */
            if (s_menu == MENU_CONSOLE && e.w == VK_ESCAPE)
                break;
            /* The photo panel's own key closes it too (Tab: not ImGui's). */
            if (s_menu == MENU_PHOTO && controls_keys_pressed(CONTROLS_PHOTO,
                    controls_keys(CONTROLS_PHOTO, PHOTO_PANEL), (int)e.w)) {
                if (down && !(e.l & (1L << 30)) && !s_item_active)
                    *close = true;
                break;
            }
            if (k != ImGuiKey_None)
                io.AddKeyEvent(k, down);
            break;
        }
        case WM_CHAR:
            /* The game window is an ANSI one: a character past ASCII comes
             * in the PC's own code page (é is 0xE9 either way, € is not),
             * which CP_ACP no longer is under the UTF-8 manifest. */
            io.AddInputCharacter(conker_wm_char((unsigned)e.w));
            break;
        case WM_MOUSEMOVE:
            io.AddMousePosEvent(e.x, e.y);
            break;
        case WM_LBUTTONDOWN: case WM_LBUTTONUP:
            io.AddMousePosEvent(e.x, e.y);
            io.AddMouseButtonEvent(0, e.msg == WM_LBUTTONDOWN);
            break;
        case WM_RBUTTONDOWN: case WM_RBUTTONUP:
            io.AddMousePosEvent(e.x, e.y);
            io.AddMouseButtonEvent(1, e.msg == WM_RBUTTONDOWN);
            break;
        case WM_MBUTTONDOWN: case WM_MBUTTONUP:
            io.AddMousePosEvent(e.x, e.y);
            io.AddMouseButtonEvent(2, e.msg == WM_MBUTTONDOWN);
            break;
        case WM_MOUSEWHEEL:
            io.AddMouseWheelEvent(0.0f, (float)GET_WHEEL_DELTA_WPARAM(e.w)
                                        / (float)WHEEL_DELTA);
            break;
        case WM_KILLFOCUS:
            io.AddFocusEvent(false);
            break;
        }
    }
}

/* The game window's own size and place to settings.ini (window_rect, to-do
 * 29) once the player has moved or resized it: only a placement that
 * differs from the one the game started with (or last saved), so a window
 * nobody touched leaves the line empty. In full screen the placement is the
 * toolkit's kept copy (no call to Windows), which follows the window onto
 * another monitor (to-do 349): compared every present, as no size-or-move
 * message of ours marks that. Executor thread, each present. */
static void remember_game_window(void)
{
    static char last[64];
    static bool have_last;
    int x, y, w, h, mx;
    char v[64];

    if (!have_last) {
        if (!xbox_FramebufferWindowPlacement(&x, &y, &w, &h, &mx))
            return;
        snprintf(last, sizeof(last), "%d,%d,%d,%d%s", x, y, w, h,
                 mx ? ",max" : "");
        have_last = true;
        InterlockedExchange(&s_place_dirty, 0);
        return;
    }
    if (!InterlockedExchange(&s_place_dirty, 0) && !xbox_FramebufferWindowIsFullscreen())
        return;
    if (!xbox_FramebufferWindowPlacement(&x, &y, &w, &h, &mx))
        return;
    snprintf(v, sizeof(v), "%d,%d,%d,%d%s", x, y, w, h, mx ? ",max" : "");
    if (!strcmp(v, last))
        return;
    strcpy_s(last, sizeof(last), v);
    save("window_rect", v);
    fprintf(stderr, "[OVERLAY] window_rect = %s\n", v);
}

/* The Settings Menu chord (Back + LB by default; Back + Black on an Xbox
 * pad) with no menu up opens F2's menu as the F2 key does (user
 * 2026-10-29); Back then closes it (feed_pad). The Recomp Menu chord (Back
 * + Start) opens the list of menus. Chords: F3 > Slots > Chords (chords.c,
 * to-do 39). Executor thread, each present. With no pad, looked for once a
 * second: XInput is slow on empty slots. */
static void pad_opens_menu(void)
{
    WORD &prev = s_opens_prev;
    static DWORD retry_at;
    static ChordState chord;
    XINPUT_STATE st;

    if (retry_at && GetTickCount() - retry_at > 0x80000000u)
        return;                     /* not yet */
    if (!read_pad(&st)) {
        retry_at = GetTickCount() + 1000;
        if (!retry_at)
            retry_at = 1;
        prev = 0;
        return;
    }
    retry_at = 0;
    WORD b = st.Gamepad.wButtons;
    /* The controller in use: the menus' mouse pointer goes (to-do 40). */
    {
        static bool stick_was;
        const bool stick = abs(st.Gamepad.sThumbLX) > 20000
                           || abs(st.Gamepad.sThumbLY) > 20000;
        if ((b & ~prev) || (stick && !stick_was))
            menu_mouse_pad_used();
        stick_was = stick;
    }
    const bool none_up = !s_want_open || console_free();
    const unsigned fired = chords_step(&chord, b, photo_active() ? CHORD_CTX_PHOTO
                                                                 : CHORD_CTX_GAME);
    if (none_up && (fired & CHORD_FN_BIT(CHORD_SETTINGS))) {
        open_if_free(MENU_SETTINGS);
        fprintf(stderr, "[OVERLAY] %s: settings menu\n",
                chords_fn_chord_label(CHORD_SETTINGS));
    }
    /* The Recomp Menu (to-do 125): the list of menus. Also in photo mode,
     * whose chords may not take its chord (Universal). */
    else if (none_up && (fired & CHORD_FN_BIT(CHORD_MENU))) {
        pad_list_open();
        fprintf(stderr, "[OVERLAY] %s: the list of menus\n",
                chords_fn_chord_label(CHORD_MENU));
    }
    /* B on the main menu's boards: the quit question (to-do 28). Slot 1's
     * controller only (read_pad; user 2026-11-07); the keyboard has Esc. Not
     * a B in a chord. */
    else if (none_up && (b & XINPUT_GAMEPAD_B) && !(chord.used & XINPUT_GAMEPAD_B)
             && !(prev & XINPUT_GAMEPAD_B) && !s_paused && !photo_active()
             && conker_MainMenuBoard() && !cheats_pad_holding()) {
        open_if_free(MENU_QUIT);
        fprintf(stderr, "[OVERLAY] B on the main menu: quit question\n");
    }
    prev = b;
}

/* "Press the chord" (F3 > Slots > Chords): slot 1's buttons while the
 * question is up. Two held together that make a chord answer it; B pressed
 * alone and let go cancels; anything else says why it isn't one. Each
 * press waits for every button to be let go first. */
static void capture_chord(WORD buttons)
{
    const unsigned all = CHORD_UP | CHORD_DOWN | CHORD_LEFT | CHORD_RIGHT
                       | CHORD_START | CHORD_BACK | CHORD_LS | CHORD_RS
                       | CHORD_LB | CHORD_RB | CHORD_A | CHORD_B | CHORD_X
                       | CHORD_Y;
    unsigned b = buttons & all;

    if (!s_chord_cap_ready) {
        if (!b) {
            s_chord_cap_ready = true;
            s_chord_cap_held = 0;
        }
        return;
    }
    if (b) {
        int c;
        s_chord_cap_held |= b;
        c = chords_of_buttons(s_chord_cap_held);
        if (c >= 0 && s_chord_cap_got < 0) {
            s_chord_cap_got = c;
            s_chord_cap_ready = false;      /* the next one once let go */
        }
        return;
    }
    /* All let go without a chord. */
    if (s_chord_cap_held == CHORD_B) {
        s_chord_cap_cancel = true;
    } else if (s_chord_cap_held) {
        char names[96];
        size_t len = 0;
        names[0] = '\0';
        for (unsigned bit = 1; bit <= 0x8000u; bit <<= 1)
            if (s_chord_cap_held & bit) {
                snprintf(names + len, sizeof(names) - len, "%s%s",
                         len ? " + " : "", chords_button_label(bit));
                len = strlen(names);
            }
        snprintf(s_chord_msg, sizeof(s_chord_msg),
                 (s_chord_cap_held & (s_chord_cap_held - 1))
                 ? "%s is not one of the chords"
                 : "%s alone: hold it and press a second button", names);
    }
    s_chord_cap_held = 0;
}

/* "Press a button" (F3 Controls > Single player's Controller column): slot
 * 1's first button pressed once all were let go answers it; Back cancels;
 * the D-pad can't be bound (says so). */
static void capture_bind(const XINPUT_GAMEPAD *g)
{
    const unsigned dpad = CHORD_UP | CHORD_DOWN | CHORD_LEFT | CHORD_RIGHT;
    unsigned b = (g->wButtons & 0xF3FFu)
               | (g->bLeftTrigger > 30 ? PADB_LT : 0u)
               | (g->bRightTrigger > 30 ? PADB_RT : 0u);

    if (!s_bind_cap_ready) {
        s_bind_cap_ready = b == 0;
        return;
    }
    if (!b)
        return;
    s_bind_cap_ready = false;               /* the next one once let go */
    if (b & CHORD_BACK) {
        s_bind_cap_cancel = true;
        return;
    }
    for (int i = 0; i < pad_binds_choices(); i++)
        if (b & pad_binds_choice(i)) {
            s_bind_cap_got = pad_binds_choice(i);
            return;
        }
    if (b & dpad)
        snprintf(s_bind_msg, sizeof(s_bind_msg), "The D-pad can't be bound: "
                 "pick another button (Back cancels)");
}

/* To-do 287 (user 2026-11-25, the launcher's pad rules, SPEC 9.3): the left
 * stick moves like the D-pad. ImGui itself would scroll with it and never
 * reads the right stick, so feed_pad gives ImGui the right stick as its
 * "left stick" (scrolling) and this stick as D-pad presses: the axis pushed
 * further, on past half way, held until it falls back under a third (no
 * flicker at the edge, no diagonal double moves). A stick already pushed
 * when the pad comes to the menu counts once it was back at rest. */
static WORD stick_dirs(int x, int y)
{
    static WORD held;
    const int on = 16000, off = 11000;
    int ax = abs(x), ay = abs(y);

    if (s_stick_latch) {
        if (ax < off && ay < off)
            s_stick_latch = false;
        held = 0;
        return 0;
    }
    if (held) {
        int keep = held == XINPUT_GAMEPAD_DPAD_UP ? y
                 : held == XINPUT_GAMEPAD_DPAD_DOWN ? -y
                 : held == XINPUT_GAMEPAD_DPAD_RIGHT ? x : -x;
        if (keep > off)
            return held;
        held = 0;
    }
    if (ax > on || ay > on)
        held = ay >= ax ? (y > 0 ? XINPUT_GAMEPAD_DPAD_UP : XINPUT_GAMEPAD_DPAD_DOWN)
                        : (x > 0 ? XINPUT_GAMEPAD_DPAD_RIGHT : XINPUT_GAMEPAD_DPAD_LEFT);
    return held;
}

/* To-do 287: a slider being adjusted with the pad (ImGui: a tap of A turns
 * adjusting on, another off; Left / Right then change it, else they move
 * between the slider and its reset icon). Held A: when Left or Right was
 * pressed while A was down, letting go of A ends the adjusting. Read
 * between frames (ImGui's state as the last frame left it). */
static bool pad_adjusting(void)
{
    ImGuiContext &g = *ImGui::GetCurrentContext();
    return g.ActiveId != 0 && g.ActiveIdSource == ImGuiInputSource_Gamepad
           && (g.ActiveIdUsingNavDirMask & ((1u << ImGuiDir_Left)
                                            | (1u << ImGuiDir_Right)))
           && g.InputTextState.ID != g.ActiveId;
}

static void pad_slider_hold(bool a_down, WORD nav)
{
    static bool a_was, moved;
    static WORD nav_was;
    const WORD lr = XINPUT_GAMEPAD_DPAD_LEFT | XINPUT_GAMEPAD_DPAD_RIGHT;
    bool adjusting = pad_adjusting();

    if (a_down && adjusting && (nav & ~nav_was & lr))
        moved = true;
    if (!a_down && a_was && moved && adjusting) {
        ImGui::ClearActiveID();
        fprintf(stderr, "[OVERLAY] pad: slider adjusted with A held, let go:"
                " done\n");
    }
    if (!a_down)
        moved = false;
    a_was = a_down;
    nav_was = nav;
}

/* To-do 287 (user 2026-11-25: "slow it down, make it slowly speed up"):
 * Left / Right held on a slider being adjusted with the pad. ImGui repeats
 * a held direction there ~60 steps a second (0 to 100 in under 2 s), so
 * while adjusting ImGui gets presses of our own instead: one at once, the
 * next after 0.4 s, then every 0.12 s, the gap halving every 0.6 s held
 * down to 0.025 s (about 8, then 16, then 40 steps a second; 0 to 100 in
 * ~3.5 s). A press is the key down for one frame and up the next, so
 * ImGui counts each and never repeats one itself. Off a slider (moving
 * between controls) ImGui's own repeat stays. Returns nav as ImGui gets
 * it. */
static WORD tweak_dirs(WORD nav)
{
    static WORD held;
    static double since, next;
    static bool was_down;
    const WORD lr = XINPUT_GAMEPAD_DPAD_LEFT | XINPUT_GAMEPAD_DPAD_RIGHT;
    const WORD dir = (WORD)(nav & lr);
    const double now = ImGui::GetTime();

    if (!pad_adjusting() || !dir || dir == lr) {
        held = 0;
        was_down = false;
        return nav;
    }
    nav = (WORD)(nav & ~lr);
    if (dir != held) {                  /* a new press: one step now */
        held = dir;
        since = now;
        next = now + 0.4;
        was_down = true;
        return (WORD)(nav | dir);
    }
    if (was_down || now < next) {       /* up between two presses */
        was_down = false;
        return nav;
    }
    {
        double gap = 0.12 * pow(0.5, (now - since - 0.4) / 0.6);
        next = now + (gap < 0.025 ? 0.025 : gap);
    }
    was_down = true;
    return (WORD)(nav | dir);
}

/* The pad into ImGui's gamepad keys, as imgui_impl_win32 maps it but for
 * the sticks (above). Start, Back, or B with no list open close the menu.
 * While the pad is the game's, the menu sees it at rest. */
static void feed_pad(bool *close)
{
    ImGuiIO &io = ImGui::GetIO();
    XINPUT_STATE st;
    bool have = read_pad(&st);
    WORD pressed = (WORD)(st.Gamepad.wButtons & ~s_pad_prev);

    if (have)
        io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
    else
        io.BackendFlags &= ~ImGuiBackendFlags_HasGamepad;
    s_pad_prev = st.Gamepad.wButtons;
    /* "Press the chord" (F3 > Slots > Chords): the pad is the question's;
     * the menu sees it at rest, and what is still held when it closes
     * reaches the menu only once let go. */
    if (s_chord_capture >= 0) {
        capture_chord(st.Gamepad.wButtons);
        s_pad_latch |= st.Gamepad.wButtons;
        memset(&st, 0, sizeof(st));
        pressed = 0;
    }
    if (s_bind_capture >= 0) {
        capture_bind(&st.Gamepad);
        s_pad_latch |= st.Gamepad.wButtons;
        memset(&st, 0, sizeof(st));
        pressed = 0;
    }
    /* A button held when the menu opened reaches ImGui only once let go
     * and pressed again: ImGui took the held B that opened the quit
     * question as a press of its No, and the question closed at once
     * (user's DualShock 4, 2026-11-07). */
    /* To-do 272: an A held in the moment after the Close game question's No
     * (the one that answered it, or a new press) waits likewise. */
    if ((st.Gamepad.wButtons & XINPUT_GAMEPAD_A) && quit_just_closed()) {
        if (pressed & XINPUT_GAMEPAD_A)
            fprintf(stderr, "[OVERLAY] Close game question closed %.0f ms ago: "
                    "A ignored\n", (ImGui::GetTime() - s_quit_closed_at) * 1000.0);
        s_pad_latch |= XINPUT_GAMEPAD_A;
    }
    s_pad_latch &= st.Gamepad.wButtons;
    st.Gamepad.wButtons &= (WORD)~s_pad_latch;
    if (!s_pad_menu) {
        memset(&st, 0, sizeof(st));
        pressed = 0;
    }
    const XINPUT_GAMEPAD &g = st.Gamepad;
    if (pressed && focus_log())
        fprintf(stderr, "[MENUFOCUS] pad: pressed 0x%04X on host pad %d; ImGui gets "
                "0x%04X%s\n", (unsigned)pressed, controls_pad_of_port(0),
                (unsigned)g.wButtons, s_pad_menu ? "" : " (the pad is the game's)");
    /* Not with the Close game question up: it wants an answer. */
    if ((pressed & (XINPUT_GAMEPAD_START | XINPUT_GAMEPAD_BACK)) && !s_ask_quit)
        *close = true;
    if ((pressed & XINPUT_GAMEPAD_B) && !s_popup_open && !s_item_active
        && !s_quit_game)                /* to-do 298: the game's question takes B as No */
        *close = true;
    /* Report Bug: B in the description leaves the box, the text kept (as
     * Esc there); ImGui never gets B (its cancel throws the text away). */
    if (s_menu == MENU_REPORT) {
        if ((pressed & XINPUT_GAMEPAD_B) && s_item_active)
            s_report_unfocus = true;
        st.Gamepad.wButtons &= (WORD)~XINPUT_GAMEPAD_B;
    }
    /* LB / RB step through F2's tabs (to-do 11); not while a list, a
     * question or a held slider has the pad. */
    s_tab_step = 0;
    if (!s_popup_open && !s_item_active && !s_ask_quit)
        s_tab_step = (pressed & XINPUT_GAMEPAD_RIGHT_SHOULDER) ? 1
                   : (pressed & XINPUT_GAMEPAD_LEFT_SHOULDER) ? -1 : 0;

    /* To-do 287: the D-pad and the left stick are one set of directions;
     * the right stick scrolls (ImGui's "left stick" keys). */
    const WORD nav_held = (WORD)((g.wButtons & (XINPUT_GAMEPAD_DPAD_LEFT
                                                | XINPUT_GAMEPAD_DPAD_RIGHT
                                                | XINPUT_GAMEPAD_DPAD_UP
                                                | XINPUT_GAMEPAD_DPAD_DOWN))
                                 | stick_dirs(g.sThumbLX, g.sThumbLY));
    pad_slider_hold((g.wButtons & XINPUT_GAMEPAD_A) != 0, nav_held);
    const WORD nav = tweak_dirs(nav_held);
    /* ImGui turns a slider into a text box when A is held 0.6 s on it
     * (typing a value: no use without a keyboard, and it ate "hold A and
     * move", to-do 287): on such an item ImGui sees A for 0.3 s at most;
     * pad_slider_hold above still reads the real button. */
    bool a_imgui = (g.wButtons & XINPUT_GAMEPAD_A) != 0;
    {
        static double a_since = -1.0;
        if (!a_imgui)
            a_since = -1.0;
        else if (a_since < 0.0)
            a_since = ImGui::GetTime();
        else if (ImGui::GetTime() - a_since > 0.3
                 && (ImGui::GetCurrentContext()->NavIdItemFlags
                     & ImGuiItemFlags_Inputable))
            a_imgui = false;
    }

#define BTN(key, bit) io.AddKeyEvent(key, (g.wButtons & (bit)) != 0)
#define DIR(key, bit) io.AddKeyEvent(key, (nav & (bit)) != 0)
#define ANALOG(key, v, lo, hi) do { \
        float f = ((float)(v) - (lo)) / ((float)(hi) - (lo)); \
        f = f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f; \
        io.AddKeyAnalogEvent(key, f > 0.10f, f); } while (0)
    io.AddKeyEvent(ImGuiKey_GamepadFaceDown, a_imgui);
    BTN(ImGuiKey_GamepadFaceRight, XINPUT_GAMEPAD_B);
    BTN(ImGuiKey_GamepadFaceLeft, XINPUT_GAMEPAD_X);
    BTN(ImGuiKey_GamepadFaceUp, XINPUT_GAMEPAD_Y);
    DIR(ImGuiKey_GamepadDpadLeft, XINPUT_GAMEPAD_DPAD_LEFT);
    DIR(ImGuiKey_GamepadDpadRight, XINPUT_GAMEPAD_DPAD_RIGHT);
    DIR(ImGuiKey_GamepadDpadUp, XINPUT_GAMEPAD_DPAD_UP);
    DIR(ImGuiKey_GamepadDpadDown, XINPUT_GAMEPAD_DPAD_DOWN);
    BTN(ImGuiKey_GamepadL1, XINPUT_GAMEPAD_LEFT_SHOULDER);
    BTN(ImGuiKey_GamepadR1, XINPUT_GAMEPAD_RIGHT_SHOULDER);
    ANALOG(ImGuiKey_GamepadL2, g.bLeftTrigger, XINPUT_GAMEPAD_TRIGGER_THRESHOLD, 255);
    ANALOG(ImGuiKey_GamepadR2, g.bRightTrigger, XINPUT_GAMEPAD_TRIGGER_THRESHOLD, 255);
    ANALOG(ImGuiKey_GamepadLStickLeft, g.sThumbRX, -XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE, -32768);
    ANALOG(ImGuiKey_GamepadLStickRight, g.sThumbRX, +XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE, +32767);
    ANALOG(ImGuiKey_GamepadLStickUp, g.sThumbRY, +XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE, +32767);
    ANALOG(ImGuiKey_GamepadLStickDown, g.sThumbRY, -XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE, -32768);
#undef DIR
#undef BTN
#undef ANALOG
}

/* ---- the menu -------------------------------------------------------------- */

/* Under an option: why its value is not the one in effect, if it is not. */
/* Grey text wrapped to the window, which may be narrow. */
/* A checkbox whose label wraps when it is wider than the window (to-do 229:
 * German and French labels ran off photo mode's panel). label: as for
 * ImGui::Checkbox (a TL() label). When it fits, ImGui's own checkbox;
 * else the box, and the text wrapped beside it (a click on it ticks too). */
static bool checkbox_wrap(const char *label, bool *v)
{
    const ImGuiStyle &st = ImGui::GetStyle();
    const char *cut = strstr(label, "##");
    float box = ImGui::GetFrameHeight() + st.ItemInnerSpacing.x;
    if (box + ImGui::CalcTextSize(label, NULL, true).x <= ImGui::GetContentRegionAvail().x)
        return ImGui::Checkbox(label, v);
    ImGui::PushID(label);
    bool changed = ImGui::Checkbox("##box", v);
    ImGui::PopID();
    ImGui::SameLine(0.0f, st.ItemInnerSpacing.x);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label, cut);
    ImGui::PopTextWrapPos();
    if (ImGui::IsItemClicked()) {
        *v = !*v;
        changed = true;
    }
    return changed;
}

/* text: in English, marked N_() at the call (to-do 229); shown translated. */
static void note(const char *text)
{
    ImGui::PushStyleColor(ImGuiCol_Text,
                          ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
    ImGui::TextWrapped("%s", T(text));
    ImGui::PopStyleColor();
}

static void option_note(const char *key, bool applies_now)
{
    const char *env = settings_env_override(key);
    if (env) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.75f, 0.3f, 1.0f));
        ImGui::TextWrapped(T("    %s is set, so this is not used"), env);
        ImGui::PopStyleColor();
    } else if (!applies_now
               && strcmp(settings_get(key), settings_started(key))) {
        note(N_("    applies when the game is started again"));
    }
}

static void save(const char *key, const char *value)
{
    if (settings_set(key, value))
        s_error[0] = '\0';
    else
        snprintf(s_error, sizeof(s_error), T("Could not save %s = %s "
                 "(see the log)"), key, value);
}

/* --dump-settings (SPEC 9.2): the launcher's Settings tab is built from the
 * F2 menu itself, so the two never drift apart. overlay_dump_settings runs
 * build_menu once with no window, and while it does, the option helpers
 * (section, checkbox, choice, slider) also write each entry they show to
 * s_dump. s_dump_needs: what the entries being shown greyed out need
 * (begin_needs). */
static FILE *s_dump;
static bool s_dump_first;
static const char *s_dump_needs;
/* When what they need is a choice: the values it may have for them to be
 * available (Water's clear / ultra, HUD Shape's 4:3), so the launcher greys
 * them out the same way (its own rule knew checkboxes only). */
static const char *const *s_dump_needs_on;
static int s_dump_needs_on_n;
/* The single player scheme the entries being shown belong to (the launcher
 * shows them under that scheme only). */
static const char *s_dump_scheme;
/* The checkbox the entries being shown sit under (shown only while it is
 * on, indented); for a choice, the value it must have (to-do 219: the Pop-in
 * Fix's parts under Character & foliage detail Extended). */
static const char *s_dump_parent;
static const char *s_dump_parent_value;
/* F3 Slots: the slot (1-4) whose Options window the entries being shown
 * belong to (the launcher shows them behind that slot's Options button);
 * 0 = none. */
static int s_dump_slot;

/* options_rows (options.h): F2's rows recorded into memory for the 1.0.0
 * menus' game-style pages, by the same helpers and the same pass over every
 * tab as the dump. The strings are copied: they stay valid until the next
 * collection. */
static bool s_collecting;
static const char *s_collect_tab, *s_collect_section;
static std::vector<OptRow> s_rows;
static std::deque<std::string> s_row_strs;
static std::deque<std::vector<const char *>> s_row_lists;

static bool dumping(void)
{
    return s_dump || s_collecting;
}

static const char *row_keep(const char *s)
{
    if (!s)
        return NULL;
    s_row_strs.emplace_back(s);
    return s_row_strs.back().c_str();
}

static const char *const *row_keep_list(const char *const *list, int n)
{
    std::vector<const char *> v;
    for (int i = 0; i < n; i++)
        v.push_back(row_keep(list[i]));
    s_row_lists.push_back(std::move(v));
    return s_row_lists.back().data();
}

/* A row with the fields every row has; the caller fills in its own (the
 * pointer is good until the next row). NULL when not collecting. greyed:
 * whatever ImGui has disabled here (begin_needs, or a row's own test). */
static OptRow *collect_item(int kind, const char *label, const char *key)
{
    if (!s_collecting)
        return NULL;
    OptRow r = {};
    r.kind = kind;
    r.label = row_keep(label);
    r.key = row_keep(key);
    r.tab = s_collect_tab;
    r.section = s_collect_section;
    r.needs = row_keep(s_dump_needs);
    if (s_dump_needs && s_dump_needs_on) {
        r.needs_on = row_keep_list(s_dump_needs_on, s_dump_needs_on_n);
        r.needs_on_n = s_dump_needs_on_n;
    }
    r.parent = row_keep(s_dump_parent);
    r.parent_value = row_keep(s_dump_parent_value);
    r.greyed = (GImGui->CurrentItemFlags & ImGuiItemFlags_Disabled) != 0;
    s_rows.push_back(r);
    return &s_rows.back();
}

/* Opens the entry's JSON object, with the fields every entry has; the
 * caller adds its own and closes it. False when no dump is running. */
static bool dump_item(const char *type, const char *label, const char *key)
{
    if (!s_dump)
        return false;
    fprintf(s_dump, "%s    { \"type\": \"%s\", \"label\": ",
            s_dump_first ? "" : ",\n", type);
    s_dump_first = false;
    settings_json_string(s_dump, label);
    if (key) {
        fputs(", \"key\": ", s_dump);
        settings_json_string(s_dump, key);
    }
    if (s_dump_needs)
        fprintf(s_dump, ", \"needs\": \"%s\"", s_dump_needs);
    if (s_dump_needs && s_dump_needs_on) {
        fputs(", \"needs_on\": [", s_dump);
        for (int i = 0; i < s_dump_needs_on_n; i++) {
            if (i)
                fputs(", ", s_dump);
            settings_json_string(s_dump, s_dump_needs_on[i]);
        }
        fputc(']', s_dump);
    }
    if (s_dump_scheme)
        fprintf(s_dump, ", \"scheme\": \"%s\"", s_dump_scheme);
    if (s_dump_parent)
        fprintf(s_dump, ", \"parent\": \"%s\"", s_dump_parent);
    if (s_dump_parent && s_dump_parent_value)
        fprintf(s_dump, ", \"parent_value\": \"%s\"", s_dump_parent_value);
    if (s_dump_slot)
        fprintf(s_dump, ", \"slot\": %d", s_dump_slot);
    return true;
}

static void dump_list(const char *name, const char *const *list, int count)
{
    fprintf(s_dump, ", \"%s\": [", name);
    for (int i = 0; i < count; i++) {
        if (i)
            fputs(", ", s_dump);
        settings_json_string(s_dump, list[i]);
    }
    fputc(']', s_dump);
}

/* A heading over a group of options. */
static void section(const char *label)
{
    ImGui::SeparatorText(T(label));
    if (dump_item("section", label, NULL))
        fputs(" }", s_dump);
    if (OptRow *r = collect_item(OPT_SECTION, label, NULL))
        s_collect_section = r->label;
}

/* A heading with a checkbox in front that sets a group of options at once
 * (Extras' "Unload Reloaded", user 2026-11-25): ticked while every option
 * has its `on` value ("1" = a checkbox that is on); ticking sets them all,
 * unticking puts each back to its `off` value (the original). `missing`:
 * greyed out (an option it sets can't be had: the frying pan or the glass
 * of milk not carved). The launcher shows the same ("group" in the dump). */
struct GroupSet {
    const char *key, *on, *off;
};

static void options_apply(const char *key);

static void group_section(const char *label, const char *tip,
                          const GroupSet *set, int n, bool missing)
{
    bool all = true;
    for (int i = 0; i < n; i++) {
        const char *v = settings_get(set[i].key);
        if (!strcmp(set[i].on, "1") ? !strcmp(v, "0") : _stricmp(v, set[i].on) != 0)
            all = false;
    }
    ImGui::BeginDisabled(missing);
    ImGui::PushID(label);
    bool changed = ImGui::Checkbox("##group", &all);
    ImGui::PopID();
    if (tip && ImGui::BeginItemTooltip()) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 32.0f);
        ImGui::TextUnformatted(T(tip));
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
    ImGui::EndDisabled();
    ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
    ImGui::SeparatorText(T(label));
    if (dump_item("group", label, NULL)) {
        if (tip) {
            fputs(", \"tip\": ", s_dump);
            settings_json_string(s_dump, tip);
        }
        const char *keys[8], *ons[8], *offs[8];
        int m = n < 8 ? n : 8;
        for (int i = 0; i < m; i++) {
            keys[i] = set[i].key;
            ons[i] = set[i].on;
            offs[i] = set[i].off;
        }
        dump_list("group_keys", keys, m);
        dump_list("group_on", ons, m);
        dump_list("group_off", offs, m);
        fputs(" }", s_dump);
    }
    if (OptRow *r = collect_item(OPT_GROUP, label, NULL)) {
        std::vector<const char *> k, on, off;
        for (int i = 0; i < n; i++) {
            k.push_back(set[i].key);
            on.push_back(set[i].on);
            off.push_back(set[i].off);
        }
        r->tip = row_keep(tip);
        r->greyed = missing;
        r->group_n = n;
        r->group_keys = row_keep_list(k.data(), n);
        r->group_on = row_keep_list(on.data(), n);
        r->group_off = row_keep_list(off.data(), n);
        s_collect_section = r->label;
    }
    if (changed && !missing)
        for (int i = 0; i < n; i++) {
            const char *value = all ? set[i].on : set[i].off;
            save(set[i].key, value);
            if (!s_error[0])
                options_apply(set[i].key);
        }
}

/* A plain line between groups of options (no heading). */
static void line(void)
{
    ImGui::Separator();
    if (dump_item("line", "", NULL))
        fputs(" }", s_dump);
    collect_item(OPT_LINE, "", NULL);
}

/* Options greyed out unless what they need is there; the dump names it
 * (the launcher checks for it itself). */
static void begin_needs(const char *what, bool missing)
{
    ImGui::BeginDisabled(missing);
    s_dump_needs = what;
}

static void end_needs(void)
{
    ImGui::EndDisabled();
    s_dump_needs = NULL;
    s_dump_needs_on = NULL;
}

/* After begin_needs on a choice: the values it may have for the entries to
 * be available, for the dump (the menu's own test is begin_needs'). */
static void dump_needs_on(const char *const *on, int n)
{
    s_dump_needs_on = on;
    s_dump_needs_on_n = n;
}

/* A note the launcher shows too (F3's explanations); note() alone for the
 * ones about the game's state now. */
static void info(const char *text)
{
    note(text);
    if (dump_item("note", text, NULL))
        fputs(" }", s_dump);
    collect_item(OPT_NOTE, text, NULL);
}

/* Descriptions for the rows F2 had no tip for (to-do 321, the user's answer 11,
 * 2026-12-02): F2's tooltip, the launcher's (the dump's "tip") and the 1.0.0
 * menus' game-style pages' description line. A row's own tip wins. */
static const struct { const char *key, *text; } s_descs[] = {
    { "display_mode",
      N_("How the game is shown: in a window, borderless (instant Alt+Tab) or "
         "exclusive full screen at the monitor's own size and refresh rate") },
    { "render_resolution",
      N_("The size the game is drawn at. A wide size gives a widescreen picture. "
         "640x480 is the original Xbox size; Auto follows your monitor (at most 1440p)") },
    { "frame_rate",
      N_("Frames per second the game runs at. 30 fps is the original; higher is "
         "smoother. Highest takes the most the monitor can show (up to 240). The game "
         "keeps its speed at every rate. With VSync on, it can't go above the monitor's refresh") },
    { "vsync",
      N_("On: no tearing. Off: the lowest delay, but the picture can tear. G-Sync / "
         "FreeSync: for a monitor with it turned on, in full screen") },
    { "hdr_paper_white",
      N_("With HDR on: how bright white is, for the HUD, text, menus and the ordinary "
         "parts of the picture. Default: the same as Windows' SDR content brightness") },
    { "hdr_peak",
      N_("With HDR on: the most the highlights may reach, in nits. Default: what the "
         "monitor says it can show") },
    { "hdr_stretch",
      N_("With HDR on: how far the brightest parts of the 3D picture are pushed above "
         "white towards the peak. 0 % looks like SDR") },
    { "hud_area",
      N_("On a wide picture with HUD Shape at 4:3: where the HUD pieces at the sides "
         "go. 100 % is the screen's edges, 0 % the 4:3 area in the middle") },
    { "language",
      N_("Language of the game's text, menus and subtitles. Voices stay English. "
         "Applies when the game is started again") },
    { "render_scale",
      N_("Draws the game bigger or smaller than the render resolution. Above 1x is "
         "smoother and sharper but slower; below 1x is faster but softer") },
    { "upscaler",
      N_("How a render scale below 1x is stretched to fit the screen. Bilinear is "
         "plain and soft; AMD FSR 1 keeps edges sharper") },
    { "antialiasing",
      N_("Smooths jagged edges. Off is the original. FXAA is quick but slightly "
         "softens the picture; SMAA smooths more cleanly and keeps text and textures "
         "sharper") },
    { "sharpen",
      N_("Sharpens the picture (AMD FidelityFX CAS). 0 % is off; higher is crisper") },
    { "texture_filter",
      N_("How textures far away or at an angle are drawn. Original is as on the Xbox: "
         "steady but soft. Anisotropic keeps them sharp at low angles; higher is "
         "sharper") },
    { "particle_density",
      N_("With Ambient Particles on: how many extra ambient particles are added around"
         " the camera. 0 % is only the game's own; fewer the further away") },
    { "shadow_resolution",
      N_("How sharp the characters' shadows are. Original is the game's soft, blocky "
         "shadow; higher is sharper but uses more video memory and GPU time") },
    { "shadow_softness",
      N_("How soft the characters' shadow edges are. 0 % is as sharp as the Shadows "
         "setting draws them; 100 % is softest. No effect at Original") },
    { "world_shadow_depth",
      N_("How dark the shadows baked into the levels are (under trees, along walls). "
         "100 % is the original; higher is darker, lower is lighter") },
    { "ao_strength",
      N_("How dark ambient occlusion makes creases and corners. Higher is darker") },
    { "ao_radius",
      N_("How far round a corner ambient occlusion reaches, in world units (Conker is "
         "about 90 tall). Higher darkens a wider area") },
    { "water_light",
      N_("With Clear or Ultra Clear: the moving net of light the waves throw on the ground "
         "of ponds and pools, half as strong indoors. 0 % is off (the original)") },
    { "rim_light",
      N_("A thin line of light round characters when the light comes from behind them, "
         "in the colour of that light. 0 % is off (the original)") },
    { "gamma",
      N_("The picture's brightness curve. 1.00 is the original; higher lifts the dark "
         "and middle tones, lower darkens them") },
    { "contrast",
      N_("The difference between light and dark in the picture. 1.00 is the original; "
         "higher is stronger, lower is flatter") },
    { "saturation",
      N_("How strong the colours are. 1.00 is the original; 0 is black and white, 2.00"
         " is twice as colourful") },
    { "black_level",
      N_("Plus lifts the blacks towards grey (more detail in the shadows); minus makes"
         " them deeper. 0 % is the original") },
    { "screen_shake",
      N_("How much the camera shakes for explosions, hits, stomps and the like. 100 % is the original; 0 % "
         "is still") },
    { "film_grain",
      N_("Fine moving noise over the picture, as on film. 0 % is off. The HUD gets it too") },
    { "colour_fringing",
      N_("Red and blue edges towards the corners of the picture, as through an old lens. 0 % is off") },
    { "glow",
      N_("The game's own glow: halos round lamps, glowing text and the soft haze in "
         "some levels. 100 % is the original; 0 % is off") },
    { "motion_blur_strength",
      N_("How long the smear of motion blur is. Higher is a longer blur. Needs Motion "
         "blur on") },
    { "cutscene_blur",
      N_("The out-of-focus background or foreground in cutscenes. Updated is the "
         "original look, smooth at any resolution; Cinematic is stronger; Original is "
         "blocky at high resolutions") },
    { "colour_blind",
      N_("The game's colours shifted so the pairs a colour-blind eye mixes up tell apart (red / green for "
         "protanopia and deuteranopia, blue / yellow for tritanopia). Our menus keep their colours") },
    { "colour_blind_strength",
      N_("How far the colour-blind filter shifts the colours. 100 % is the full shift; 0 % is none. Needs "
         "Colour-blind filter on") },
    { "crt",
      N_("An old TV look. Scanlines draws dark lines between the game's 480 lines; CRT"
         " adds a slightly curved screen and a soft glow. Needs a tall picture (960+ "
         "pixels). N64: big pixels of the N64's 240 lines in 15-bit colour, HUD included") },
    { "crt_strength",
      N_("How strong the CRT / scanlines look is. Higher is a stronger effect. Needs "
         "CRT / scanlines on") },
    { "master_volume",
      N_("The volume of all sound, movies included. 0 % is silent") },
    { "music_volume",
      N_("The volume of the music") },
    { "effects_volume",
      N_("The volume of the sound effects") },
    { "dialogue_volume",
      N_("The volume of speech, in cutscenes and in the game") },
    { "other_volume",
      N_("The volume of ambience (wind, birds, water) and the menu sounds") },
    { "cutscene_volume",
      N_("The volume of everything heard in a cutscene (speech, music, effects). 100 %"
         " is the original; above is louder, 0 % is silent") },
    { "room_reverb_strength",
      N_("How strong the room reverb is. 100 % is the presets as the game has them; "
         "lower is less echo") },
    { "pause_silence",
      N_("While the game is paused with P or in photo mode, the sound stops too and "
         "carries on where it stopped. Off = the sound keeps playing") },
    { "field_of_view",
      N_("How much of the world the camera shows, in degrees from the top of the "
         "picture to the bottom. 50 is the original; higher is wider") },
};

static const char *row_desc(const char *key, const char *tip)
{
    if (tip || !key)
        return tip;
    for (const auto &d : s_descs)
        if (!strcmp(d.key, key))
            return d.text;
    return NULL;
}

/* tip: shown with the mouse over the option or the pad's highlight on it. */
static void checkbox(const char *label, const char *key, bool applies_now,
                     const char *tip = NULL)
{
    tip = row_desc(key, tip);
    bool on = strcmp(settings_get(key), "0") != 0;
    bool changed = checkbox_wrap(TL(label), &on);
    /* Wrapped (to-do 220): a long tip ran off a 1280-wide window. */
    if (tip && ImGui::BeginItemTooltip()) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 32.0f);
        ImGui::TextUnformatted(T(tip));
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
    if (dump_item("checkbox", label, key)) {
        if (tip) {
            fputs(", \"tip\": ", s_dump);
            settings_json_string(s_dump, tip);
        }
        fputs(" }", s_dump);
    }
    if (OptRow *r = collect_item(OPT_CHECK, label, key)) {
        r->tip = row_keep(tip);
        r->next_start = !applies_now;
    }
    if (changed) {
        save(key, on ? "1" : "0");
        options_apply(key);
    }
    option_note(key, applies_now);
}

/* To-do 545: a colour's row: its splotch, a click opens its screen (hud_colour_menu.cpp). Not in the launcher's
 * dump: it has no such screen. */
static void colour_row(const char *label, const char *key, const char *tip)
{
    if (OptRow *r = collect_item(OPT_COLOUR, label, key))
        r->tip = row_keep(tip);
    if (dumping() || s_collecting)
        return;
    float rgb[3];
    const float h = ImGui::GetFrameHeight();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushID(key);
    const bool open = ImGui::Button("##colour", ImVec2(h * 2.2f, h));
    ImGui::PopID();
    ImGui::SetItemTooltip("%s", T(tip));
    hud_colour_now(rgb);
    hud_colour_splotch(ImGui::GetWindowDrawList(), p.x + h * 1.1f, p.y + h * 0.5f, h * 0.42f, rgb, 1.0f);
    ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(T(label));
    if (open)
        hud_colour_menu_open(1, "F2");
}

/* render_resolution, just saved: to the runtime at once, unless the
 * environment decides it (the note under the option says so). */
static void apply_resolution(void)
{
    const char *v = settings_get("render_resolution");
    unsigned w, h;

    if (settings_env_override("render_resolution"))
        return;
    if (!settings_render_size(v, &w, &h)) {
        snprintf(s_error, sizeof(s_error), T("Could not work out a size for "
                 "%s"), v);
        return;
    }
    if (!xbox_SetRenderRes(w, h)) {
        snprintf(s_error, sizeof(s_error), T("%ux%u is too small or too big"),
                 w, h);
        return;
    }
    if (w)
        fprintf(stderr, "[OVERLAY] render resolution %s: %ux%u\n", v, w, h);
    else
        fprintf(stderr, "[OVERLAY] render resolution %s: the title's own\n",
                v);
}

/* texture_filter, just saved: to the renderer at once, unless the
 * environment decides it. */
static void apply_tex_filter(void)
{
    static const char *const names[] = {
        "off", "original", "aniso2", "aniso4", "aniso8", "aniso16",
    };
    static const int modes[] = { 0, 1, 2, 4, 8, 16 };
    const char *v = settings_get("texture_filter");

    if (settings_env_override("texture_filter"))
        return;
    for (int i = 0; i < 6; i++)
        if (!_stricmp(v, names[i])) {
            xbox_SetTextureFilter(modes[i]);
            return;
        }
}

/* render_scale, just saved: to the renderer at once, unless the environment
 * decides it. */
static void apply_render_scale(void)
{
    if (settings_env_override("render_scale"))
        return;
    if (!xbox_SetRenderScale(atoi(settings_get("render_scale"))))
        snprintf(s_error, sizeof(s_error), T("Render scale %s %% not taken"),
                 settings_get("render_scale"));
    else if (ar_on())
        ar_start();         /* Automatic resolution's new top */
}

/* upscaler, just saved: to the filter chain at once, unless the
 * environment decides it. Values in xbox_SetUpscaler's order. */
static void apply_upscaler(void)
{
    if (!settings_env_override("upscaler"))
        xbox_SetUpscaler(_stricmp(settings_get("upscaler"), "fsr") ? 0 : 1);
    if (ar_on())
        xbox_PrepareUpscaler();     /* FSR chosen: made before it's needed */
}

/* vsync, just saved: to the present at once, unless the environment
 * decides it. Values in xbox_SetVsync's order. */
static void apply_vsync(void)
{
    static const char *const names[] = { "off", "on", "vrr" };
    const char *v = settings_get("vsync");

    if (settings_env_override("vsync"))
        return;
    for (int i = 0; i < 3; i++)
        if (!_stricmp(v, names[i]))
            xbox_SetVsync(i);
}

/* display_mode, just saved: to the window at once, unless the environment
 * decides it. Values in xbox_FramebufferWindowSetDisplayMode's order. */
static void apply_display_mode(void)
{
    static const char *const names[] = { "windowed", "borderless",
                                         "fullscreen" };
    const char *v = settings_get("display_mode");

    if (settings_env_override("display_mode"))
        return;
    for (int i = 0; i < 3; i++)
        if (!_stricmp(v, names[i]))
            xbox_FramebufferWindowSetDisplayMode(i);
}

/* antialiasing, just saved: to the filter chain at once, unless the
 * environment decides it. Values in xbox_SetAntiAlias's order. */
static void apply_aa(void)
{
    static const char *const names[] = { "off", "fxaa", "smaa" };
    const char *v = settings_get("antialiasing");

    if (settings_env_override("antialiasing"))
        return;
    for (int i = 0; i < 3; i++)
        if (!_stricmp(v, names[i])) {
            xbox_SetAntiAlias(i);
            return;
        }
}

/* crt, just saved: to the filter chain at once, unless the environment
 * decides it. Values in xbox_SetCrt's order; the strength is a slider's. */
static void apply_crt(void)
{
    static const char *const names[] = { "off", "scanlines", "crt", "n64" };
    const char *v = settings_get("crt");

    if (settings_env_override("crt"))
        return;
    for (int i = 0; i < 4; i++)
        if (!_stricmp(v, names[i])) {
            xbox_SetCrt(i, -1.0f);
            return;
        }
}

/* To-do 494: the colour-blind filter (the toolkit's picture stage). */
static void apply_colour_blind(void)
{
    static const char *const names[] = { "off", "protanopia", "deuteranopia", "tritanopia" };
    const char *v = settings_get("colour_blind");

    if (settings_env_override("colour_blind"))
        return;
    for (int i = 0; i < 4; i++)
        if (!_stricmp(v, names[i])) {
            xbox_SetColourBlind(i, -1.0f);
            return;
        }
}

static void apply_hdr(void);            /* to-do 239, with the sliders below */

/* A drop-down over values[], shown as names[]. The current value is always
 * in the list, even one only reachable by editing the file. */
/* off: values that can't be picked now (bit i = values[i]), greyed with
 * off_tip on hover (the Frying Pan without its carved file). */
static void choice(const char *label, const char *key,
                   const char *const *values, const char *const *names,
                   int count, bool applies_now, const char *tip = NULL,
                   unsigned off = 0, const char *off_tip = NULL)
{
    const char *cur = settings_get(key);
    const char *preview = cur;
    bool listed = false;

    tip = row_desc(key, tip);
    for (int i = 0; i < count; i++)
        if (!_stricmp(values[i], cur)) {
            preview = T(names[i]);
            listed = true;
        }
    /* The name above, the list the window's full width: the window may be
     * narrow, and a name beside the list was cut off. */
    if (dump_item("choice", label, key)) {
        dump_list("values", values, count);
        dump_list("names", names, count);
        if (tip) {
            fputs(", \"tip\": ", s_dump);
            settings_json_string(s_dump, tip);
        }
        fputs(" }", s_dump);
    }
    if (OptRow *r = collect_item(OPT_CHOICE, label, key)) {
        r->tip = row_keep(tip);
        r->next_start = !applies_now;
        r->count = count;
        r->values = row_keep_list(values, count);
        r->names = row_keep_list(names, count);
        r->off = off;
        r->off_tip = row_keep(off_tip);
    }
    char id[64];
    snprintf(id, sizeof(id), "##%s", key);
    ImGui::TextWrapped("%s", T(label));
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::BeginCombo(id, preview)) {
        s_popup_open = true;
        for (int i = 0; i < count; i++) {
            bool sel = !_stricmp(values[i], cur);
            bool cant = (off >> i) & 1u;
            ImGui::BeginDisabled(cant && !sel);
            bool picked = ImGui::Selectable(TL(names[i]), sel);
            ImGui::EndDisabled();
            if (cant && off_tip && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)
                && ImGui::BeginTooltip()) {
                ImGui::PushTextWrapPos(ImGui::GetFontSize() * 32.0f);
                ImGui::TextUnformatted(T(off_tip));
                ImGui::PopTextWrapPos();
                ImGui::EndTooltip();
            }
            if (picked && !sel) {
                save(key, values[i]);
                if (!s_error[0])
                    options_apply(key);
            }
            if (sel)
                ImGui::SetItemDefaultFocus();
        }
        if (!listed)
            ImGui::Selectable(cur, true);
        ImGui::EndCombo();
    } else if (tip && ImGui::BeginItemTooltip()) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 32.0f);
        ImGui::TextUnformatted(T(tip));
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
    option_note(key, applies_now);
}

/* The Picture sliders (toolkit filter chain). While one is moved its value
 * lives here, goes to the renderer every frame and is saved to settings.ini
 * once the slider is let go. Gamma, contrast and saturation first, in
 * xbox_SetPicture's order. */
struct Slide {
    const char *key;
    float v;
    bool dirty;                   /* moved, not saved yet */
};
static Slide s_slides[] = {
    { "gamma", 1.0f, false },
    { "contrast", 1.0f, false },
    { "saturation", 1.0f, false },
    { "sharpen", 0.0f, false },
    { "crt_strength", 50.0f, false },
    { "glow", 100.0f, false },
    { "black_level", 0.0f, false },               /* to-do 236 */
    { "screen_shake", 100.0f, false },            /* to-do 496 */
    { "colour_blind_strength", 100.0f, false },   /* to-do 494 */
    { "film_grain", 0.0f, false },                /* to-do 516 */
    { "colour_fringing", 0.0f, false },
    { "world_shadow_depth", 100.0f, false },      /* to-do 531 */
    { "ao_strength", 50.0f, false },              /* to-do 52 */
    { "ao_radius", 50.0f, false },
    { "rim_light", 30.0f, false },                /* to-do 529 */
    { "water_light", 40.0f, false },              /* to-do 525 */
    { "motion_blur_strength", 50.0f, false },     /* to-do 235 */
    { "story_mouse_x", 100.0f, false },
    { "story_mouse_y", 100.0f, false },
    { "mp_mouse_x", 100.0f, false },
    { "mp_mouse_y", 100.0f, false },
    { "particle_density", 15.0f, false },
    { "shadow_softness", 50.0f, false },
    { "field_of_view", 50.0f, false },
    { "hud_area", 100.0f, false },                /* to-do 237 */
    { "hdr_paper_white", 0.0f, false },           /* to-do 239: 0 = Windows' */
    { "hdr_peak", 0.0f, false },                  /* 0 = the monitor's */
    { "hdr_stretch", 50.0f, false },
    { "rumble_strength1", 100.0f, false },
    { "rumble_strength2", 100.0f, false },
    { "rumble_strength3", 100.0f, false },
    { "rumble_strength4", 100.0f, false },
    { "stick_dead_zone1", 10.0f, false },
    { "stick_dead_zone2", 10.0f, false },
    { "stick_dead_zone3", 10.0f, false },
    { "stick_dead_zone4", 10.0f, false },
    { "story_camera_speed1", 100.0f, false },
    { "mp_camera_speed1", 100.0f, false },
    { "mp_camera_speed2", 100.0f, false },
    { "mp_camera_speed3", 100.0f, false },
    { "mp_camera_speed4", 100.0f, false },
    { "gyro_speed_x1", 200.0f, false },
    { "gyro_speed_y1", 200.0f, false },
    { "gyro_speed_x2", 200.0f, false },
    { "gyro_speed_y2", 200.0f, false },
    { "gyro_speed_x3", 200.0f, false },
    { "gyro_speed_y3", 200.0f, false },
    { "gyro_speed_x4", 200.0f, false },
    { "gyro_speed_y4", 200.0f, false },
    /* Sound tab (to-do 13); the channels in conker_SetSoundChannel's order. */
    { "master_volume", 100.0f, false },
    { "music_volume", 100.0f, false },
    { "voice_mic_volume", 100.0f, false },
    { "voice_volume", 100.0f, false },
    { "effects_volume", 100.0f, false },
    { "dialogue_volume", 100.0f, false },
    { "other_volume", 100.0f, false },
    { "cutscene_volume", 100.0f, false },
    { "room_reverb_strength", 100.0f, false },   /* to-do 232 (--debug) */
};

/* The sound channels' settings keys, in conker_SetSoundChannel's order. */
static const char *const s_sound_channels[] = {
    "music", "effects", "dialogue", "other",
};

/* "music_volume" / "music_mute" -> 0 (the channel), else -1. */
static int sound_channel_of(const char *key)
{
    for (int i = 0; i < 4; i++) {
        size_t n = strlen(s_sound_channels[i]);
        if (!strncmp(key, s_sound_channels[i], n) && key[n] == '_')
            return i;
    }
    return -1;
}
#define NUM_SLIDES ((int)(sizeof(s_slides) / sizeof(s_slides[0])))

static Slide *slide_for(const char *key)
{
    for (int i = 0; i < NUM_SLIDES; i++)
        if (!strcmp(s_slides[i].key, key))
            return &s_slides[i];
    return NULL;
}

static float slide_value(const Slide *s)
{
    return s->dirty ? s->v : (float)atof(settings_get(s->key));
}

/* Every slider to the renderer at once; one the environment decides is
 * left as it is (-1 for xbox_SetPicture and xbox_SetCrt, not sent for
 * sharpen and glow). Glow is the game's own, scaled in recomp_manual.c,
 * from the next frame the game draws. */
static void apply_picture(void)
{
    float v[NUM_SLIDES];
    for (int i = 0; i < NUM_SLIDES; i++)
        v[i] = settings_env_override(s_slides[i].key)
             ? -1.0f : slide_value(&s_slides[i]);
    xbox_SetPicture(v[0], v[1], v[2]);
    if (v[3] >= 0.0f)
        xbox_SetSharpen(v[3]);
    xbox_SetCrt(-1, v[4]);
    if (v[5] >= 0.0f)
        conker_SetGlow(v[5]);
    if (!settings_env_override("colour_blind_strength"))
        xbox_SetColourBlind(-1, slide_value(slide_for("colour_blind_strength")));
    if (!settings_env_override("film_grain"))
        xbox_SetGrain(slide_value(slide_for("film_grain")));
    if (!settings_env_override("colour_fringing"))
        xbox_SetFringe(slide_value(slide_for("colour_fringing")));
    /* Below 0 is a value here, so the environment is asked directly. */
    if (!settings_env_override("black_level"))
        xbox_SetBlackLevel(slide_value(slide_for("black_level")));
}

static bool reset_icon(const char *id, const char *tip);

/* HDR output (to-do 239): the hdr choice and its three sliders to the
 * toolkit, each unless the environment decides it (paper white and peak 0 =
 * automatic: Windows' SDR content brightness, the monitor's peak). */
static void apply_hdr(void)
{
    static const char *const modes[] = { "off", "on", "mask" };
    float v[3];
    const char *const keys[3] = { "hdr_paper_white", "hdr_peak", "hdr_stretch" };

    if (!settings_env_override("hdr")) {
        const char *m = settings_get("hdr");
        for (int i = 0; i < 3; i++)
            if (!_stricmp(m, modes[i]))
                xbox_SetHdr(i);
    }
    for (int i = 0; i < 3; i++)
        v[i] = settings_env_override(keys[i]) ? -1.0f
                                              : slide_value(slide_for(keys[i]));
    xbox_SetHdrLevels(v[0], v[1], v[2]);
}

/* A slider's value to where it is used: the picture's to the renderer
 * while it moves, the mouse's to the controls once saved (the game does
 * not get the mouse while the menu is open anyway). */
static void apply_slider(const char *key, bool saved)
{
    if (!strncmp(key, "story_", 6) || !strncmp(key, "mp_", 3)) {
        if (saved)
            controls_apply();
        return;
    }
    if (!strcmp(key, "particle_density")) {
        if (!settings_env_override(key))
            conker_SetParticleDensity(slide_value(slide_for(key)));
        return;
    }
    if (!strcmp(key, "shadow_softness")) {
        if (!settings_env_override(key))
            conker_SetShadowSoftness(slide_value(slide_for(key)));
        return;
    }
    /* To-do 531: live while it moves, from the next draw. */
    if (!strcmp(key, "world_shadow_depth")) {
        if (!settings_env_override(key))
            conker_SetWorldShadowDepth(slide_value(slide_for(key)));
        return;
    }
    /* To-do 52: live while it moves, from the game's next frame. */
    if (!strcmp(key, "ao_strength") || !strcmp(key, "ao_radius")) {
        if (!settings_env_override(key)) {
            float v = slide_value(slide_for(key));
            conker_SetAo(-1, key[3] == 's' ? v : -1.0f,
                         key[3] == 'r' ? v : -1.0f);
        }
        return;
    }
    /* To-do 525: live while it moves, from the game's next frame. */
    if (!strcmp(key, "water_light")) {
        if (!settings_env_override(key))
            conker_SetWaterLight(slide_value(slide_for(key)));
        return;
    }
    /* To-do 529: live while it moves, from the game's next frame. */
    if (!strcmp(key, "rim_light")) {
        if (!settings_env_override(key))
            conker_SetRimLight(slide_value(slide_for(key)));
        return;
    }
    /* To-do 235: live while it moves, from the game's next frame. */
    if (!strcmp(key, "motion_blur_strength")) {
        if (!settings_env_override(key))
            conker_SetMotionBlur(-1, slide_value(slide_for(key)));
        return;
    }
    /* To-do 496: live while it moves, from the game's next frame. */
    if (!strcmp(key, "screen_shake")) {
        if (!settings_env_override(key))
            conker_SetScreenShake(slide_value(slide_for(key)));
        return;
    }
    /* To-do 228: live while it moves, from the game's next frame. */
    if (!strcmp(key, "field_of_view")) {
        if (!settings_env_override(key))
            conker_SetFieldOfView(slide_value(slide_for(key)));
        return;
    }
    /* To-do 237: live while it moves, from the game's next frame. */
    if (!strcmp(key, "hud_area")) {
        if (!settings_env_override(key))
            conker_SetHudArea(slide_value(slide_for(key)));
        return;
    }
    /* To-do 239: live while it moves, from the next present. */
    if (!strncmp(key, "hdr_", 4)) {
        apply_hdr();
        return;
    }
    /* Per slot (to-do 29): the live value while it moves. */
    if (!strncmp(key, "rumble_strength", 15)) {
        controls_apply_pad_feel(key[15] - '1', slide_value(slide_for(key)),
                                -1.0f);
        return;
    }
    if (!strncmp(key, "stick_dead_zone", 15)) {
        controls_apply_pad_feel(key[15] - '1', -1.0f,
                                slide_value(slide_for(key)));
        return;
    }
    /* Gyro speeds (to-do 35): once saved (the pad is the
     * menu's while it moves). */
    if (!strncmp(key, "gyro_", 5)) {
        if (saved)
            controls_apply_gyro();
        return;
    }
    /* Sound (to-do 13): live while it moves. */
    if (!strcmp(key, "master_volume")) {
        if (!settings_env_override(key))
            conker_SetMasterVolume(slide_value(slide_for(key)));
        return;
    }
    if (!strcmp(key, "cutscene_volume")) {
        if (!settings_env_override(key))
            conker_SetCutsceneVolume(slide_value(slide_for(key)));
        return;
    }
    /* To-do 232: live while it moves, the saved value once let go. */
    if (!strcmp(key, "room_reverb_strength")) {
        if (saved)
            room_reverb_apply_settings();
        else
            room_reverb_set_strength(slide_value(slide_for(key)));
        return;
    }
    if (sound_channel_of(key) >= 0) {
        if (!settings_env_override(key))
            conker_SetSoundChannel(sound_channel_of(key),
                                   slide_value(slide_for(key)), -1);
        return;
    }
    apply_picture();
}

/* v's place in vals (case aside), else -1. */
static int value_index(const char *v, const char *const *vals, int n)
{
    for (int i = 0; i < n; i++)
        if (!_stricmp(v, vals[i]))
            return i;
    return -1;
}

/* One option, just saved (settings.ini holds its new value): to the running
 * game as its F2 row has always done it, unless the environment decides it.
 * The one place that knows how each key takes effect: F2's check boxes,
 * drop-down lists and sliders, the Quality presets, the Unload Reloaded group
 * and the 1.0.0 menus' game-style pages (to-dos 320-322) all come here, so
 * they can't drift apart. Keys that only take effect at the next start (hrtf,
 * uncensored_audio, pub_crawl, skip_intro ...) do nothing here. Overlay
 * thread. */
static void options_apply(const char *key)
{
    const char *v = settings_get(key);
    const bool on = strcmp(v, "0") != 0;

    /* A slider: its saved value (F2's own slider sends its live value while
     * it moves, and this once it is let go). */
    if (Slide *s = slide_for(key)) {
        s->dirty = false;
        apply_slider(key, true);
        return;
    }
    /* These ask the environment themselves. */
    if (!strcmp(key, "render_resolution"))
        apply_resolution();
    else if (!strcmp(key, "render_scale"))
        apply_render_scale();
    else if (!strcmp(key, "upscaler"))
        apply_upscaler();
    else if (!strcmp(key, "vsync"))
        apply_vsync();
    else if (!strcmp(key, "display_mode"))
        apply_display_mode();
    else if (!strcmp(key, "texture_filter"))
        apply_tex_filter();
    else if (!strcmp(key, "antialiasing"))
        apply_aa();
    else if (!strcmp(key, "crt"))
        apply_crt();
    else if (!strcmp(key, "colour_blind"))
        apply_colour_blind();
    else if (!strcmp(key, "hdr"))
        apply_hdr();
    else if (!strcmp(key, "processing") || !strcmp(key, "output") || !strcmp(key, "subwoofer"))
        audio_fx_apply_settings();
    /* Their keys switch them whatever the environment said. */
    else if (!strcmp(key, "speedrun_cutscenes"))
        speedrun_set_cutscenes(on);
    else if (!strcmp(key, "hide_hud"))
        conker_SetHideHud(on);
    else if (!strcmp(key, "mp_hide_hud"))
        conker_SetMpHideHud(on);
    else if (!strcmp(key, "mp_hide_crosshair"))
        conker_SetMpHideCrosshair(on);
    else if (!strcmp(key, "room_reverb"))
        room_reverb_apply_settings();
    else if (!strcmp(key, "hide_bubbles"))
        conker_SetHideBubbles(on);
    else if (!strncmp(key, "rumble", 6) && key[6] >= '1' && key[6] <= '4' && !key[7])
        controls_apply_pad_feel(key[6] - '1', -1.0f, -1.0f);
    else if (!strncmp(key, "gyro_", 5))
        controls_apply_gyro();
    else if (!strcmp(key, "keyboard_mouse") || strstr(key, "_invert_y"))
        controls_apply();
    else if (!strcmp(key, "mp_zoom_mode")
             || !strcmp(key, "story_crouch_mode") || !strcmp(key, "story_aim_mode")) {   /* to-do 495 */
        controls_apply();
        fprintf(stderr, "[OVERLAY] %s = %s\n", key, v);
    }
    else if (settings_env_override(key))
        return;
    /* The sound sliders' Mute boxes. */
    else if (!strcmp(key, "master_mute"))
        conker_SetMasterMute(on);
    else if (strstr(key, "_mute") && sound_channel_of(key) >= 0)
        conker_SetSoundChannel(sound_channel_of(key), -1.0f, on);
    /* Check boxes. */
    else if (!strcmp(key, "slowdown_fix"))
        conker_SetDipFix(on);
    else if (!strcmp(key, "loading_screen"))
        conker_SetLoadingScreen(on);
    else if (!strcmp(key, "fast_loads"))
        conker_SetFastLoads(on);
    else if (!strcmp(key, "idle_demo"))
        conker_SetIdleDemo(on);
    else if (!strcmp(key, "unlocked_camera"))
        conker_SetUnlockedCamera(on);
    else if (!strcmp(key, "auto_resolution"))
        ar_switch(on);
    else if (!strcmp(key, "sharp_gui"))
        conker_SetSharpGui(on);
    else if (!strcmp(key, "main_menu_speed"))
        conker_SetMainMenuSpeed(on);
    else if (!strcmp(key, "submenu_speed"))
        conker_SetSubmenuSpeed(on);
    else if (!strcmp(key, "physics_30hz"))
        conker_SetPhys30(on);
    else if (!strcmp(key, "skippable_cutscenes"))
        conker_SetCutsceneSkip(on);
    else if (!strcmp(key, "no_key_goblings"))
        addons_set_key_goblin(on);
    else if (!strcmp(key, "no_sling_crosshair"))
        addons_set_no_sling_crosshair(on);
    else if (!strcmp(key, "update_cutscenes"))
        addons_set_update_cutscenes(on);
    else if (!strcmp(key, "milk_fix"))
        addons_set_milk_fix(on);
    else if (!strcmp(key, "forgiving_combo"))
        swing_set_forgiving(on);
    else if (!strcmp(key, "fast_draw"))
        swing_set_fast_draw(on);
    else if (!strcmp(key, "free_swing")) {
        swing_set_free(on);
        controls_apply();           /* Classic's Attack key (controls.c) */
    }
    else if (!strcmp(key, "camera_switch"))
        swing_set_camera_switch(on);
    else if (!strcmp(key, "air_swing"))
        swing_set_air(on);
    else if (!strcmp(key, "spin_weapon"))
        swing_set_spin(on);
    else if (!strcmp(key, "hold_to_skip"))
        conker_SetSkipHold(on);
    else if (!strcmp(key, "mp_full_anim"))
        conker_SetMpFullAnim(on);
    else if (!strcmp(key, "mp_detail"))
        mp_detail_set_option(on);       /* to-do 314 */
    else if (!strncmp(key, "popin_", 6))
        conker_SetPopinPart(!strcmp(key, "popin_grass") ? 0
                            : !strcmp(key, "popin_characters") ? 1
                            : !strcmp(key, "popin_fur") ? 2 : 3, on);
    else if (!strcmp(key, "fog"))
        conker_SetFog(on);
    else if (!strcmp(key, "underwater_fog"))
        conker_SetUnderwaterFog(on);
    else if (!strcmp(key, "screen_haze"))
        conker_SetScreenHaze(on);
    else if (!strcmp(key, "vignette"))
        conker_SetVignette(on);
    else if (!strcmp(key, "screen_drops"))
        conker_SetScreenDrops(on);
    else if (!strcmp(key, "underwater_overlay"))
        conker_SetUnderwaterOverlay(on);
    else if (!strcmp(key, "water_ripples"))
        conker_SetWaterRipples(on);
    else if (!strcmp(key, "wet_fur"))
        conker_SetWetFur(on);
    else if (!strcmp(key, "poo_fix"))
        conker_SetPooFix(on);
    else if (!strcmp(key, "stretch_fmv"))
        xbox_SetMovieStretch(on);
    else if (!strcmp(key, "cutscenes_43"))
        conker_SetCutscene43(on);
    else if (!strcmp(key, "smooth_world_shadows"))
        conker_SetSmoothLightmaps(on);
    else if (!strcmp(key, "ambient_occlusion"))
        conker_SetAo(on ? 1 : 0, -1.0f, -1.0f);
    else if (!strcmp(key, "per_pixel_lighting"))
        conker_SetPerPixel(on ? 1 : 0);
    else if (!strcmp(key, "motion_blur"))
        conker_SetMotionBlur(on ? 1 : 0, -1.0f);
    /* Audio waits for the next start: the voice banks stay open. */
    else if (!strcmp(key, "uncensored_text"))
        decensor_set(1, on);
    else if (!strcmp(key, "control_out_of_focus"))
        xbox_InputSetBackgroundPads(on);
    /* Lists: by value, or by its place in F2's list. */
    else if (!strcmp(key, "frame_rate"))
        conker_SetFrameRate(!strcmp(v, "highest") ? -1 : atoi(v));   /* -1: Highest (to-do 435) */
    else if (!strcmp(key, "hud_shape"))
        conker_SetHudShape(!strcmp(v, "4:3"));
    else if (!strcmp(key, "bubble_shape"))
        conker_SetBubbleShape(!strcmp(v, "4:3"));
    else if (!strcmp(key, "pause_screen"))
        conker_SetPauseScreen(!strcmp(v, "4:3"));
    else if (!strcmp(key, "weapon"))
        addons_set_weapon(v);
    else if (!strcmp(key, "quick_swing"))
        swing_set_quick(v);
    else if (!strcmp(key, "shadow_resolution"))
        conker_SetShadowRes((unsigned)atoi(v));
    else {
        static const char *const blur[] = { "off", "original", "updated", "cinematic" };
        static const char *const movie[] = { "original", "fsr" };
        static const char *const water[] = { "original", "clear", "ultra" };
        static const char *const detail[] = { "half", "full" };
        static const char *const bubbles[] = { "auto", "on", "off" };
        static const char *const cf[] = { "low", "original", "extended" };
        int i;
        if (!strcmp(key, "cutscene_blur") && (i = value_index(v, blur, 4)) >= 0)
            conker_SetCutsceneBlur(i);
        else if (!strcmp(key, "movie_upscale") && (i = value_index(v, movie, 2)) >= 0)
            xbox_SetMovieUpscale(i);
        /* To-do 55: original, clear, ultra (WATER_ULTRA); detail half, full. */
        else if (!strcmp(key, "water") && (i = value_index(v, water, 3)) >= 0)
            conker_SetWater(i == 2 ? WATER_ULTRA : i);
        else if (!strcmp(key, "water_detail") && (i = value_index(v, detail, 2)) >= 0)
            conker_SetWaterDetail(i);
        else if (!strcmp(key, "wide_bubbles") && (i = value_index(v, bubbles, 3)) >= 0)
            conker_SetWideBubbles(i);
        else if (!strcmp(key, "character_foliage_detail") && (i = value_index(v, cf, 3)) >= 0)
            conker_SetDetailDistance(i);
        /* To-do 242: 0 = Off, else percent. */
        else if (!strcmp(key, "mp_killfeed_scale"))
            conker_SetMpKillfeedScale(atoi(v));
        else if (!strcmp(key, "mp_tag_scale"))
            conker_SetMpTagScale(atoi(v));
    }
}

/* Save and apply (the game-style pages and the first-time setup; to-dos
 * 320-322): as F2's row does. Overlay thread. 0: not saved (the log says
 * why). */
extern "C" int options_set(const char *key, const char *value)
{
    save(key, value);
    if (s_error[0])
        return 0;
    options_apply(key);
    return 1;
}

/* The name above; the slider the window's full width but for its reset
 * icon (back to neutral, the original) at the end of the line. fmt shows
 * the value and rounds it as it shows it; tip is the icon's. mute: a sound
 * channel's mute key, a Mute box after the name (and a Solo box for testing
 * with --debug, solo_ch the channel; F2 only, not saved). auto_fmt: the
 * saved value 0 means "automatic" (HDR's paper white and peak, to-do 239),
 * shown at auto_v with auto_fmt (translated); moved, it becomes a value. */
static void slider(const char *label, const char *key, float lo, float hi,
                   const char *neutral, const char *fmt, const char *tip,
                   const char *mute = NULL, int solo_ch = -1,
                   float auto_v = 0.0f, const char *auto_fmt = NULL)
{
    Slide *s = slide_for(key);
    float v = slide_value(s);
    float gap = ImGui::GetStyle().ItemInnerSpacing.x;
    char id[64];
    const bool is_auto = auto_fmt && !s->dirty && v == 0.0f;
    const char *desc = row_desc(key, NULL);     /* tip is the reset icon's */

    if (is_auto)
        v = auto_v < lo ? lo : auto_v > hi ? hi : auto_v;

    if (dump_item("slider", label, key)) {
        /* fmt as decimals and a unit: "%.0f %%" is 0 and " %". */
        const char *f = strchr(fmt, '.'), *u = strchr(fmt, 'f');
        char unit[16] = "";
        if (u && !strncmp(u + 1, " %%", 3))
            strcpy_s(unit, sizeof(unit), " %");
        else if (u && !strncmp(u + 1, " dB", 3))
            strcpy_s(unit, sizeof(unit), " dB");
        else if (u && !strncmp(u + 1, "\xC2\xB0", 2))     /* degrees */
            strcpy_s(unit, sizeof(unit), "\xC2\xB0");
        fprintf(s_dump, ", \"min\": %g, \"max\": %g, \"neutral\": ", lo, hi);
        settings_json_string(s_dump, neutral);
        fprintf(s_dump, ", \"decimals\": %d, \"unit\": ", f ? atoi(f + 1) : 0);
        settings_json_string(s_dump, unit);
        fputs(", \"reset_tip\": ", s_dump);
        settings_json_string(s_dump, tip);
        if (mute) {
            fputs(", \"mute\": ", s_dump);
            settings_json_string(s_dump, mute);
        }
        if (desc) {
            fputs(", \"tip\": ", s_dump);
            settings_json_string(s_dump, desc);
        }
        fputs(" }", s_dump);
    }
    if (OptRow *r = collect_item(OPT_SLIDER, label, key)) {
        r->tip = row_keep(desc);    /* (tip is the reset icon's) */
        r->lo = lo;
        r->hi = hi;
        r->neutral = row_keep(neutral);
        r->fmt = row_keep(fmt);
        r->mute = row_keep(mute);
        r->auto_fmt = row_keep(auto_fmt);   /* to-do 321: HDR's 0 shown as F2 shows it */
        r->auto_v = auto_v;
    }
    snprintf(id, sizeof(id), "##%s", key);
    /* User 2026-11-07: the Mute boxes in one column, each right above its
     * reset icon, the word before the box (Solo, --debug, before that). A
     * click on a word ticks its box too. */
    float left = ImGui::GetCursorPosX();
    float right = left + ImGui::GetContentRegionAvail().x;
    if (mute)
        ImGui::AlignTextToFramePadding();
    if (mute)
        ImGui::TextUnformatted(T(label));
    else
        ImGui::TextWrapped("%s", T(label));
    if (mute) {
        bool on = strcmp(settings_get(mute), "0") != 0;
        bool solo_shown = settings_debug() && solo_ch >= 0;
        float fh = ImGui::GetFrameHeight();
        float in = ImGui::GetStyle().ItemInnerSpacing.x;
        float sp = ImGui::GetFontSize();
        float mute_box = right - fh;
        float mute_txt = mute_box - in - ImGui::CalcTextSize(T("Mute")).x;
        float solo_box = mute_txt - sp - fh;
        float solo_txt = solo_box - in - ImGui::CalcTextSize("Solo").x;
        float first = solo_shown ? solo_txt : mute_txt;
        float past = left + ImGui::CalcTextSize(T(label)).x + sp - first;
        bool flip = false;
        if (past > 0.0f) {          /* a long name: after it instead */
            mute_box += past; mute_txt += past;
            solo_box += past; solo_txt += past;
        }
        if (solo_shown) {
            bool solo = conker_SoundSolo() == solo_ch;
            ImGui::SameLine(solo_txt);
            ImGui::TextUnformatted("Solo");
            flip = ImGui::IsItemClicked();
            ImGui::SameLine(solo_box);
            snprintf(id, sizeof(id), "##solo_%s", key);
            if (ImGui::Checkbox(id, &solo) || flip)
                conker_SetSoundSolo(flip ? (solo ? -1 : solo_ch)
                                         : (solo ? solo_ch : -1));
            ImGui::SetItemTooltip("Debug: only this channel heard (not "
                                  "saved), to find which sounds are which");
        }
        ImGui::SameLine(mute_txt);
        ImGui::TextUnformatted(T("Mute"));
        flip = ImGui::IsItemClicked();
        ImGui::SameLine(mute_box);
        snprintf(id, sizeof(id), "##%s", mute);
        if (ImGui::Checkbox(id, &on) || flip) {
            if (flip)
                on = !on;
            save(mute, on ? "1" : "0");
            options_apply(mute);
        }
        ImGui::SetItemTooltip(T("Mute %s"), T(label));
        snprintf(id, sizeof(id), "##%s", key);
    }
    ImGui::SetNextItemWidth(-(ImGui::GetFrameHeight() + gap));
    if (ImGui::SliderFloat(id, &v, lo, hi, is_auto ? T(auto_fmt) : fmt,
                           ImGuiSliderFlags_AlwaysClamp)) {
        s->v = v;
        s->dirty = true;
        apply_slider(key, false);
    }
    if (desc && !ImGui::IsItemActive() && ImGui::BeginItemTooltip()) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 32.0f);
        ImGui::TextUnformatted(T(desc));
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
    if (s->dirty && !ImGui::IsItemActive()) {
        char buf[32];
        snprintf(buf, sizeof(buf), "%.2f", s->v);
        s->dirty = false;
        save(key, buf);
        apply_slider(key, true);  /* what was saved, should saving fail */
    }
    ImGui::SameLine(0.0f, gap);
    snprintf(id, sizeof(id), "##reset_%s", key);
    if (reset_icon(id, tip)) {
        s->dirty = false;
        save(key, neutral);
        apply_slider(key, true);
        fprintf(stderr, "[OVERLAY] %s reset\n", key);
    }
    option_note(key, true);
}

/* A square button with a circular arrow drawn on it (the font has no
 * U+21BA): the arc runs most of the way round, the arrowhead at the top
 * points left, anticlockwise. True when pressed. */
static bool reset_icon(const char *id, const char *tip)
{
    float sz = ImGui::GetFrameHeight();
    ImVec2 p = ImGui::GetCursorScreenPos();
    /* EnableNav: an InvisibleButton is left out of pad / keyboard navigation
     * otherwise, so Right from a slider never reached it (to-do 287). */
    bool pressed = ImGui::InvisibleButton(id, ImVec2(sz, sz),
                                          ImGuiButtonFlags_EnableNav);
    bool hot = ImGui::IsItemHovered() || ImGui::IsItemFocused();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImU32 bg = ImGui::GetColorU32(ImGui::IsItemActive() ? ImGuiCol_ButtonActive
                                  : hot ? ImGuiCol_ButtonHovered
                                        : ImGuiCol_Button);
    ImU32 fg = ImGui::GetColorU32(ImGuiCol_Text);
    ImVec2 c(p.x + sz * 0.5f, p.y + sz * 0.5f);
    float r = sz * 0.27f, th = sz * 0.08f, h = sz * 0.13f;

    if (th < 1.5f)
        th = 1.5f;
    dl->AddRectFilled(p, ImVec2(p.x + sz, p.y + sz), bg,
                      ImGui::GetStyle().FrameRounding);
    ImGui::RenderNavCursor(ImRect(p, ImVec2(p.x + sz, p.y + sz)),
                           ImGui::GetItemID());
    /* Angles grow clockwise on screen; -pi/2 is the top. From the top round
     * to the upper left, leaving a gap there. */
    const float pi = 3.14159265f;
    dl->PathArcTo(c, r, -pi * 0.5f + 0.15f, pi * 1.5f - 1.1f, 24);
    dl->PathStroke(fg, ImDrawFlags_None, th);
    dl->AddTriangleFilled(ImVec2(c.x - h * 1.2f, c.y - r),
                          ImVec2(c.x + h * 0.6f, c.y - r - h),
                          ImVec2(c.x + h * 0.6f, c.y - r + h), fg);
    if (hot)
        ImGui::SetItemTooltip("%s", T(tip));
    return pressed;
}

/* Inside Begin/End: after the mouse moved or resized the window and let
 * go, save where it is, as parts of the picture. Only mouse changes count,
 * not the fit of the first opening. */
static void remember_window(const char *key, unsigned w, unsigned h)
{
    ImVec2 pos = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
    bool down = ImGui::IsMouseDown(ImGuiMouseButton_Left);
    char v[64];

    if (down && (pos.x != s_win_pos.x || pos.y != s_win_pos.y
                 || size.x != s_win_size.x || size.y != s_win_size.y))
        s_win_dragged = true;
    s_win_pos = pos;
    s_win_size = size;
    if (!s_win_dragged || down)
        return;
    s_win_dragged = false;
    /* Partly off the picture is fine; the file wants 0 <= left/top < 1. */
    float fx = pos.x / w, fy = pos.y / h;
    fx = fx < 0.0f ? 0.0f : fx > 0.99f ? 0.99f : fx;
    fy = fy < 0.0f ? 0.0f : fy > 0.99f ? 0.99f : fy;
    snprintf(v, sizeof(v), "%.3f,%.3f,%.3f,%.3f", fx, fy,
             size.x / w, size.y / h);
    save(key, v);
}

/* Close game's question, a modal in the middle of the screen. Yes closes
 * the frame window, exactly as its X button or Alt+F4 does (the toolkit
 * then ends the process; files are already written). No, Esc or B go back
 * to the menu, which never closes under it (s_popup_open). s_ask_quit is
 * the state, not ImGui's popup stack: a question left open by F2 is gone
 * when the menu opens again.
 * To-do 272: no answer counts in its first QUIT_ARM_SEC. On the Steam Deck,
 * with Steam's on-screen keyboard up behind the game, each A press also
 * types a Space a frame later: the A opened the question and the Space
 * pressed its No at once (the question seen only under the menu). After
 * No, the menu under it waits as long (quit_just_closed). */
static void ask_quit(void)
{
    static double opened_at;
    const char *id = TL("Close game");

    if (s_ask_quit && !ImGui::IsPopupOpen(id)) {
        ImGui::OpenPopup(id);
        opened_at = ImGui::GetTime();
    }
    if (!ImGui::BeginPopupModal(id, NULL, ImGuiWindowFlags_AlwaysAutoResize
                                | ImGuiWindowFlags_NoSavedSettings))
        return;
    s_popup_open = true;
    if (s_ask_quit) {
        const double age = ImGui::GetTime() - opened_at;
        const bool armed = age >= QUIT_ARM_SEC;
        ImGui::TextUnformatted(T("Do you want to close the game?"));
        const bool yes = ImGui::Button(TL("Yes"));
        ImGui::SameLine();
        const bool no = ImGui::Button(TL("No"));
        /* No has the pad/keyboard cursor first: a stray A does not quit. */
        ImGui::SetItemDefaultFocus();
        const bool back = ImGui::IsKeyPressed(ImGuiKey_Escape, false)
                          || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false);
        if ((yes || no || back) && !armed) {
            fprintf(stderr, "[OVERLAY] Close game question: %s %.0f ms after it "
                    "opened, ignored\n", yes ? "Yes" : no ? "No" : "Esc / B",
                    age * 1000.0);
        } else if (yes) {
            fprintf(stderr, "[OVERLAY] Close game\n");
            fflush(stderr);
            PostMessageA(s_hwnd, WM_CLOSE, 0, 0);
        } else if (no || back) {
            s_ask_quit = false;
            s_quit_closed_at = ImGui::GetTime();
        }
    }
    if (!s_ask_quit)
        ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

/* A box of the game's (normalised, y up) under the mouse (back-buffer px), grown by a third
 * of its height round it. */
static bool quit_box_hit(const float *b, unsigned w, unsigned h, ImVec2 m)
{
    const float x0 = (b[0] + 1.0f) * 0.5f * (float)w, x1 = (b[2] + 1.0f) * 0.5f * (float)w;
    const float y0 = (1.0f - b[3]) * 0.5f * (float)h, y1 = (1.0f - b[1]) * 0.5f * (float)h;
    const float g = (y1 - y0) / 3.0f;
    return m.x >= x0 - g && m.x <= x1 + g && m.y >= y0 - g && m.y <= y1 + g;
}

/* To-do 298: the main menu's quit question drawn by the game (recomp_manual.c qp_*, the
 * page's own question box); here only its answer. Slot 1's pad as ImGui gets it (the D-pad
 * and the left stick one set of directions), the menus' keys (controls.c s_menu: A / D and
 * the arrows move, E / Space / Enter choose, Q / Esc / Backspace go back) and the mouse (Yes
 * / No where the game drew them: hovering picks, a click answers, a right click is No). Yes
 * on the left, No on the right; No has the cursor first. As ask_quit: no answer in its first
 * QUIT_ARM_SEC (to-do 272); after its No it fades out for QUIT_ARM_SEC with the game still
 * held, so a press right after (the Deck's Space) reaches nothing. Not drawn by the game
 * within half a second (the page gone: a load): the ImGui question takes over. */
static void ask_quit_game(unsigned w, unsigned h)
{
    ImGuiIO &io = ImGui::GetIO();
    const double now = ImGui::GetTime(), age = now - s_quit_opened_at;
    float yb[4], nb[4];

    s_popup_open = true;                /* B and Esc are its, not the menu's close */
    if (s_quit_going_at >= 0.0) {       /* (after Yes it stays up while the window closes) */
        conker_QuitPageSet(s_quit_going_at > now ? 1 : 0, s_quit_yes);
        if (now - s_quit_going_at >= QUIT_ARM_SEC) {
            s_ask_quit = false;
            s_quit_closed_at = now;
        }
        return;
    }
    conker_QuitPageSet(1, s_quit_yes);
    if (age > 0.5 && conker_QuitPageAge() > 400u) {
        fprintf(stderr, "[OVERLAY] Close game question: the game hasn't drawn it (last %u ms "
                "ago): the ImGui question instead\n", conker_QuitPageAge());
        conker_QuitPageSet(0, 0);
        s_quit_game = false;
        return;
    }
    const bool boxes = conker_QuitPageBoxes(yb, nb) != 0;
    const ImVec2 m = io.MousePos;
    const bool left = ImGui::IsKeyPressed(ImGuiKey_GamepadDpadLeft, false)
                      || ImGui::IsKeyPressed(ImGuiKey_LeftArrow, false)
                      || ImGui::IsKeyPressed(ImGuiKey_A, false);
    const bool right = ImGui::IsKeyPressed(ImGuiKey_GamepadDpadRight, false)
                       || ImGui::IsKeyPressed(ImGuiKey_RightArrow, false)
                       || ImGui::IsKeyPressed(ImGuiKey_D, false);
    bool choose = ImGui::IsKeyPressed(ImGuiKey_GamepadFaceDown, false)
                  || ImGui::IsKeyPressed(ImGuiKey_Enter, false)
                  || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)
                  || ImGui::IsKeyPressed(ImGuiKey_Space, false)
                  || ImGui::IsKeyPressed(ImGuiKey_E, false);
    const bool back = ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false)
                      || ImGui::IsKeyPressed(ImGuiKey_Escape, false)
                      || ImGui::IsKeyPressed(ImGuiKey_Q, false)
                      || ImGui::IsKeyPressed(ImGuiKey_Backspace, false)
                      || ImGui::IsMouseClicked(ImGuiMouseButton_Right);
    int click = -1;                     /* 1 Yes, 0 No */

    /* A move: the position changed since the last frame (ImGui's MouseDelta is 0 for the
     * first event after the menu opened, which cleared the mouse). */
    static ImVec2 last(-FLT_MAX, -FLT_MAX);
    static double last_for = -1.0;      /* the question last was of */
    if (last_for != s_quit_opened_at) {
        last_for = s_quit_opened_at;
        last = ImVec2(-FLT_MAX, -FLT_MAX);
    }
    const bool moved = ImGui::IsMousePosValid(&m)
                       && (!ImGui::IsMousePosValid(&last) || m.x != last.x || m.y != last.y);
    last = m;
    if (boxes && ImGui::IsMousePosValid(&m)) {
        const bool on_yes = quit_box_hit(yb, w, h, m), on_no = !on_yes && quit_box_hit(nb, w, h, m);
        if (moved && (on_yes || on_no))
            s_quit_yes = on_yes;
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && (on_yes || on_no))
            click = on_yes ? 1 : 0;
    }
    if (age < QUIT_ARM_SEC) {
        if (choose || back || click >= 0)
            fprintf(stderr, "[OVERLAY] Close game question: %s %.0f ms after it opened, "
                    "ignored\n", back ? "Esc / B" : "an answer", age * 1000.0);
        return;
    }
    if (left)
        s_quit_yes = true;
    if (right)
        s_quit_yes = false;
    if (click >= 0) {
        s_quit_yes = click == 1;
        choose = true;
    }
    if (choose && s_quit_yes) {
        fprintf(stderr, "[OVERLAY] Close game (the game's question)\n");
        fflush(stderr);
        conker_QuitPageSet(1, 1);
        PostMessageA(s_hwnd, WM_CLOSE, 0, 0);
        s_quit_going_at = 1.0e18;       /* nothing more taken; the window closes */
        return;
    }
    if (choose || back) {
        fprintf(stderr, "[OVERLAY] Close game question: No (%s)\n",
                back ? "Esc / B / right click" : "chosen");
        s_quit_going_at = now;
        conker_QuitPageSet(0, s_quit_yes);
    }
}

/* Before Begin: where the menu was left (settings.ini, key), else small at
 * the top left (or right), wide (in text heights) and tall (part of the
 * picture, 0 = fitted to what it holds). On the first opening, and again after
 * the picture's size changed (the window is kept in pixels): otherwise ImGui
 * keeps the window where the mouse puts it. Focus only on opening:
 * focusing the window again every frame would close a drop-down list as
 * soon as it opened. */
static void place_window(int which, const char *key, unsigned w, unsigned h,
                         float wide, float tall, bool right = false)
{
    float px = ImGui::GetFontSize(), m = h * 0.02f;
    float rx, ry, rw, rh;
    ImGuiCond cond = s_replace[which] ? ImGuiCond_Always
                                      : ImGuiCond_FirstUseEver;
    s_replace[which] = false;
    if (sscanf(settings_get(key), "%f,%f,%f,%f", &rx, &ry, &rw, &rh) == 4) {
        ImGui::SetNextWindowPos(ImVec2(rx * w, ry * h), cond);
        ImGui::SetNextWindowSize(ImVec2(rw * w, rh * h), cond);
    } else {
        ImGui::SetNextWindowPos(ImVec2(right ? (float)w - m - px * wide : m, m),
                                cond);
        ImGui::SetNextWindowSize(ImVec2(px * wide, tall * h), cond);
    }
    ImGui::SetNextWindowSizeConstraints(ImVec2(px * 12.0f, px * 5.0f),
                                        ImVec2((float)w, (float)h));
    if (s_focus) {
        ImGui::SetNextWindowFocus();
        s_focus = false;
    }
}

/* F2's tabs (to-do 11; layout user 2026-11-06; headings and order in every
 * tab: to-do 299, user 2026-11-29): Display, Graphics, Sound, Fixes, Extras.
 * w and h: the picture's size; close: set to close the menu. */
static void display_tab(unsigned w, unsigned h, bool *close)
{
    /* The picture takes the resolution's shape: there is no separate
     * widescreen option. */
    static const char *const res_values[] = {
        "auto", "auto-4:3", "native", "640x480",
        "1280x720", "1600x900", "1920x1080", "2560x1440", "3840x2160",
        /* 16:10, the Steam Deck's shape (to-do 319; found on native Linux,
         * the user 2026-12-01). */
        "1280x800", "1920x1200", "2560x1600",
        "1440x1080", "1920x1440",
    };
    static const char *const res_names[] = {
        N_("Auto (monitor shape, max 1440p)"), N_("Auto 4:3 (max 1440p)"),
        N_("Native (monitor size)"), N_("640x480 (original Xbox)"),
        "1280x720 (16:9)", "1600x900 (16:9)", "1920x1080 (16:9)",
        "2560x1440 (16:9)", N_("3840x2160 (16:9, slow)"),
        "1280x800 (16:10, Steam Deck)", "1920x1200 (16:10)", "2560x1600 (16:10)",
        "1440x1080 (4:3)", "1920x1440 (4:3)",
    };
    static const char *const mode_values[] = {
        "windowed", "borderless", "fullscreen",
    };
    static const char *const mode_names[] = {
        N_("Windowed"), N_("Borderless (instant Alt+Tab)"),
        N_("Full screen (exclusive)"),
    };
    static const char *const vsync_values[] = { "on", "off", "vrr" };
    static const char *const vsync_names[] = {
        N_("On (no tearing)"), N_("Off (lowest delay, may tear)"),
        N_("G-Sync / FreeSync (VRR)"),
    };
    /* To-do 497 (1.2.0, approved 2026-12-21): 144, 165 and 240 for everyone; uncapped is listed with --debug
     * (to-do 101, user 2026-11-06). Highest: the most of 30-240 the monitor can show (to-do 435). */
    static const char *const fps_values[] = {
        "30", "60", "90", "120", "144", "165", "240", "highest", "uncapped",
    };
    static const char *const fps_names[] = {
        N_("30 fps (original)"), "60 fps", "90 fps", "120 fps", "144 fps", "165 fps", "240 fps",
        N_("Highest (for the monitor)"), "Uncapped (debug)",
    };
    /* RECOMP_LANGUAGE: the toolkit's answer to XGetLanguage, read once. */
    static const char *const lang_values[] = { "english", "french", "german",
                                               "italian", "spanish",
                                               "japanese" };
    /* Each in its own name (to-do 229, user 2026-11-17); Japanese in
     * English when Windows has no Japanese font to draw it. */
    const char *const lang_names[] = { "English", "Fran\xC3\xA7" "ais", "Deutsch",
                                       "Italiano", "Espa\xC3\xB1" "ol",
                                       ui_text_japanese_font()
                                           ? "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E"
                                           : "Japanese" };
    static const char *const ui_values[] = { "auto", "english", "french", "german",
                                             "italian", "spanish", "japanese" };
    const char *const ui_names[] = { N_("Same as Text language"), lang_names[0],
                                     lang_names[1], lang_names[2], lang_names[3],
                                     lang_names[4], lang_names[5] };
    (void)w; (void)h; (void)close;

    /* Headings: to-do 299 (user 2026-11-29): Screen, HDR, HUD, Speech bubbles,
     * Language (under Speech bubbles, above On screen: the user's), On screen. */
    section(N_("Screen"));
    choice(N_("Display mode"), "display_mode", mode_values, mode_names,
           (int)(sizeof(mode_values) / sizeof(mode_values[0])), true);
    choice(N_("Render resolution"), "render_resolution", res_values, res_names,
           (int)(sizeof(res_values) / sizeof(res_values[0])), true);
    choice(N_("Frame rate"), "frame_rate", fps_values, fps_names,
           settings_debug() ? 9 : 8, true);
    /* The dip fix at 30 is on by default and a debug choice (user
     * 2026-10-22); 60 and above always have it. */
    if (settings_debug() && !strcmp(settings_get("frame_rate"), "30")) {
        checkbox("Keep speed in slowdowns (debug)", "slowdown_fix", true);
        note(N_("    Off = original (runs fast when the frame rate dips)"));
    }
    choice(N_("VSync"), "vsync", vsync_values, vsync_names,
           (int)(sizeof(vsync_values) / sizeof(vsync_values[0])), true);
    section(N_("HDR"));
    /* To-do 239 (user 2026-11-17: in the Display tab; the defaults confirmed
     * at the user's monitor 2026-11-27). Greyed out where Windows HDR is off
     * for the window's monitor (the launcher can't tell: it shows the row).
     * The three levels are F2's only: they need the picture in front of
     * you, and 0 means "automatic", which the launcher's sliders don't
     * have. The red HUD mask is a --debug choice. */
    {
        static const char *const hdr_values[] = { "off", "on", "mask" };
        static const char *const hdr_names[] = {
            N_("Off"), N_("On (HDR10)"), "On, HUD mask in red (debug)",
        };
        float peak = 0.0f, white = 0.0f;
        const bool windows_hdr = xbox_HdrDisplay(&peak, &white) != 0;
        begin_needs("windows_hdr", !windows_hdr && !s_dump);
#ifndef _WIN32
        /* Native Linux (N3.10): the desktop's HDR, not Windows'. */
        choice(N_("HDR"), "hdr", hdr_values, hdr_names, settings_debug() ? 3 : 2,
               true,
               N_("HDR10: the brightest parts of the 3D picture (sun, lamps, gunfire, "
                  "glints) shine brighter than white, while the HUD, text and menus "
                  "stay at the paper white. Needs HDR on for the monitor in the "
                  "desktop's display settings"));
        end_needs();
        if (!s_dump && !windows_hdr)
            note(N_("    HDR is off for this screen: turn it on in the desktop's "
                    "display settings to use it"));
#else
        choice(N_("HDR"), "hdr", hdr_values, hdr_names, settings_debug() ? 3 : 2,
               true,
               N_("HDR10: the brightest parts of the 3D picture (sun, lamps, gunfire, "
                  "glints) shine brighter than white, while the HUD, text and menus "
                  "stay at the paper white. Needs Windows HDR on for the monitor"));
        end_needs();
        if (!s_dump && !windows_hdr)
            note(N_("    Windows HDR is off for this screen: turn on \"Use HDR\" in "
                    "Windows' display settings to use it"));
#endif
        if (!s_dump) {
            begin_needs("hdr", !xbox_HdrActive());
#ifndef _WIN32
            slider(N_("Paper White"), "hdr_paper_white", 80.0f, 500.0f, "0",
                   "%.0f nits",
                   N_("Back to the default (the desktop's SDR brightness)"),
                   NULL, -1, white > 0.0f ? white : 200.0f,
                   N_("%.0f nits (desktop)"));
#else
            slider(N_("Paper White"), "hdr_paper_white", 80.0f, 500.0f, "0",
                   "%.0f nits",
                   N_("Back to the default (the same as Windows' SDR content "
                      "brightness)"),
                   NULL, -1, white > 0.0f ? white : 200.0f,
                   N_("%.0f nits (Windows)"));
#endif
            slider(N_("Peak Brightness"), "hdr_peak", 100.0f, 2000.0f, "0",
                   "%.0f nits",
                   N_("Back to the default (what the monitor says it can show)"),
                   NULL, -1, peak > 0.0f ? peak : 400.0f,
                   N_("%.0f nits (monitor)"));
            slider(N_("Highlight Stretch"), "hdr_stretch", 0.0f, 100.0f, "50",
                   "%.0f %%", N_("Back to the default (50 %)"));
            end_needs();
        }
    }
    /* To-dos 152-154 (user 2026-11-09). */
    section(N_("HUD"));
    checkbox(N_("Hide HUD"), "hide_hud", true,
             N_("Energy, lives, money, the counters and the weapon sight hidden "
                "while playing"));
    /* To-do 493 (the user 2026-12-22): off by default. */
    checkbox(N_("Air meter"), "air_meter", true,
             N_("A bar beside Conker's head under water that empties from the top as his air runs out"));

    /* To-do 237 (user 2026-11-27: HUD Shape and HUD Placement; then bubbles and
     * the pause screen on rows of their own); HUD Placement greyed out while
     * stretched. Names and order (user 2026-11-28): Correct (4:3) / Stretched,
     * Widescreen (stretched) / 4:3 for the pause screen, the default on top;
     * the setters take the value (1 = 4:3), not the row. */
    static const char *const hs_values[] = { "4:3", "stretched" };
    static const char *const hs_names[] = { N_("Correct"), N_("Stretched") };
    static const char *const ps_values[] = { "stretched", "4:3" };
    static const char *const ps_names[] = { N_("Widescreen"), "4:3" };
    choice(N_("HUD Shape"), "hud_shape", hs_values, hs_names,
           (int)(sizeof(hs_values) / sizeof(hs_values[0])), true,
           N_("On a picture wider than 4:3: the HUD and on-screen texts in their "
              "original shape instead of stretched to the picture's width"));
    begin_needs("hud_shape", strcmp(settings_get("hud_shape"), "4:3") != 0);
    static const char *const hs_43[] = { "4:3" };
    dump_needs_on(hs_43, 1);
    slider(N_("HUD Placement"), "hud_area", 0.0f, 100.0f, "100", "%.0f %%",
           N_("Back to the default (100 %: the screen's edges; 0 %: the 4:3 area "
              "in the middle)"));
    end_needs();
    choice(N_("Pause Screen"), "pause_screen", ps_values, ps_names,
           (int)(sizeof(ps_values) / sizeof(ps_values[0])), true,
           N_("On a picture wider than 4:3: Widescreen fills the screen (with HUD "
              "Shape Correct its pictures and words keep their own shape); 4:3 keeps "
              "its original shape, with black bars at the sides"));
    /* To-do 242 (the multiplayer release): the kill list and the names over
     * players overlap at 720p; each its own size, or off (user 2026-11-16). */
    static const char *const mp_size_values[] = { "0", "50", "75", "100", "125", "150" };
    static const char *const mp_size_names[] = { N_("Off"), "50 %", "75 %", "100 %",
                                                 "125 %", "150 %" };
    /* To-do 545 (the user 2026-12-28): its own screen, in place of F2. */
    colour_row(N_("HUD Colour"), "mp_hud_colour",
               N_("Multiplayer: the colour of the timer, health, weapons and radar, in place of the game's blue"));
    choice(N_("Kill list size"), "mp_killfeed_scale", mp_size_values, mp_size_names,
           (int)(sizeof(mp_size_values) / sizeof(mp_size_values[0])), true,
           N_("Multiplayer: the list of who killed whom in the top left corner. "
              "100 % is the game's size"));
    choice(N_("Name tag size"), "mp_tag_scale", mp_size_values, mp_size_names,
           (int)(sizeof(mp_size_values) / sizeof(mp_size_values[0])), true,
           N_("Multiplayer: the names and icons over other players. 100 % is the "
              "game's size; Off hides them (the energy bars stay)"));
    /* To-do 480 (the user 2026-12-20): multiplayer's own two, off by default. */
    checkbox(N_("Hide HUD in multiplayer"), "mp_hide_hud", true,
             N_("Multiplayer: the timer, scores, health, weapon, radar, kill list and the names over players hidden "
                "in a match. The crosshair has its own"));
    checkbox(N_("Score line"), "score_line", true,
             N_("Free for All and Gun Game: your place and kills (or weapon) in a small line at the bottom right, and a "
                "word when you take or lose the lead"));
    checkbox(N_("Hide Crosshair"), "mp_hide_crosshair", true,
             N_("Multiplayer: the crosshair hidden in a match; a scope keeps its view"));
    /* To-do 406 (the user 2026-12-08: "toggleable by players, on by default"). */
    checkbox(N_("Name filter"), "mp_name_filter", true,
             N_("Multiplayer: other players' names with a slur or hateful words in them show those "
                "letters as * (the lobby, scoreboards, kill list and name tags; swearing is left alone)"));
    /* To-do 536 (the user 2026-12-25): off by default. */
    checkbox(N_("Take Over as Host"), "host_takeover", true,
             N_("Public games: if the host leaves, this PC may take the match over, so it goes on for everyone. It "
                "shares your internet address with the other players, as hosting does"));
    /* To-do 486 (approved 2026-12-21): off by default. */
    checkbox(N_("Streamer mode"), "streamer_mode", true,
             N_("Room codes and server passwords shown as stars on screen (the lobby, the Join page, the keypads, "
                "the pause menu): a code holds the host's address. Copy and Paste still use the real code"));
    /* The user 2026-12-22: shown while Streamer mode is on, off by default. */
    if (dumping() || !strcmp(settings_get("streamer_mode"), "1")) {
        ImGui::Indent();
        s_dump_parent = "streamer_mode";
        checkbox(N_("Hide Server Name"), "streamer_hide_name", true,
                 N_("The name of your server, and of the one you join, shown as stars too"));
        s_dump_parent = NULL;
        ImGui::Unindent();
    }
    /* To-do 53 step 5 (user 2026-11-27). */
    checkbox(N_("Sharper Text and Buttons"), "sharp_gui", true,
             N_("The game's letters and button pictures made sharper on this PC from "
                "your own game files. Texture packs you turn on still win"));
    section(N_("Speech bubbles"));
    /* To-do 183 (user 2026-11-10). */
    checkbox(N_("Hide Speech Bubbles"), "hide_bubbles", true,
             N_("Speech bubbles hidden, in cutscenes and in play (photo mode's "
                "HUD key hides them anyway)"));
    /* To-do 53, in conker_SetWideBubbles's order. */
    static const char *const wb_values[] = { "auto", "on", "off" };
    static const char *const wb_names[] = {
        N_("Auto (wider than 4:3)"), N_("On"), N_("Off (original)"),
    };
    choice(N_("Wide Speech Bubbles"), "wide_bubbles", wb_values, wb_names,
           (int)(sizeof(wb_values) / sizeof(wb_values[0])), true,
           N_("Speech bubbles up to 27 letters wide and 6 lines tall, so a long "
              "line shows at once instead of scrolling (the original: 20 letters, "
              "4 lines). Auto: while the picture is wider than 4:3. From the next "
              "bubble"));
    choice(N_("Bubble Shape"), "bubble_shape", hs_values, hs_names,
           (int)(sizeof(hs_values) / sizeof(hs_values[0])), true,
           N_("On a picture wider than 4:3: speech bubbles in their original shape "
              "instead of stretched to the picture's width"));
    section(N_("Language"));
    /* Was "Text and menus" under its own Language heading (to-do 11). */
    choice(N_("Text language"), "language", lang_values, lang_names,
           (int)(sizeof(lang_values) / sizeof(lang_values[0])), false);
    note(N_("    Voices are English in every language"));
    /* To-do 229: this port's own menus, at once. */
    choice(N_("Menu language"), "ui_language", ui_values, ui_names,
           (int)(sizeof(ui_values) / sizeof(ui_values[0])), true,
           N_("The language of this port's own menus: F2, F3, photo mode and the "
              "F1 line (the game's own menus follow Text language)"));
    if (!ui_text_japanese_font() && !s_dump
        && !_stricmp(settings_get("ui_language"), "japanese"))
#ifndef _WIN32
        note(N_("    No Japanese font found on this PC: shown in English. Installing one (for example Noto Sans CJK) "
                "gives you Japanese menus"));
#else
        note(N_("    No Japanese font found in Windows: shown in English"));
#endif
    section(N_("On screen"));
    checkbox(N_("Speedrun Timer"), "speedrun_timer", true,
             N_("Game time without loads from a new game, in the top right "
                "corner: the total and the current chapter's part"));
    /* Shown while the timer is on (user 2026-11-09); the dump lists it
     * under its parent. */
    if (dumping() || strcmp(settings_get("speedrun_timer"), "0")) {
        ImGui::Indent();
        s_dump_parent = "speedrun_timer";
        checkbox(N_("Time cutscenes"), "speedrun_cutscenes", true,
                 N_("The timer runs while a cutscene plays (off: it stops for "
                    "them)"));
        /* To-do 506 (approved 2026-12-21): off by default. */
        checkbox(N_("LiveSplit"), "livesplit", true,
                 N_("LiveSplit (the splits program, if it is running) follows the timer: it starts and resets with a "
                    "new game, takes the game time without loads and splits at each chapter part. Windows only"));
        s_dump_parent = NULL;
        ImGui::Unindent();
    }
    checkbox(N_("Input Display"), "input_display", true,
             N_("Controller 1 drawn in the bottom left corner: buttons, sticks "
                "and triggers as you press them (keys bound to it show as the "
                "buttons they press)"));
    /* To-do 270 (user 2026-11-20). */
    checkbox(N_("Show cursor for touch"), "touch_cursor", true,
             N_("The mouse pointer shows on the game's menus after a tap on a "
                "touchscreen too (off: only a mouse or a trackpad shows it; "
                "this port's own menus always show it)"));
    /* To-do 492 (approved 2026-12-21). */
    checkbox(N_("Saving icon"), "save_icon", true,
             N_("A small turning ring in the bottom right corner for a moment while the game writes your story save, "
                "so you know not to close it then"));
    /* To-do 490 (approved 2026-12-21): off by default. */
    checkbox(N_("Pause in the background"), "pause_on_focus_loss", true,
             N_("Single player: the game pauses as with P while another window is in front, and goes on when you "
                "come back. Not in multiplayer, nor with Control when out of focus on"));
}

static void presets_choice(void);

/* Was "Picture" until 0.3.1 (user 2026-11-11): render scale, upscaler and
 * texture filtering came over from Display, under the quality preset. */
/* To-do 219 (#22; user 2026-11-16): the Pop-in Fix (F2 Fixes until 0.3.4)
 * is Extended; its parts are shown while it is chosen (user 2026-10-31).
 * The dump always lists them: the launcher shows and hides them by their
 * parent's value. In conker_SetDetailDistance's order. */
static void character_foliage_detail_choice(void)
{
    static const char *const values[] = { "low", "original", "extended" };
    static const char *const names[] = {
        N_("Low (faster)"), N_("Original (as on the Xbox)"), N_("Extended (no pop-in)"),
    };
    choice(N_("Character & foliage detail"), "character_foliage_detail", values,
           names, 3, true,
           N_("How far away characters, grass and fur keep their detail. "
              "Low: characters hide, fur and grass thin out and far characters "
              "switch to a simpler model sooner than on the Xbox (faster, but "
              "far enemies are harder to see). Original: as on the Xbox. "
              "Extended: no pop-in (grass, fur and characters at full detail at "
              "any distance), and far characters keep their full model twice "
              "as far"));
    if (dumping()
        || !_stricmp(settings_get("character_foliage_detail"), "extended")) {
        ImGui::Indent();
        s_dump_parent = "character_foliage_detail";
        s_dump_parent_value = "extended";
        checkbox(N_("Grass & flowers"), "popin_grass", true,
                 N_("Grass keeps waving and flowers never thin out or vanish "
                    "with distance"));
        checkbox(N_("Characters"), "popin_characters", true,
                 N_("Characters no longer fade out far from the camera"));
        checkbox(N_("Fur"), "popin_fur", true,
                 N_("Fur stays full at any distance instead of thinning out"));
        checkbox(N_("Ambient Particles (experimental)"), "popin_particles", true,
                 N_("Falling leaves, fluff and dust fill the whole area instead "
                    "of only a small box around the camera"));
        if (dumping() || strcmp(settings_get("popin_particles"), "0")) {
            ImGui::Indent();
            s_dump_parent = "popin_particles";
            s_dump_parent_value = NULL;
            slider(N_("Particle density"), "particle_density", 0.0f, 100.0f,
                   "15", "%.0f %%", N_("Back to the default (15 %)"));
            s_dump_parent = "character_foliage_detail";
            s_dump_parent_value = "extended";
            ImGui::Unindent();
        }
        s_dump_parent = NULL;
        s_dump_parent_value = NULL;
        ImGui::Unindent();
    }
}

static void graphics_tab(unsigned w, unsigned h, bool *close)
{
    static const char *const filter_values[] = {
        "off", "original", "aniso2", "aniso4", "aniso8", "aniso16",
    };
    static const char *const filter_names[] = {
        N_("Off (sharpest, shimmers far away)"), N_("Original (as on the Xbox)"),
        N_("Anisotropic 2x"), N_("Anisotropic 4x"), N_("Anisotropic 8x"),
        N_("Anisotropic 16x (sharpest steady)"),
    };
    /* As multiples (user 2026-11-07); settings.ini keeps the percent.
     * 5x-10x only with --debug (to-do 30). */
    static const char *const scale_values[] = {
        "50", "67", "75", "100", "125", "150", "200", "250", "300", "400",
        "500", "600", "700", "800", "900", "1000",
    };
    static const char *const scale_names[] = {
        N_("0.5x (fastest, softest)"), "0.67x", "0.75x", N_("1x (default)"),
        "1.25x", "1.5x", "2x", "2.5x", "3x", N_("4x (sharpest, slowest)"),
        "5x (debug)", "6x (debug)", "7x (debug)", "8x (debug)", "9x (debug)",
        "10x (debug)",
    };
    static const char *const up_values[] = { "bilinear", "fsr" };
    static const char *const up_names[] = {
        N_("Bilinear (plain, soft)"), N_("AMD FSR 1 (sharper edges)"),
    };
    static const char *const aa_values[] = { "off", "fxaa", "smaa" };
    static const char *const aa_names[] = {
        N_("Off (original)"), N_("FXAA (quick, slightly soft)"),
        N_("SMAA (cleaner edges, sharper)"),
    };
    static const char *const crt_values[] = { "off", "scanlines", "crt", "n64" };
    static const char *const crt_names[] = {
        N_("Off (original)"), N_("Scanlines"), N_("CRT (scanlines, curve, glow)"),
        N_("N64 (240 lines, 15-bit colour)"),     /* to-do 505 */
    };
    /* atoi gives conker_SetShadowRes's factor ("original": 0 = 1x). */
    static const char *const shadow_values[] = { "original", "2x", "4x",
                                                 "8x", "16x" };
    static const char *const shadow_names[] = {
        N_("Original (soft, blocky)"), "2x", N_("4x (sharper)"), N_("8x (very sharp)"),
        N_("16x (sharpest, more GPU)"),
    };
    /* In conker_SetCutsceneBlur's order. */
    static const char *const dof_values[] = {
        "off", "original", "updated", "cinematic",
    };
    static const char *const dof_names[] = {
        N_("Off (always sharp)"), N_("Original (blocky at high resolutions)"),
        N_("Updated (original look, smooth)"), N_("Cinematic (stronger, bokeh)"),
    };
    (void)w; (void)close;

    /* Headings and order: to-do 299 (user 2026-11-29). The Quality preset's
     * options first, under it. */
    section(N_("Quality"));
    presets_choice();
    choice(N_("Render scale"), "render_scale", scale_values, scale_names,
           settings_debug() ? 16 : 10, true);
    ImGui::Indent();
    /* To-do 220 (#22). */
    checkbox(N_("Automatic resolution"), "auto_resolution", true,
             N_("Lowers the render scale by itself when the graphics card can't "
                "keep up with the frame rate, and raises it again when it can: "
                "never above the render scale chosen here, never below 0.5x. "
                "Helps only when the graphics card is what slows the game (F1 "
                "pressed three times shows what does)"));
    {
        /* The size the game is drawn at, and when the toolkit capped it
         * (texture size, video memory), the multiple that is. */
        unsigned dw, dh;
        int pct = xbox_RenderScaleSize(&dw, &dh);
        char buf[320], x[16];
        if (ar_on() && s_ar_cur && s_ar_cur < s_ar_top)
            snprintf(buf, sizeof(buf), T("    Drawn at %ux%u now: lowered to %s"
                     " by Automatic resolution"), dw, dh,
                     ar_x(s_ar_cur, x, sizeof x));
        else if (pct < atoi(settings_get("render_scale")))
            snprintf(buf, sizeof(buf), T("    Drawn at %ux%u: capped at %.2gx,"
                     " the largest the renderer and this graphics card take"
                     " here"), dw, dh, pct / 100.0);
        else
            snprintf(buf, sizeof(buf), T("    Drawn at %ux%u"), dw, dh);
        note(buf);
    }
    choice(N_("Upscaler (render scale below 1x)"), "upscaler", up_values,
           up_names, (int)(sizeof(up_values) / sizeof(up_values[0])), true);
    ImGui::Unindent();
    choice(N_("Anti-aliasing"), "antialiasing", aa_values, aa_names,
           (int)(sizeof(aa_values) / sizeof(aa_values[0])), true);
    /* To-do 299 (user 2026-11-29): beside anti-aliasing; the reset goes to the
     * default (100 %), as the other sliders' do. */
    slider(N_("Sharpening"), "sharpen", 0.0f, 100.0f, "100", "%.0f %%",
           N_("Back to the default (100 %)"));
    choice(N_("Texture filtering"), "texture_filter", filter_values, filter_names,
           (int)(sizeof(filter_values) / sizeof(filter_values[0])), true);
    character_foliage_detail_choice();
    /* To-do 65 (multiplayer): beside the detail it belongs with. */
    checkbox(N_("Distant players: animate every frame"), "mp_full_anim", true,
             N_("Multiplayer: players far away move as smoothly as near ones "
                "(the Xbox posed far players only every 2nd to 8th frame)"));
    /* To-do 314 (the user 2026-12-06: on by default, beside Distant players). */
    checkbox(N_("Detailed multiplayer characters"), "mp_detail", true,
             N_("Multiplayer: players near you are drawn with the finer, furred models of the "
                "class select (turned on during a match: from the next match)"));

    section(N_("Lighting & shadows"));
    choice(N_("Shadows"), "shadow_resolution", shadow_values, shadow_names,
           (int)(sizeof(shadow_values) / sizeof(shadow_values[0])), true);
    /* To-do 105: the game's own shadows at original, nothing to soften. To-do
     * 299: greyed in the launcher too, and the reset goes to the default. */
    begin_needs("shadow_resolution",
                !_stricmp(settings_get("shadow_resolution"), "original"));
    dump_needs_on(shadow_values + 1, 4);
    slider(N_("Shadow softness"), "shadow_softness", 0.0f, 100.0f, "50",
           "%.0f %%", N_("Back to the default (50 %)"));
    end_needs();
    checkbox(N_("Smooth world shadows"), "smooth_world_shadows", true,
             N_("The shadows baked into the levels (fences, plants, buildings) "
                "read smoothly instead of as blocky steps. Off = as the "
                "original"));
    /* To-do 531: works with Smooth world shadows off too, so never greyed. */
    slider(N_("World shadow depth"), "world_shadow_depth", 0.0f, 200.0f, "100",
           "%.0f %%", N_("Back to the original (100 %)"));
    /* To-do 52 (0.7.0): the sliders greyed out while it is off. */
    checkbox(N_("Ambient occlusion"), "ambient_occlusion", true,
             N_("Darkens creases and corners where light can't reach: under "
                "fences, between rocks, at the foot of walls. Characters, grass "
                "and water are not darkened. Costs some GPU time. Off = as the "
                "original"));
    ImGui::Indent();
    begin_needs("ambient_occlusion",
                !strcmp(settings_get("ambient_occlusion"), "0"));
    slider(N_("AO strength"), "ao_strength", 0.0f, 100.0f, "50", "%.0f %%",
           N_("Back to the default (50 %)"));
    slider(N_("AO radius"), "ao_radius", 10.0f, 100.0f, "50", "%.0f",
           N_("Back to the default (50)"));
    end_needs();
    ImGui::Unindent();
    /* To-do 51 (0.7.0; user 2026-11-25: after the AO sliders, on by
     * default, off on the Low preset). */
    checkbox(N_("Per-pixel character lighting"), "per_pixel_lighting", true,
             N_("Light and shadow on characters worked out per pixel: no "
                "light edges crawling along tails and arms; soft edges on the "
                "shadows characters cast on each other. Off = as the "
                "original"));
    /* To-do 529: drawn by the per-pixel lighting, so greyed without it. */
    ImGui::Indent();
    begin_needs("per_pixel_lighting",
                !strcmp(settings_get("per_pixel_lighting"), "0"));
    slider(N_("Rim light"), "rim_light", 0.0f, 100.0f, "30", "%.0f %%",
           N_("Back to the default (30 %)"));
    end_needs();
    ImGui::Unindent();

    section(N_("Brightness & colour"));
    {
        static const char *const orig = N_("Back to the original (1.00)");
        slider(N_("Gamma"), "gamma", 0.5f, 1.5f, "1", "%.2f", orig);
        slider(N_("Contrast"), "contrast", 0.5f, 1.5f, "1", "%.2f", orig);
        slider(N_("Saturation"), "saturation", 0.0f, 2.0f, "1", "%.2f", orig);
        /* To-do 236: + = greyer blacks (user 2026-11-25). No "%+" in the
         * format: ImGui takes the step from it, and a flag before the
         * precision leaves pad and arrow-key steps stuck at 0. */
        slider(N_("Black level"), "black_level", -20.0f, 20.0f, "0",
               "%.0f %%", N_("Back to the original (0 %)"));
        /* To-do 494 (approved 2026-12-21): off by default. */
        static const char *const cvd_values[] = { "off", "protanopia", "deuteranopia", "tritanopia" };
        static const char *const cvd_names[] = { N_("Off"), N_("Protanopia (red)"), N_("Deuteranopia (green)"),
                                                 N_("Tritanopia (blue)") };
        choice(N_("Colour-blind filter"), "colour_blind", cvd_values, cvd_names,
               (int)(sizeof(cvd_values) / sizeof(cvd_values[0])), true);
        ImGui::Indent();
        begin_needs("colour_blind", !_stricmp(settings_get("colour_blind"), "off"));
        dump_needs_on(cvd_values + 1, 3);
        slider(N_("Filter strength"), "colour_blind_strength", 0.0f, 100.0f, "100", "%.0f %%",
               N_("Back to the default (100 %)"));
        end_needs();
        ImGui::Unindent();
    }

    section(N_("Screen effects"));
    slider(N_("Glow (the game's own)"), "glow", 0.0f, 100.0f, "100",
           "%.0f %%", N_("Back to the original (100 %)"));
    /* To-do 496 (approved 2026-12-21). */
    slider(N_("Screen shake"), "screen_shake", 0.0f, 100.0f, "100",
           "%.0f %%", N_("Back to the original (100 %)"));
    /* To-do 516: off by default. */
    slider(N_("Film grain"), "film_grain", 0.0f, 100.0f, "0",
           "%.0f %%", N_("Back to the original (0 %)"));
    slider(N_("Colour fringing"), "colour_fringing", 0.0f, 100.0f, "0",
           "%.0f %%", N_("Back to the original (0 %)"));
    checkbox(N_("Fog"), "fog", true,
             N_("The distance fog that fades far scenery into the level's "
                "colour. Off = far scenery as clear as near (the level's far "
                "end may show). Under water, Underwater Fog decides"));
    checkbox(N_("Haze"), "screen_haze", true,
             N_("The mist or colour wash in some levels. Off = a clear view "
                "(e.g. no green gas in Chemical Warfare)"));
    checkbox(N_("Vignette"), "vignette", true,
             N_("The dark corners round the picture in some levels. Off = "
                "the picture as bright at the edges as in the middle"));
    /* To-do 235 (0.7.0): the slider greyed out while it is off. */
    checkbox(N_("Camera motion blur"), "motion_blur", true,
             N_("Blurs the picture during quick camera turns, as a film camera "
                "would; slow turns and the middle of the screen stay sharp. "
                "Not in the main menu, photo mode or split screen. Costs some "
                "GPU time while turning. Off = as the original"));
    ImGui::Indent();
    begin_needs("motion_blur", !strcmp(settings_get("motion_blur"), "0"));
    slider(N_("Motion blur strength"), "motion_blur_strength", 0.0f, 100.0f,
           "50", "%.0f %%", N_("Back to the default (50 %)"));
    end_needs();
    ImGui::Unindent();

    section(N_("Water"));
    {
        /* To-do 55 (0.8.0; user 2026-11-14: one choice; Clear + ripples
         * joins with step 4). The detail greyed out with Original. */
        /* Ultra Clear: user 2026-11-28 (clear at depth 600, ultra 1500). */
        static const char *const wt_values[] = { "original", "clear", "ultra" };
        static const char *const wt_names[] = {
            N_("Original (as on the Xbox)"),
            N_("Clear (the bed shows where it is shallow)"),
            N_("Ultra Clear (you see deep into the water)"),
        };
        static const char *const wd_values[] = { "half", "full" };
        static const char *const wd_names[] = {
            N_("Half (softer, faster)"), N_("Full (sharpest)"),
        };
        /* Coloured fluids (step 3, 2026-11-28): the same two choices; the
         * ripples (step 5) come with them too. */
        choice(N_("Water"), "water", wt_values, wt_names, 3, true,
               N_("How water looks. Clear: you see the bed sharply where the "
                  "water is shallow; deep water keeps its colour. Sewage, "
                  "slime and prune juice get clearer the same way. Ultra "
                  "Clear: you see much deeper into the water. Rivers, lakes "
                  "and the sea get fine ripples that drift with the current "
                  "(stronger with Ultra Clear)"));
        ImGui::Indent();
        begin_needs("water", !_stricmp(settings_get("water"), "original"));
        static const char *const wt_on[] = { "clear", "ultra" };
        dump_needs_on(wt_on, 2);
        choice(N_("Water detail"), "water_detail", wd_values, wd_names, 2,
               true,
               N_("With Clear or Ultra Clear: the picture of the bed under the "
                  "water and fluids at full size or half. Half is softer and "
                  "faster on a weak graphics card"));
        /* Step 4 (user 2026-11-28: its own row, greyed out with Original). */
        checkbox(N_("Ripples"), "water_ripples", true,
                 N_("With Clear or Ultra Clear: rings spread on the water round "
                    "Conker and other characters as they swim, wade or jump "
                    "in, and where drops land"));
        /* To-do 525. */
        slider(N_("Light ripples"), "water_light", 0.0f, 100.0f, "40",
               "%.0f %%", N_("Back to the default (40 %)"));
        end_needs();
        ImGui::Unindent();
    }
    /* To-do 526: with any water, also Original. */
    checkbox(N_("Wet fur"), "wet_fur", true,
             N_("Characters who swam come out of the water darker and shiny, "
                "and dry in about 8 seconds. The shine needs Per-pixel "
                "character lighting. Off = as the original"));
    checkbox(N_("Screen drops"), "screen_drops", true,
             N_("Water and blood drops on the screen and the streaks they "
                "leave. Off = a clean screen"));
    checkbox(N_("Underwater Fog"), "underwater_fog", true,
             N_("The murky water colour while the camera is under water. Off "
                "= clear water"));
    checkbox(N_("Underwater Shimmer"), "underwater_overlay", true,
             N_("The shimmering haze round Conker under water, which shows as "
                "a band at eye level. Off = a clear view under water"));
    /* Poo Fix in F2 Fixes until 0.8.0; to-do 299 (user 2026-11-29): Poo Tint,
     * under the Underwater Shimmer it tints, greyed out while that is off. */
    ImGui::Indent();
    begin_needs("underwater_overlay",
                !strcmp(settings_get("underwater_overlay"), "0"));
    checkbox(N_("Poo Tint"), "poo_fix", true,
             N_("Under the poo after the Bull fight, the haze is brown to "
                "match instead of a blue band. Off = the original. Normal "
                "water is never changed. Needs Underwater Shimmer on"));
    end_needs();
    ImGui::Unindent();

    section(N_("Cutscenes & movies"));
    checkbox(N_("Cutscenes in 4:3"), "cutscenes_43", true,
             N_("Story cutscenes in the original 4:3 shape with black bars at "
                "the sides. Off = they fill the window as gameplay does"));
    choice(N_("Cutscene blur"), "cutscene_blur", dof_values, dof_names,
           (int)(sizeof(dof_values) / sizeof(dof_values[0])), true);
    {
        /* To-do 54 (0.7.0). Values in xbox_SetMovieUpscale's order. */
        static const char *const mv_values[] = { "original", "fsr" };
        static const char *const mv_names[] = {
            N_("Original (plain stretch, soft)"),
            N_("AMD FSR 1 (sharper edges)"),
        };
        choice(N_("Movie upscaling"), "movie_upscale", mv_values, mv_names,
               2, true,
               N_("How the movies (boot intro, idle demo, multiplayer "
                  "briefings) are enlarged to the window. AMD FSR 1: sharper "
                  "edges and smooth colour edges. Original: the original's "
                  "plain stretch, softer. Story cutscenes are drawn by the "
                  "game and stay as they are"));
    }
    checkbox(N_("Stretch FMV"), "stretch_fmv", true,
             N_("The movies (boot intro, idle demo, multiplayer briefings) "
                "stretched to the window. Off = their own 4:3 shape with black "
                "bars at the sides. Story cutscenes: Cutscenes in 4:3"));

    section(N_("Retro"));
    choice(N_("CRT / scanlines"), "crt", crt_values, crt_names,
           (int)(sizeof(crt_values) / sizeof(crt_values[0])), true);
    /* To-do 299: greyed out while CRT is off (in the launcher too). */
    ImGui::Indent();
    begin_needs("crt", !_stricmp(settings_get("crt"), "off"));
    dump_needs_on(crt_values + 1, 3);   /* scanlines, crt, n64 */
    slider(N_("CRT strength"), "crt_strength", 0.0f, 100.0f, "50", "%.0f %%",
           N_("Back to the default (50 %)"));
    end_needs();
    ImGui::Unindent();
    if (_stricmp(settings_get("crt"), "off") && _stricmp(settings_get("crt"), "n64") && h < 960) {   /* N64: no scanlines */
        /* The toolkit fades them out below 2 pixels per line. */
        char buf[128];
        snprintf(buf, sizeof(buf), "    The picture is %u pixels tall: "
                 "scanlines show fully from 960", h);
        note(buf);
    }
}

/* To-do 429 (428: his text goes too): the other players in this lobby or match, a tick = muted here. Nothing for the launcher's list or the
 * game-style pages: they come and go. */
static void voice_mutes(void)
{
    VoicePerson all[16];
    if (s_dump || s_collecting)
        return;
    const int n = voice_people(all, 16);
    if (!n)
        return;
    ImGui::TextUnformatted(T("Mute a player, voice and text (until you close the game):"));
    for (int i = 0; i < n; i++) {
        char label[96];
        bool on = all[i].muted != 0;
        snprintf(label, sizeof label, "%s##mute%d", all[i].name, all[i].id);
        if (all[i].talking)
            ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(176, 222, 240, 255));
        if (ImGui::Checkbox(label, &on))
            voice_mute(all[i].id, on);
        if (all[i].talking)
            ImGui::PopStyleColor();
    }
}

static void sound_tab(unsigned w, unsigned h, bool *close)
{
    static const char *const mix_values[] = {
        "xemu", "speakers", "evenodd", "front",
    };
    static const char *const mix_names[] = {
        N_("xemu (default)"), N_("speakers (wider stereo)"), "evenodd (debug)",
        "front (debug)",
    };
    (void)w; (void)h; (void)close;

    /* To-do 13 (user 2026-11-07): master, a mute per channel, Solo only
     * with --debug, a cutscene volume for everything a cutscene plays. */
    {
        static const char *const full = N_("Back to full (100 %)");
        slider(N_("Master volume"), "master_volume", 0.0f, 100.0f, "100",
               "%.0f %%", full, "master_mute");
        slider(N_("Music"), "music_volume", 0.0f, 100.0f, "100", "%.0f %%", full,
               "music_mute", 0);
        slider(N_("Effects"), "effects_volume", 0.0f, 100.0f, "100", "%.0f %%",
               full, "effects_mute", 1);
        slider(N_("Dialogue"), "dialogue_volume", 0.0f, 100.0f, "100", "%.0f %%",
               full, "dialogue_mute", 2);
        slider(N_("Other (ambience, menu sounds)"), "other_volume", 0.0f, 100.0f,
               "100", "%.0f %%", full, "other_mute", 3);
        /* User 2026-11-07: percent, the original in the middle. */
        /* No note under it (user 2026-11-07); settings.ini explains it. */
        slider(N_("Cutscene volume"), "cutscene_volume", 0.0f, 200.0f, "100",
               "%.0f %%", N_("Back to the original (100 %)"));
    }
    /* To-do 50 (0.5.0; user 2026-11-22: Full DSP the default): Processing
     * and Output switch at once (the toolkit crossfades); 5.1 from the next
     * start. */
    static const char *const proc_values[] = { "full_dsp", "standard" };
    static const char *const proc_names[] = {
        N_("Full DSP (the console's own effects)"), N_("Standard (as before 0.5.0)"),
    };
    static const char *const out_values[] = { "stereo", "headphones", "surround", "mono" };
    static const char *const out_names[] = {
        N_("Stereo (speakers)"), N_("Headphones (no speaker crosstalk)"), N_("5.1 surround"),
        N_("Mono (both sides the same)"),
    };
    const bool surround = audio_fx_output_started() == AUDIO_OUT_SURROUND;
    /* Notes for a developer's environment variable: not translated. */
    auto dnote = [](const char *text) {
        ImGui::PushStyleColor(ImGuiCol_Text,
                              ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
        ImGui::TextWrapped("%s", text);
        ImGui::PopStyleColor();
    };
    /* 5.1 can't be made by Standard (its mix is stereo per voice). */
    ImGui::BeginDisabled(surround);
    choice(N_("Processing"), "processing", proc_values, proc_names, 2, true,
           N_("Full DSP: the Xbox's own sound effects (speaker crosstalk, filters, "
              "the reverb when the game asks for it), made the way the console makes "
              "them. Standard: the sound of the versions before 0.5.0"));
    ImGui::EndDisabled();
    if (audio_fx_env_decides())
        dnote("    RECOMP_APU_PROCESSING is set, so this is not used");
    else if (surround)
        note(N_("    5.1 surround always uses Full DSP"));
#ifndef _WIN32
    choice(N_("Output"), "output", out_values, out_names, 4, true,
           N_("Stereo: speakers. Headphones: 3D sounds straight to each ear (Full DSP "
              "without its speaker crosstalk). 5.1 surround: six speakers; from the "
              "next start. Mono: both sides the same, for hearing on one side or one "
              "speaker"));
#else
    choice(N_("Output"), "output", out_values, out_names, 4, true,
           N_("Stereo: speakers. Headphones: 3D sounds straight to each ear (Full DSP "
              "without its speaker crosstalk). 5.1 surround: six speakers, or Windows "
              "Sonic / Dolby Atmos for Headphones; from the next start. Mono: both "
              "sides the same, for hearing on one side or one speaker"));
#endif
    if (audio_fx_output_env_decides())
        dnote("    RECOMP_APU_OUTPUT is set, so this is not used");
    else if (audio_fx_output_waits())
        note(N_("    To or from 5.1 surround: from the next start"));
    else if (audio_fx_output() == AUDIO_OUT_HEADPHONES && !audio_fx_processing())
        note(N_("    Standard has no speaker crosstalk, so this sounds as Stereo"));

    /* To-do 446 (user 2026-12-13: "a 2.1 stereo option for users with stereo
     * speakers and a subwoofer"): off by default, as the console's stereo.
     * 5.1 on six speakers plays the LFE on its own channel. */
    const bool six_out = speaker_test_channels() == 6;
    ImGui::BeginDisabled(six_out);
    checkbox(N_("Subwoofer channel"), "subwoofer", true,
             N_("For stereo speakers with a subwoofer (2.1), or more bass in "
                "headphones: the game's subwoofer channel, cut to bass, mixed into "
                "both sides. The original console leaves it out in stereo"));
    ImGui::EndDisabled();
    if (audio_fx_subwoofer_env_decides())
        dnote("    RECOMP_APU_SUBWOOFER is set, so this is not used");
    else if (six_out)
        note(N_("    5.1 surround plays the subwoofer on its own channel"));

    /* To-do 231: the game's cash register on each speaker the output has
     * now (six for 5.1 on a six-speaker device, else left / right; Mono:
     * both at once). A lit button plays; pressed again, it stops. Nothing
     * plays while the sound is paused (P / photo mode). */
    struct Spk { const char *label; int spk; };
    static const Spk six[] = {
        { N_("Front left"), SPK_FRONT_LEFT }, { N_("Centre"), SPK_CENTRE },
        { N_("Front right"), SPK_FRONT_RIGHT }, { N_("Back right"), SPK_BACK_RIGHT },
        { N_("Back left"), SPK_BACK_LEFT }, { N_("Subwoofer"), SPK_SUBWOOFER },
        { N_("All in turn"), SPK_ALL },
    };
    static const Spk two[] = {
        { N_("Left"), SPK_FRONT_LEFT }, { N_("Right"), SPK_FRONT_RIGHT },
        { N_("Both in turn"), SPK_ALL },
    };
    static const Spk mono[] = { { N_("Both"), SPK_BOTH } };
    const bool is_mono = audio_fx_output() == AUDIO_OUT_MONO
                         && audio_fx_output_started() != AUDIO_OUT_SURROUND;
    const Spk *b = speaker_test_channels() == 6 ? six : is_mono ? mono : two;
    const int nb = b == six ? 7 : b == mono ? 1 : 3;
    const int now = speaker_test_playing();
    ImGui::TextUnformatted(T("Speaker test"));
    ImGui::BeginDisabled(s_apu_held);
    for (int i = 0; i < nb; i++) {
        const bool lit = now == b[i].spk;
        if (i && i != 3 && i != 6)      /* three a row (the panel is narrow) */
            ImGui::SameLine();
        if (lit)
            ImGui::PushStyleColor(ImGuiCol_Button,
                                  ImGui::GetStyle().Colors[ImGuiCol_ButtonActive]);
        ImGui::PushID(b[i].spk);
        if (ImGui::Button(T(b[i].label)))
            speaker_test_start(lit ? -1 : b[i].spk);
        ImGui::PopID();
        if (lit)
            ImGui::PopStyleColor();
    }
    ImGui::EndDisabled();
    if (s_apu_held)
        note(N_("    The sound is paused (P or photo mode): unpause to test"));
    else if (b == two && audio_fx_output_started() == AUDIO_OUT_SURROUND)
        note(N_("    5.1 is folded to stereo: this sound device has two speakers"));

    /* To-do 232: Enhanced room reverb (off by default), its strength under
     * it while on (the dump lists it under its parent). Switches at once. */
    checkbox(N_("Enhanced room reverb"), "room_reverb", true,
             N_("Caves, halls, the sewer and other rooms get room sound with the "
                "game's own reverb presets, picked per level, and under water "
                "whenever Conker is. The original never turns its reverb on in "
                "story mode"));
    if (room_reverb_env_decides())
        dnote("    RECOMP_ROOM_REVERB is set, so this is not used");
    if (dumping() || strcmp(settings_get("room_reverb"), "0")) {
        ImGui::Indent();
        s_dump_parent = "room_reverb";
        slider(N_("Room reverb strength"), "room_reverb_strength", 0.0f, 100.0f,
               "100", "%.0f %%", N_("Back to full (100 %)"));
        s_dump_parent = NULL;
        ImGui::Unindent();
    }

    /* Standard's own options: --debug only since 0.5.0 (Full DSP is the
     * default; evenodd and front are for testing). */
    if (settings_debug()) {
        choice(N_("Mix"), "mix", mix_values, mix_names, 4, false);
        checkbox(N_("3D sound (HRTF)"), "hrtf", false);
    }
    checkbox(N_("Silence sound while paused"), "pause_silence", true);

    /* To-do 429: voice chat (the user's answers 2026-12-14: a microphone list, the system's default first, its volume and
     * the voices'). */
    section(N_("Voice chat"));
    checkbox(N_("Voice chat in online games"), "voice_chat", false,
             N_("Talk to the others in System Link and online games: hold the Team Voice or World Voice key "
                "(Controls, Multiplayer). Your microphone is only open while you are in such a game, and only "
                "what you say with the key held is sent"));
    if (voice_on()) {
        static const char *const talk_values[] = { "hold", "toggle" };
        static const char *const talk_names[] = { N_("Push to talk (hold the key)"),
                                                  N_("Toggle (press to open, press again to close)") };
        choice(N_("Voice keys"), "voice_talk_mode", talk_values, talk_names, 2, true,
               N_("The keys of Team Voice (T) and World Voice (Y) in Controls. On the controller: hold the "
                  "radio button (RB) for your team, tap it and then hold it for everyone"));
        if (!s_dump) {                  /* this PC's own list: nothing for the launcher's description of F2 */
            const char *values[17] = { "" }, *names[17] = { N_("The system's default") };
            const int n = 1 + voice_devices(values + 1, 16);
            for (int i = 1; i < n; i++)
                names[i] = values[i];
            choice(N_("Microphone"), "voice_device", values, names, n, true);
        }
        slider(N_("Microphone volume"), "voice_mic_volume", 0.0f, 300.0f, "100", "%.0f %%",
               N_("Back to full (100 %)"));
        slider(N_("Voices"), "voice_volume", 0.0f, 200.0f, "100", "%.0f %%", N_("Back to full (100 %)"));
        checkbox(N_("Show who is talking"), "voice_names", true, N_("The names of the players you hear, above the radar"));
    }
    /* To-do 428 (the user 2026-12-25: an on / off switch, "Yes, on by default", next to voice chat). */
    section(N_("Text chat"));
    checkbox(N_("Text chat in online games"), "text_chat", true,
             N_("Write to the others in System Link and online games: the Text Chat key (Controls, Multiplayer) opens the "
                "box, in a match Enter does too. Off: no messages are shown"));
    if (voice_on() || strcmp(settings_get("text_chat"), "0"))
        voice_mutes();                  /* one mute for both */
}

/* Headings and order: to-do 299 (user 2026-11-29): Camera, Cutscenes, Main
 * menu, Loading, then Uncensored (greyed out without the patch: last). */
static void fixes_tab(unsigned w, unsigned h, bool *close)
{
    (void)w; (void)h;

    /* To-dos 41, 227 (user 2026-11-15): on by default. */
    section(N_("Camera"));
    checkbox(N_("Unlocked Camera"), "unlocked_camera", true,
             N_("Single player: tilt the camera from straight down on Conker to "
                "looking up, zoom smoothly with the mouse wheel or D-pad up + "
                "right stick, and reset it with the zoom button (right stick "
                "click / V). Off: the original camera, where the zoom button "
                "switches between near and far"));
    /* To-do 228 (user 2026-11-15): the game's own figure (top to bottom),
     * and what it makes across the window's shape. */
    {
        char fmt[96];
        float v = roundf(slide_value(slide_for("field_of_view")));
        snprintf(fmt, sizeof(fmt), T("%%.0f\xC2\xB0 (%.0f\xC2\xB0 across)"),
                 conker_FovAcross(v));
        slider(N_("Field of view"), "field_of_view", 40.0f, 75.0f, "50", fmt,
               N_("Back to the original (50\xC2\xB0)"));
    }
    /* The camera switch (to-do 42; off = the original, user 2026-11-23): in
     * Extras until 0.8.0 as Camera Switch; to-do 299 (user 2026-11-29): here,
     * as Over-the-Shoulder Camera. */
    checkbox(N_("Over-the-Shoulder Camera"), "camera_switch", true,
             N_("The camera zoom button (right stick click, V) switches between the "
                "normal camera and over the shoulder, with nothing out or the bat / "
                "frying pan out; drawing them never changes the view. Over the "
                "shoulder with nothing out the camera stays behind Conker and the "
                "right stick or mouse turn him. The Unlocked Camera's reset on that "
                "button is off"));

    /* To-do 16 (user 2026-11-04): Hold to Skip shown while the first is
     * on; the dump always lists it, under its parent. */
    section(N_("Cutscenes"));
    checkbox(N_("Skippable Cutscenes"), "skippable_cutscenes", true,
             N_("Every story cutscene can be skipped, also the ones the game "
                "does not let you skip; a scene in parts skips one part at a "
                "time"));
    if (dumping() || strcmp(settings_get("skippable_cutscenes"), "0")) {
        ImGui::Indent();
        s_dump_parent = "skippable_cutscenes";
        checkbox(N_("Hold to Skip"), "hold_to_skip", true,
                 N_("Scenes the game does not let you skip need the skip button "
                    "held for 3 seconds (off: a press skips them)"));
        /* User 2026-11-04: a debug choice. */
        if (settings_debug())
            checkbox("Tail-shaped ring (debug)", "skip_ring_tail", true,
                     N_("The hold-to-skip ring drawn as Conker's curled-up tail"));
        s_dump_parent = NULL;
        ImGui::Unindent();
    }

    section(N_("Main menu"));
    checkbox(N_("Skip Intro"), "skip_intro", false,
             N_("Start straight at the main menu, without the logo and the "
                "intro movie. From the next start"));
    /* To-do 186 (user 2026-11-09): on by default; only with Skip Intro
     * (greyed in the launcher too since to-do 299). */
    ImGui::Indent();
    begin_needs("skip_intro", strcmp(settings_get("skip_intro"), "1") != 0);
    checkbox(N_("Skip Walk In"), "skip_walk_in", false,
             N_("With Skip Intro: no walk into the bar either, straight to the "
                "menu as when the movie is skipped (off: Conker walks in). From "
                "the next start"));
    end_needs();
    ImGui::Unindent();
    /* To-dos 150, 151 (user 2026-11-09). */
    checkbox(N_("Idle Demo"), "idle_demo", true,
             N_("The demo movie after about 2 minutes on the main menu without a "
                "press, as the original (off: it never starts)"));
    checkbox(N_("Main Menu Speed"), "main_menu_speed", true,
             N_("Above 60 fps the main menu turns between its boards and zooms "
                "into them at the original speed (off: faster, twice as fast at "
                "120)"));
    checkbox(N_("Sub-menu Speed"), "submenu_speed", true,
             N_("Above 60 fps game select and the chapter list fade at the "
                "original speed (off: faster, twice as fast at 120)"));

    section(N_("Loading"));
    /* To-do 118: the loads' wait for the old music's fade-out (on by
     * default and no longer "experimental" from 0.3.4, user 2026-11-18). */
    checkbox(N_("Fast Load"), "fast_loads", true,
             N_("Loads don't wait for the old music to fade out, so a load from "
                "the main menu takes about half a second instead of 3 or more; "
                "the music stops at once when a load starts (off: the original "
                "wait). From the next load"));
    /* To-do 26 (Fixes tab: user 2026-11-07): the game's own loading
     * screen, which the port drew but never showed. */
    checkbox(N_("Loading Screen"), "loading_screen", true,
             N_("The game's loading screen while a level loads (off: black, "
                "then the level fades in). From the next load"));

    /* The decensor patch (decensor.c): greyed out without it. */
    section(N_("Uncensored"));
    bool have_audio = decensor_available(0) != 0;
    bool have_text = decensor_available(1) != 0;
    begin_needs("decensor", !have_audio);
    checkbox(N_("Uncensored audio"), "uncensored_audio", false,
             N_("Cutscene voices and songs without the bleeps (decensor "
                "patch). Changes when the game is started again"));
    end_needs();
    begin_needs("decensor", !have_text);
    checkbox(N_("Uncensored text"), "uncensored_text", true,
             N_("Subtitles and other text without the censoring (decensor "
                "patch). Changes from the next level that loads"));
    end_needs();
    if (!have_audio && !have_text)
        note(N_("    Needs the decensor patch in a \"decensor\" folder next to "
                "the game (or paths.decensor_dir in settings.ini)"));
    /* On by default, a debug choice (user 2026-11-04); after a plain line, so
     * it does not read as part of Uncensored (to-do 299). */
    if (settings_debug()) {
        ImGui::Separator();
        checkbox("Physics at 30 Hz (debug)", "physics_30hz", true,
                 N_("Above 30 fps tails, ragdolls and cloth move at the original "
                    "speed (off: faster, 4x as fast at 120)"));
    }
}

/* Extras (the Recomp Addons of 0.6.0, to-dos 44-47; the tab's name: user
 * 2026-11-23; SPEC 10.4; addons.c): options that
 * change the game itself, all off by default (user 2026-11-16). "Unload
 * Reloaded" = undoing what Live & Reloaded changed (the user's ideas file):
 * Weapon (+ Update Cutscene), the Milk Fix, No Key Goblings. */
/* Texture packs (to-do 288 part 2c; user 2026-11-26: a button at the end of
 * Extras opens their own window). The window lists the folders in
 * textures\packs (tex_packs_list: settings.ini's order, new folders off at
 * the bottom), a box each, the top one first: it wins where two packs change
 * the same texture. A row is one Selectable, named by its pack (so its id,
 * the pad's cursor and a held row follow it when it moves). Letting go of it
 * without a move (a click, Enter, A or Space, held however long) ticks or
 * unticks it; dragging it with the mouse,
 * or holding A (or Space) and pressing up / down (the D-pad, left stick or
 * arrow keys), moves it. While A holds a row it keeps Up / Down from ImGui's
 * navigation (ActiveIdUsingNavDirMask, as a slider keeps Left / Right), so
 * the cursor stays on the row as it moves. Each change is saved and applied
 * at once (tex_packs_save), a move when the row is let go, so a drag over
 * several rows switches the packs once. The folders are read again every
 * 2 s while nothing is held, so a pack put in meanwhile shows up. Not in the
 * launcher's dump (no option helpers here): its list is in the Files tab. */
#define PACKS_MAX 64
static TexPack s_packs[PACKS_MAX];
static int s_npacks = -1;              /* -1: the textures folder is off */
static double s_packs_read_at;
static bool s_packs_moved;             /* the held row moved: save when let go */
static bool s_packs_failed;            /* the last save did not work */
static char s_packs_scroll[TEX_PACK_NAME]; /* a row moved by key: keep it in view */

static void packs_save(void)
{
    s_packs_failed = !tex_packs_save(s_packs, s_npacks);
}

/* The packs on, as settings.ini has them: the Extras line, without reading
 * the disk every frame. */
static void packs_summary(char *out, size_t size)
{
    size_t at = 0;
    out[0] = '\0';
    for (int i = 0; i < settings_pack_count(); i++)
        if (settings_pack_on(i)) {
            int k = snprintf(out + at, size - at, "%s%s", at ? ", " : "",
                             settings_pack_name(i));
            if (k < 0 || (size_t)k >= size - at) {
                out[at] = '\0';
                break;
            }
            at += (size_t)k;
        }
}

/* One row: the box, the name and a grip (or up / down arrows while the pad
 * or keys hold it). Returns -1 / +1 for a move asked this frame, 0 none;
 * *tap: let go without a move. */
static int packs_row(int i, bool *tap)
{
    ImGuiContext &g = *ImGui::GetCurrentContext();
    const ImGuiStyle &st = ImGui::GetStyle();
    TexPack &p = s_packs[i];
    const float h = ImGui::GetFrameHeight(), em = ImGui::GetFontSize();
    int move = 0;

    *tap = false;
    ImGui::PushID(p.name);
    ImGui::Selectable("##pack", false, ImGuiSelectableFlags_NoAutoClosePopups,
                      ImVec2(0.0f, h));
    const bool active = ImGui::IsItemActive();
    const bool by_mouse = active && g.ActiveIdSource == ImGuiInputSource_Mouse;
    if (ImGui::IsItemActivated())
        s_packs_moved = false;
    if (by_mouse) {
        /* Past the row's top or bottom edge: one place that way (a fast drag
         * catches up a row a frame, as ImGui's own reorder example). */
        float y = ImGui::GetIO().MousePos.y;
        if (y < ImGui::GetItemRectMin().y)
            move = -1;
        else if (y > ImGui::GetItemRectMax().y)
            move = 1;
    } else if (active) {
        g.ActiveIdUsingNavDirMask |= (1u << ImGuiDir_Up) | (1u << ImGuiDir_Down);
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadDpadUp) || ImGui::IsKeyPressed(ImGuiKey_UpArrow))
            move = -1;
        else if (ImGui::IsKeyPressed(ImGuiKey_GamepadDpadDown)
                 || ImGui::IsKeyPressed(ImGuiKey_DownArrow))
            move = 1;
    }
    /* Let go without a move ticks, however long it was held (user
     * 2026-11-26: a held A that never moved ticks the pack too). */
    if (ImGui::IsItemDeactivated())
        *tap = !s_packs_moved;
    if (!strcmp(s_packs_scroll, p.name)) {
        ImGui::ScrollToItem(ImGuiScrollFlags_KeepVisibleEdgeY);
        s_packs_scroll[0] = '\0';
    }

    ImDrawList *dl = ImGui::GetWindowDrawList();
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    const ImVec2 box(a.x, a.y + (b.y - a.y - h) * 0.5f);
    ImGui::RenderFrame(box, ImVec2(box.x + h, box.y + h),
                       ImGui::GetColorU32(ImGuiCol_FrameBg), true, st.FrameRounding);
    if (p.on) {
        const float pad = h / 6.0f > 1.0f ? (float)(int)(h / 6.0f) : 1.0f;
        ImGui::RenderCheckMark(dl, ImVec2(box.x + pad, box.y + pad),
                               ImGui::GetColorU32(ImGuiCol_CheckMark), h - pad * 2.0f);
    }
    const float grip_x = b.x - em * 1.3f;
    const ImU32 dim = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    if (active && !by_mouse) {          /* white: grey vanished on the held row's blue */
        const ImU32 text = ImGui::GetColorU32(ImGuiCol_Text);
        ImGui::RenderArrow(dl, ImVec2(grip_x, a.y), text, ImGuiDir_Up, 0.6f);
        ImGui::RenderArrow(dl, ImVec2(grip_x, b.y - em * 0.6f), text, ImGuiDir_Down, 0.6f);
    } else {
        const float mid = (a.y + b.y) * 0.5f;
        for (int k = -1; k <= 1; k++)
            dl->AddLine(ImVec2(grip_x, mid + k * em * 0.22f),
                        ImVec2(grip_x + em * 0.8f, mid + k * em * 0.22f), dim, 1.0f);
    }
    ImGui::RenderTextClipped(ImVec2(box.x + h + st.ItemInnerSpacing.x, a.y),
                             ImVec2(grip_x - st.ItemInnerSpacing.x, b.y), p.name, NULL,
                             NULL, ImVec2(0.0f, 0.5f));
    ImGui::PopID();
    return move;
}

static void packs_window(void)
{
    const char *id = TL("Texture Packs");
    const float em = ImGui::GetFontSize();

    if (!s_packs_open)
        return;
    if (!ImGui::IsPopupOpen(id)) {
        ImGui::OpenPopup(id);
        s_npacks = tex_packs_list(s_packs, PACKS_MAX);
        s_packs_read_at = ImGui::GetTime();
        s_packs_failed = false;
    }
    {
        float wide = em * 32.0f, most = ImGui::GetMainViewport()->Size.x * 0.9f;
        ImGui::SetNextWindowSize(ImVec2(wide < most ? wide : most, 0.0f));
    }
    if (!ImGui::BeginPopupModal(id, NULL, ImGuiWindowFlags_NoSavedSettings)) {
        s_packs_open = false;
        return;
    }
    s_popup_open = true;

    ImGuiContext &g = *ImGui::GetCurrentContext();
    const bool appearing = ImGui::IsWindowAppearing();
    const bool holding = g.ActiveId != 0 && s_npacks > 0;
    if (!holding && ImGui::GetTime() - s_packs_read_at > 2.0) {
        s_npacks = tex_packs_list(s_packs, PACKS_MAX);
        s_packs_read_at = ImGui::GetTime();
    }
    note(N_("Packs are folders of textures in the textures\\packs folder next to "
            "conker.exe. Ticked packs are on; the top one wins where two packs "
            "change the same texture. Changes apply at once"));
    note(N_("To move a pack, drag it, or hold {A} (Space) and press up or down"));
    ImGui::Spacing();

    int from = -1, dir = 0, toggle = -1;
    if (s_npacks <= 0) {
        ImGui::TextWrapped("%s", T(s_npacks < 0
            ? N_("The textures folder is off (RECOMP_TEX_REPLACE): no packs")
            : N_("No packs yet: put a pack's folder in textures\\packs next to "
                 "conker.exe")));
    } else {
        const float row = ImGui::GetFrameHeightWithSpacing();
        const int shown = s_npacks < 10 ? s_npacks : 10;
        ImGui::BeginChild("##packs", ImVec2(0.0f, row * shown),
                          ImGuiChildFlags_NavFlattened);
        for (int i = 0; i < s_npacks; i++) {
            bool tap;
            int m = packs_row(i, &tap);
            if (i == 0 && appearing)
                ImGui::SetItemDefaultFocus();   /* the pad's cursor on the top pack */
            if (m && from < 0 && i + m >= 0 && i + m < s_npacks) {
                from = i;
                dir = m;
            }
            if (tap)
                toggle = i;
        }
        ImGui::EndChild();
    }
    if (from >= 0) {
        TexPack t = s_packs[from];
        s_packs[from] = s_packs[from + dir];
        s_packs[from + dir] = t;
        s_packs_moved = true;
        if (g.ActiveIdSource != ImGuiInputSource_Mouse)
            snprintf(s_packs_scroll, sizeof s_packs_scroll, "%s", t.name);
    }
    if (toggle >= 0) {
        s_packs[toggle].on = !s_packs[toggle].on;
        packs_save();
        fprintf(stderr, "[OVERLAY] texture pack \"%s\" %s\n", s_packs[toggle].name,
                s_packs[toggle].on ? "on" : "off");
    } else if (s_packs_moved && g.ActiveId == 0) {
        s_packs_moved = false;          /* let go after a move */
        packs_save();
        fprintf(stderr, "[OVERLAY] texture packs moved: %s\n",
                *tex_packs_on() ? tex_packs_on() : "none on");
    }
    if (s_packs_failed) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.45f, 0.4f, 1.0f));
        ImGui::TextWrapped("%s", T("Could not save the texture packs (see the log)"));
        ImGui::PopStyleColor();
    }

    ImGui::Spacing();
    bool done = ImGui::Button(TL("Close"));
    if (appearing && s_npacks <= 0)
        ImGui::SetItemDefaultFocus();
    if (done || ImGui::IsKeyPressed(ImGuiKey_Escape, false)
        || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false)) {
        if (s_packs_moved) {            /* closed with a moved row still held */
            s_packs_moved = false;
            packs_save();
        }
        s_packs_open = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

static void addons_tab(unsigned w, unsigned h, bool *close)
{
    static const char *const weapon_values[] = { "both", "bat", "pan" };
    static const char *const weapon_names[] = { N_("Both"), N_("Bat"), N_("Frying Pan") };
    static const char *const quick_values[] = { "off", "normal", "easy" };
    static const char *const quick_names[] = { N_("Off"), N_("Normal"), N_("Easy") };
    (void)w; (void)h; (void)close;

    info(N_("Options that change the game itself. All off by default, as the "
            "original; nothing here is kept in your saves"));
    /* Pub Crawl (to-do 296, user 2026-11-28: the walkable main menu; off by
     * default): Pub Menu in F2 Fixes until to-do 299 (user 2026-11-29: "its not
     * a fix really it a new feature"), first in Extras since. */
    section(N_("Main menu"));
    checkbox(N_("Pub Crawl"), "pub_crawl", false,
             N_("Walk drunk Conker round the pub instead of the menu's boards: "
                "each board's page opens at its door or spot (the closet, the "
                "Xbox Live stairs, the toilet, the hall, the fireplace and the "
                "window). From the next start"));
    /* Menu Layout (to-do 322, user 2026-12-02; docs/menus-1.0.0.md): behind
     * settings_preview (on since 0.9.0; the game pages' rows keep it). */
    if (settings_preview()) {
        static const char *const ml_values[] = { "original", "updated" };
        static const char *const ml_names[] = { N_("Original"), N_("Updated") };
        choice(N_("Menu Layout"), "menu_layout", ml_values, ml_names, 2, true,
               N_("Original: the game's main menu. Updated: Game 1 becomes Exit, Game 2 "
                  "the Boss Rush (once a save has reached the end of the story) and Game 3 "
                  "Play, a list of all your saves"));
    }
    /* The swing piece (to-dos 42, 233, 234; swing.c; folded into 0.6.0,
     * user 2026-11-23; names: user 2026-11-23; "Melee", first: user
     * 2026-11-25). */
    section(N_("Melee"));
    choice(N_("Quick Swing"), "quick_swing", quick_values, quick_names, 3, true,
           N_("Hold attack to keep swinging the bat or frying pan. Normal: the "
              "first two hits again and again (a press in time still does the "
              "uppercut). Easy: all three hits. In the Vault suit two punches, "
              "or up to four when they land"));
    checkbox(N_("Forgiving Combo"), "forgiving_combo", true,
             N_("A bat or frying-pan press made a little too early waits for its "
                "moment instead of breaking the combo"));
    /* Swing While Jumping (to-do 48; swing.c). */
    checkbox(N_("Swing While Jumping"), "air_swing", true,
             N_("The bat or frying pan swings during a jump too (attack with it out; "
                "with Free Swing on, its button takes it out, swings and puts it away "
                "in the air). The jump keeps its arc"));
    checkbox(N_("Tail Spin With a Weapon"), "spin_weapon", true,
             N_("With the bat or frying pan out, a second jump press in the air starts the tail spin as without a "
                "weapon"));
    checkbox(N_("Fast Weapon Draw"), "fast_draw", true,
             N_("Every weapon comes out and goes away 2.5 times as fast (the bat is "
                "in hand in about half a second instead of over a second)"));
    /* The story challenge options (to-do 508; challenge.c): --debug only until the New Game "Modifiers" screen has them
     * (the user 2026-12-28: "Hide hard and no chocolate from the f2 menu unless debug is on"). */
    if (settings_debug()) {
        section(N_("Challenge"));
        checkbox(N_("Hard"), "challenge_hard", true,
                 N_("In the story an enemy's hit costs twice the chocolate. Falls and drowning stay "
                    "as they are. Changes at once"));
        checkbox(N_("No Chocolate"), "challenge_no_chocolate", true,
                 N_("No chocolate anywhere in the story. A death still brings Conker back at full "
                    "health. Changes at once"));
    }
    /* One Life is held back (the user 2026-12-27; challenge.c ONE_LIFE_OUT): no row. */
    /* After Melee, with a checkbox that sets the whole set (user 2026-11-25:
     * the Frying Pan with Update Cutscene, Milk Fix, No Key Goblings, Free
     * Swing; select-all style: unticking puts them back). Greyed while the
     * pan or the glass is missing (both can't be had then). */
    static const GroupSet unload[] = {
        { "weapon", "pan", "both" },
        { "update_cutscenes", "1", "0" },
        { "milk_fix", "1", "0" },
        { "no_key_goblings", "1", "0" },
        { "no_sling_crosshair", "1", "0" },
        { "free_swing", "1", "0" },
    };
    group_section(N_("Unload Reloaded"),
                  N_("All of it at once: Weapon Frying Pan with Update Cutscene, and "
                     "Milk Fix, No Key Goblings, No Slingshot Crosshair and Free Swing "
                     "on. Untick to put them back to the original"),
                  unload, 6, !addons_pan_available() || !addons_milk_available());
    /* The Frying Pan needs the pan carved from the player's files (the
     * asset cache, made at the first start): greyed without it. */
    choice(N_("Weapon"), "weapon", weapon_values, weapon_names, 3, true,
           N_("Both: as the game (the frying pan in the training, then the "
              "bat). Bat: the bat from the start. Frying Pan: the frying pan "
              "all game long. Changes at the next draw"),
           addons_pan_available() ? 0u : 4u,
           N_("The frying pan is made from your game files at the start; it "
              "was not found. Start the game again, or re-import the game "
              "files in the launcher"));
    /* To-do 47 (cutscene_edits.c): greyed with Both (user 2026-11-23); the
     * launcher shows it while Weapon is Bat or Frying Pan. */
    ImGui::Indent();
    ImGui::BeginDisabled(!_stricmp(settings_get("weapon"), "both"));
    s_dump_parent = "weapon";
    s_dump_parent_value = "bat|pan";
    checkbox(N_("Update Cutscene"), "update_cutscenes", true,
             N_("The cutscenes match the weapon. Bat: no "
                "frying-pan line in the weapon rack scene, and the gargoyle "
                "scene starts at the uppercut. Frying Pan: the gargoyle scene "
                "goes from his first line straight to the uppercut, and Gregg "
                "no longer mentions the baseball bat when he hands over the "
                "shotgun. From the next cutscene"));
    s_dump_parent = NULL;
    s_dump_parent_value = NULL;
    ImGui::EndDisabled();
    ImGui::Unindent();
    /* Free Swing (to-do 42; swing.c; user 2026-11-23: Reload's controller
     * button and Attack's key). */
    checkbox(N_("Free Swing"), "free_swing", true,
             N_("The controller's Reload button (X) or the keyboard's Attack key "
                "(Mouse 1) takes the bat or frying pan out and swings at once; it "
                "goes away as soon as the swinging is over. The camera stays free"));
    /* To-do 45 ("Intro Fix" in the plans; the name: user 2026-11-23): the
     * glass is made from the player's files at the start (greyed without). */
    begin_needs("milk_glass", !addons_milk_available());
    checkbox(N_("Milk Fix"), "milk_fix", true,
             N_("In the opening scene Conker holds a glass of milk instead of the "
                "goblet, as on the N64 (made from your game files at the start). "
                "From the next level load"));
    end_needs();
    checkbox(N_("No Key Goblings"), "no_key_goblings", true,
             N_("In the training cave the key hops out after the frying-pan "
                "tutorial: no goblins (as the original N64 game). Changes at "
                "once until the goblins have come out"));
    /* To-do 336 (UR-14 in docs/unload-reloaded.md; user 2026-12-03: "F2
     * options on main"): the draw wrapper sub_0015CAF0 in recomp_manual.c. */
    checkbox(N_("No Slingshot Crosshair"), "no_sling_crosshair", true,
             N_("The slingshot's view has no crosshair, as on the N64. Single "
                "player; other weapons keep theirs. Changes at once"));
    /* The Weapon Selector's wheel (to-do 192, W-15; the user 2026-12-08): the glow or the
     * crosshair round the weapon pointed at. Once the cheat is unlocked, as its wheel key
     * in F3 (a secret until then). */
    if (cheat_unlocked(CHEAT_WEAPON)) {
        static const char *const hl_values[] = { "glow", "crosshair" };
        static const char *const hl_names[] = { N_("Glow"), N_("Crosshair") };
        section(N_("Weapon Selector"));
        choice(N_("Wheel Highlight"), "wheel_highlight", hl_values, hl_names, 2, true,
               N_("How the weapon wheel marks the weapon you point at: a soft glow round it, "
                  "or the multiplayer wheel's crosshair. Changes at once"));
    }
    /* Texture packs (to-do 288 part 2c; user 2026-11-26): a button that opens
     * their own window (packs_window), and which are on. Plain ImGui, not an
     * option helper: the launcher's list is in its Files tab, not Settings. */
    ImGui::SeparatorText(T("Texture Packs"));  /* the button's, nothing to dump */
    if (ImGui::Button(TL("Texture Packs")))
        s_packs_open = true;
    if (ImGui::BeginItemTooltip()) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 32.0f);
        ImGui::TextUnformatted(T("Which texture packs are on, and their order"));
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
    {
        char on[512];
        packs_summary(on, sizeof on);
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::PushStyleColor(ImGuiCol_Text,
                              ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
        if (on[0])
            ImGui::TextWrapped(T("On: %s"), on);
        else
            ImGui::TextWrapped("%s", T("No packs on"));
        ImGui::PopStyleColor();
    }
    packs_window();
}

struct MenuTab {
    const char *name;
    void (*body)(unsigned w, unsigned h, bool *close);
};
static const MenuTab s_menu_tabs[] = {
    { N_("Display"), display_tab },
    { N_("Graphics"), graphics_tab },
    { N_("Sound"), sound_tab },
    { N_("Fixes"), fixes_tab },
    { N_("Extras"), addons_tab },
};
static const int MENU_TABS = (int)(sizeof(s_menu_tabs) / sizeof(s_menu_tabs[0]));

/* A row of tabs that goes on in a second row (and more) when the window is
 * too narrow for all of them (user 2026-11-06; ImGui's own tab bar only
 * squeezes or scrolls them). Buttons in the tab colours, the shown one
 * lit, a line under the rows. Returns the tab chosen; focus: the shown
 * tab takes the keyboard / pad focus (after LB / RB, so down goes into
 * it). */
template <typename Tab>
static int wrapped_tabs(const char *id, const Tab *tabs, int n, int cur,
                        bool focus)
{
    const ImGuiStyle &st = ImGui::GetStyle();
    float avail = ImGui::GetContentRegionAvail().x;
    float gap = st.ItemInnerSpacing.x;
    float x = 0.0f;
    int chosen = cur;

    ImGui::PushID(id);
    for (int i = 0; i < n; i++) {
        float tw = ImGui::CalcTextSize(T(tabs[i].name)).x + st.FramePadding.x * 2.0f;
        if (i > 0 && x + gap + tw <= avail) {
            ImGui::SameLine(0.0f, gap);
            x += gap + tw;
        } else {
            x = tw;
        }
        bool lit = i == cur;
        ImGui::PushStyleColor(ImGuiCol_Button,
                              st.Colors[lit ? ImGuiCol_TabSelected : ImGuiCol_Tab]);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
                              st.Colors[lit ? ImGuiCol_TabSelected : ImGuiCol_TabHovered]);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive,
                              st.Colors[ImGuiCol_TabSelected]);
        if (ImGui::Button(TL(tabs[i].name)))
            chosen = i;
        if (lit && focus)
            ImGui::SetKeyboardFocusHere(-1);   /* (presses it: no change) */
        ImGui::PopStyleColor(3);
    }
    ImGui::PopID();
    ImGui::PushStyleColor(ImGuiCol_Separator, st.Colors[ImGuiCol_TabSelected]);
    ImGui::Separator();
    ImGui::PopStyleColor();
    return chosen;
}

/* Report Bug (to-do 12) from a menu: its window in place of the menu, with the
 * picture of the next frame (the game runs under the menu, so that is the game
 * without menus). from: REPORT_FROM_F2 or REPORT_FROM_PAD_MENU. */
static void ask_report(LONG from)
{
    InterlockedExchange(&s_report_by_key, 0);
    InterlockedExchange(&s_report_from, from);
    InterlockedExchange(&s_report_shot_want, 1);
    InterlockedExchange(&s_want_open, MENU_REPORT);
}

/* What a preset sets, for its button's tooltip: "Frame rate 30, ...". */
static void preset_tip(int p, char *out, size_t n)
{
    static const struct { const char *key, *name; } names[] = {
        { "frame_rate", N_("Frame rate") }, { "render_scale", N_("Render scale") },
        { "upscaler", N_("Upscaler") }, { "antialiasing", N_("Anti-aliasing") },
        { "shadow_resolution", N_("Shadows") },
        { "character_foliage_detail", N_("Character & foliage detail") },
        { "smooth_world_shadows", N_("Smooth world shadows") },
        { "ambient_occlusion", N_("Ambient occlusion") },
        { "per_pixel_lighting", N_("Per-pixel character lighting") },
        { "rim_light", N_("Rim light") },
        { "cutscene_blur", N_("Cutscene blur") },
        { "water", N_("Water") }, { "water_detail", N_("Water detail") },
        { "water_ripples", N_("Ripples") }, { "water_light", N_("Light ripples") },
        { "texture_filter", N_("Texture filtering") },
        { "hrtf", N_("3D sound (HRTF)") },
        { "auto_resolution", N_("Automatic resolution") },
    };
    size_t len = 0;
    out[0] = '\0';
    for (int k = 0; k < settings_preset_key_count(); k++) {
        const char *key = settings_preset_key(k);
        const char *v = settings_preset_value(p, k);
        const char *name = key;
        char val[32];
        for (const auto &e : names)
            if (!strcmp(e.key, key))
                name = T(e.name);
        if (!strcmp(v, "0") || !strcmp(v, "1"))
            snprintf(val, sizeof(val), "%s", v[0] == '1' ? T("on") : T("off"));
        else if (!strcmp(key, "render_scale"))
            snprintf(val, sizeof(val), "%.3gx", atoi(v) / 100.0);
        else if (!strcmp(key, "frame_rate"))
            snprintf(val, sizeof(val), "%s fps", v);
        else if (!strcmp(key, "water_light") || !strcmp(key, "rim_light"))
            snprintf(val, sizeof(val), "%s %%", v);
        else
            snprintf(val, sizeof(val), "%s", v);
        int wrote = snprintf(out + len, n - len, "%s%s: %s", k ? "\n" : "",
                             name, val);
        if (wrote < 0 || (size_t)wrote >= n - len)
            break;
        len += (size_t)wrote;
    }
}

/* Quality presets (to-do 202): a drop-down at the top of the Graphics tab
 * (four buttons above the tabs until the user's layout, 2026-11-11);
 * "Custom" when a preset option was changed by hand. */
static void presets_choice(void)
{
    const char *names[SETTINGS_PRESETS];
    int cur = settings_preset_current();
    char tip[512];
    /* The launcher and the game-style pages show it (F2 has no tooltip here). */
    static const char *const about =
        N_("Sets render scale, texture filtering, "
           "anti-aliasing, shadows, smooth world shadows, "
           "cutscene blur, frame rate, character & "
           "foliage detail and "
           "3D sound at once. High is the default; Low "
           "suits a weak PC.");

    for (int p = 0; p < SETTINGS_PRESETS; p++)
        names[p] = settings_preset_name(p);
    if (OptRow *r = collect_item(OPT_PRESETS, "Quality preset", NULL)) {
        r->count = SETTINGS_PRESETS;
        r->names = row_keep_list(names, SETTINGS_PRESETS);
        r->tip = row_keep(about);
    }
    if (dump_item("presets", "Quality preset", NULL)) {
        dump_list("names", names, SETTINGS_PRESETS);
        fputs(", \"tip\": ", s_dump);
        settings_json_string(s_dump, about);
        fputs(" }", s_dump);
    }
    ImGui::TextUnformatted(T("Quality preset"));
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::BeginCombo("##quality_preset", cur >= 0 ? T(names[cur])
                                                       : T("Custom"))) {
        s_popup_open = true;
        for (int p = 0; p < SETTINGS_PRESETS; p++) {
            bool sel = p == cur;
            if (ImGui::Selectable(TL(names[p]), sel) && !sel) {
                if (settings_preset_apply(p)) {
                    s_error[0] = '\0';
                    for (int k = 0; k < settings_preset_key_count(); k++)
                        options_apply(settings_preset_key(k));  /* hrtf: next start */
                    fprintf(stderr, "[OVERLAY] quality preset %s\n",
                            names[p]);
                } else {
                    snprintf(s_error, sizeof(s_error), T("Could not save the "
                             "%s preset (see the log)"), T(names[p]));
                }
            }
            preset_tip(p, tip, sizeof(tip));
            ImGui::SetItemTooltip("%s", tip);
            if (sel)
                ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    } else {
        ImGui::SetItemTooltip("%s", T("Sets the options below and the frame rate "
                                      "and 3D sound at once. High is "
                                      "the default; Low suits a weak PC."));
    }
    if (strcmp(settings_get("hrtf"), settings_started("hrtf")))
        note(N_("    3D sound applies when the game is started again"));
}

static void build_menu(unsigned w, unsigned h, bool *close)
{
    /* 24 wide: "Ambient Particles (experimental)", indented, is the widest
     * line (clipped at 22, 2026-10-31). */
    place_window(MENU_SETTINGS, "menu_window", w, h, 24.0f, 0.0f);
    ImGui::Begin(TL("Settings"), NULL,
                 ImGuiWindowFlags_NoCollapse
                 | ImGuiWindowFlags_NoSavedSettings);
    {
        bool paused = s_want_pause != 0;
        char label[192];
        int n = snprintf(label, sizeof(label), T("Pause the game (%s)"),
                         controls_keys_label(controls_hotkeys(PHOTO_PAUSE)));
        if (n > 0 && (size_t)n < sizeof(label))
            snprintf(label + n, sizeof(label) - (size_t)n, "###pause_game");
        if (ImGui::Checkbox(label, &paused))
            want_pause(paused);
    }
    if (!s_pad_menu)
        note(N_("Controller: the game. Click this menu (or F2 twice) to use it."));

    /* The dump goes through every tab; the menu shows the chosen one (the
     * same one again at the next opening). LB / RB on the pad step
     * through them (feed_pad). */
    if (s_dump) {
        for (const MenuTab &t : s_menu_tabs) {
            if (dump_item("tab", t.name, NULL))
                fputs(" }", s_dump);
            t.body(w, h, close);
        }
    } else {
        bool stepped = s_tab_step != 0;
        if (stepped)
            s_tab_cur = (s_tab_cur + s_tab_step + MENU_TABS) % MENU_TABS;
        s_tab_step = 0;
        s_tab_cur = wrapped_tabs("##settings_tabs", s_menu_tabs, MENU_TABS,
                                 s_tab_cur, stepped);
        s_menu_tabs[s_tab_cur].body(w, h, close);
    }

    ImGui::SeparatorText(T("Controls"));  /* a button, nothing to dump */
    if (ImGui::Button(TL("Keyboard and mouse (F3)")))
        InterlockedExchange(&s_want_open, MENU_CONTROLS);

    if (s_error[0])
        ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "%s", s_error);
    ImGui::Separator();
    if (ImGui::Button(TL("Back to the game")))
        *close = true;
    ImGui::SameLine();
    note(N_("(F2, Esc, {B} or {Start})"));
    if (ImGui::Button(TL("Report Bug...")))
        ask_report(REPORT_FROM_F2);
    {
        ControlKeys rk = controls_hotkeys(PHOTO_REPORT);
        if (rk) {
            char k[112];
            snprintf(k, sizeof(k), "(%s)", controls_keys_label(rk));
            ImGui::SameLine();
            note(k);
        }
    }
    ImGui::Separator();
    if (ImGui::Button(TL("Close game")))
        s_ask_quit = true;
    ask_quit();
    s_item_active = ImGui::IsAnyItemActive();
    remember_window("menu_window", w, h);
    ImGui::End();
}

/* ---- Back + Start's list of menus (to-do 125, SPEC 10.3) -------------------- */

/* The way to every menu with a controller alone: F2's and F3's, photo mode on
 * or off, the Debug menu with --debug, the cheat menu once unlocked, Report Bug,
 * and Close Game (to-do 269). The game keeps running under it, as under F2.
 * Start, Back or B close it (feed_pad). */
/* ---- The Back + Start list (to-dos 125, 253, 269, 59; since to-do 354 a game page) ----
 * The user (2026-12-05): "Can we make the start+back menu appear in the same style as the
 * game, with our black backdrop/game font we've used in earlier changes?" A game-style page
 * (game_page.h) in the middle of the picture as before: the game's backdrop, the gold "Menu"
 * title, the description line of the row with the cursor in the plain text font (answer 1,
 * docs/game-style-menus.md), the rows lit as the game lights a row. The same rows and rules:
 * Settings (F2, answer 2), Controls (F3), Controller Options (F3's Options of slot 1: the menus
 * read slot 1's controller alone), Photo Mode, Outfits (single player; gives way to its page),
 * Debug (--debug), Cheats (once unlocked, and with --debug next to Debug: gives way to its
 * page), Report Bug, then Close Game, which asks with the game-style Yes / No box (gp_question,
 * as the Exit board; the cursor on No). Rows that open an ImGui menu switch to it as before.
 * B / Esc / a right click close it, as Start / Back do (feed_pad), except under the question.
 * The user's look (2026-12-05): "I don't want this to be full screen. I only want this to appear
 * as a box on the center of the screen, similar to the cheats menu": the page in a column in the
 * middle at the cheat menu's size, the game's backdrop as a box round it (gp_backdrop_box),
 * the box centred up and down (lifted by its size of the last frame: the rows change rarely, and a
 * page's first frames are faded out). Close Game's question shows in the same box. Then: "Both
 * the menus are just a little bit too big. Could we make each one slightly smaller, maybe 80% its
 * current size?" (620 wide at 0.8 of the list's size, an 80 soft edge, before), and on that: "the
 * menu area is good for the back+start menu, but the text is too small. Can you use the old text
 * size, with the new menu area/space being taken up? Can you also center the descriptions?": the
 * box as narrow as at 0.64 (496 wide), the letters at 0.8 again, the rows closer (38 apart, not 42)
 * and the description's room as two lines (or three smaller), each line centred. Then: "the boxes
 * themselves are still a little too wide, theres too much black space on the sides. Can you narrow
 * these a little bit more? You would need to change the "Close Game" question ... to 2 lines vs 1
 * to make it fit": 420 wide, the question in two lines (pad_two_lines), the descriptions as wide
 * as the box (the narrow column's own width left Report Bug's "zip." alone on a third line). Then:
 * "The back+start menu is also still just a little too wide. I want to it be about the width of the
 * actual menu items. Can you try 2 things to compare: Add more lines to the description section so
 * we can remove more black on the sides; remove the description section from that menu completely
 * so you can get away with making it narrower. Keep the size of the text the same"; both were
 * built (A: 330 wide, the descriptions in up to four lines; B: 290, none) and the user picked:
 * "Do no descriptions in the back+start menu". So: no descriptions, the rows right under the
 * title; the column (the rows' layout and their fit widths) stays 420, so no label shrinks, and
 * the box round it is 290 wide, the prompts fitted to it. Close Game's question keeps a 420 box:
 * its two lines are wider than the rows. Then: "try removing the "Menu" title at the top so the
 * menu takes up less space overall. with this, lower the size of and reduce the gap between the
 * select/back keybind text at the bottom, under close game" and a new order: "Debug (Debug mode
 * only), Cheats (only if unlocked), Outfits, Photo Mode, Settings, Controls, Controller Options,
 * Report Bug, Close Game": no title (the box starts just above the first row), the prompts at
 * 0.75 of their size and 24 apart (54), a little closer under Close Game. Then: "Can we reduce
 * the amount of black on the left/right of the text by about 50% of what it currently is": the
 * box as wide as the widest row's letters (unlit; the kit's GpList.rows_w, last frame's), its
 * dark part 8 past them each side, so every language's box fits its own words. */
#define PAD_COL_WIDTH  420.0f           /* page units: the column, and the question's box */
#define PAD_BOX_W      290.0f           /* the list's box before the rows are measured (page units) */
#define PAD_DESC_H     8.0f             /* no descriptions: the rows right under the title (column units) */
#define PAD_COL_SCALE  0.8f
#define PAD_BACK_FADE  64.0f            /* the box's soft edge */
#define PAD_ROW_PITCH  38.0f            /* the rows' spacing (column units; the kit's 42) */
#define PAD_PROMPT_GAP 28.0f            /* the prompts this far under the last row (column units) */
#define PAD_PROMPT_K   0.75f            /* the prompts' size */
#define PAD_PROMPT_DX  24.0f            /* between the two prompts (the kit's 54) */
#define PAD_PROMPT_LOW 30.0f            /* the box's bottom this far under the prompts' middle */
#define PAD_BOX_TOP    380.0f           /* the box's top (column units): just above the first row */
#define PAD_ASK_MID    (-60.0f)         /* the question's two lines and answers' middle (column units) */
static volatile LONG s_pad_fresh;
static GpList s_pad_list;
static GpQuestion s_pad_quit;
static int s_pad_asking;                /* 1 the question is up, 2 Yes: the window is closing */
static int s_pad_rows, s_pad_quit_row;  /* this frame's rows; Close Game's index */
static bool s_pad_to_quit;              /* back from the question: the cursor on Close Game */
enum { PAD_SETTINGS = 1, PAD_CONTROLS, PAD_CTRL_OPTS, PAD_PHOTO, PAD_OUTFITS, PAD_DEBUG, PAD_CHEATS,
       PAD_REPORT, PAD_QUIT, PAD_GAP, PAD_JUKEBOX };

static float s_pad_rows_bottom = -250.0f;   /* the last row's lower edge, column units (last frame's) */
static float s_pad_rows_w;                  /* the widest row's letters, column units (last frame's) */

/* This frame's column in the middle and the box round it, `box` page units wide; returns the
 * column's lift (page units of the whole picture) that puts the box's middle in the picture's. */
static float pad_box(float box)
{
    const float half = gp_picture_half_width();
    float width = PAD_COL_WIDTH;
    if (width > 2.0f * half - 72.0f)
        width = 2.0f * half - 72.0f;
    if (box > width)
        box = width;
    gp_page_column(0.0f, width, PAD_COL_SCALE);
    const float top = PAD_BOX_TOP * PAD_COL_SCALE;
    const float bottom = (s_pad_rows_bottom - PAD_PROMPT_GAP - PAD_PROMPT_LOW) * PAD_COL_SCALE;
    const float lift = -0.5f * (top + bottom);
    gp_backdrop_box(-0.5f * box - 8.0f, bottom + lift, 0.5f * box + 8.0f, top + lift, PAD_BACK_FADE, 1.0f);
    return lift;
}

/* Close Game's question in two lines (the user, 2026-12-05: the box too narrow for one): the
 * translated line broken at the space nearest its middle, never before a last word that is
 * only punctuation (French "jeu ?"); a line with no space (Japanese, short) stays one. */
static std::string pad_two_lines(const char *s)
{
    std::string t(s ? s : "");
    std::vector<size_t> cp;             /* each character's byte (UTF-8) */
    for (size_t i = 0; i < t.size(); i++)
        if (((unsigned char)t[i] & 0xC0) != 0x80)
            cp.push_back(i);
    const size_t n = cp.size(), mid = n / 2;
    size_t best = std::string::npos, best_d = (size_t)-1;
    for (size_t k = 1; k + 1 < n; k++) {
        const size_t b = cp[k];
        if (t[b] != ' ')
            continue;
        if (t.find_first_not_of("?!.:; ", b + 1) == std::string::npos)
            continue;                   /* the rest is punctuation */
        const size_t d = k > mid ? k - mid : mid - k;
        if (d < best_d) {
            best_d = d;
            best = b;
        }
    }
    if (best != std::string::npos)
        t[best] = '\n';
    return t;
}

static void pad_row(int id, const char *label)
{
    GpRow r;
    memset(&r, 0, sizeof r);
    r.kind = id == PAD_GAP ? GP_ROW_NOTE : GP_ROW_ACTION;
    r.label = label;
    r.id = id;
    if (id == PAD_QUIT)
        s_pad_quit_row = s_pad_rows;
    s_pad_rows++;
    gp_list_row(&s_pad_list, &r);
}

static int pad_list_page(void *user, unsigned w, unsigned h)
{
    GpEvent e;

    (void)user;
    (void)w;
    (void)h;
    if (InterlockedExchange(&s_pad_fresh, 0)) {
        gp_list_open(&s_pad_list);
        s_pad_asking = 0;
        s_pad_to_quit = false;
        fprintf(stderr, "[OVERLAY] Recomp Menu: the list\n");
    }
    const float box = s_pad_asking ? PAD_COL_WIDTH
                    : s_pad_rows_w > 0.0f ? s_pad_rows_w * PAD_COL_SCALE : PAD_BOX_W;
    const float lift = pad_box(box);
    if (s_pad_asking) {
        /* To-do 269 (the pad-only Steam Deck): Close Game asks first; No, B or Esc go back
         * to the list. Start / Back don't close the page under it (feed_pad: s_ask_quit).
         * In the list's box, its middle on the box's. */
        gp_page_lift(-PAD_ASK_MID * PAD_COL_SCALE);
        const std::string ask = pad_two_lines(gp_tr("Do you want to close the game?"));
        const int a = gp_question(&s_pad_quit, ask.c_str(), gp_tr("Yes"),
                                  gp_tr("No"));
        if (s_pad_asking == 2)
            return 1;                   /* the window is closing */
        s_ask_quit = true;
        if (a == GP_ANSWER_YES) {
            fprintf(stderr, "[OVERLAY] Close game\n");
            fflush(stderr);
            s_pad_asking = 2;
            PostMessageA(s_hwnd, WM_CLOSE, 0, 0);
        } else if (a == GP_ANSWER_NO || a == GP_ANSWER_BACK) {
            fprintf(stderr, "[OVERLAY] Close game question: %s\n", a == GP_ANSWER_NO ? "No" : "back");
            s_pad_asking = 0;
            s_ask_quit = false;
            gp_list_open(&s_pad_list);
            s_pad_to_quit = true;
        }
        return 1;
    }

    s_pad_rows = 0;
    gp_list_begin(&s_pad_list, NULL, NULL, 0);  /* no title (the user, 2026-12-05) */
    if (settings_debug())
        pad_row(PAD_DEBUG, "Debug");
    if (cheats_menu_ok())
        pad_row(PAD_CHEATS, gp_tr(N_("Cheats")));
    if (outfit_menu_ok())
        pad_row(PAD_OUTFITS, gp_tr(N_("Outfits")));
    pad_row(PAD_PHOTO, gp_tr(N_("Photo Mode")));
    if (jukebox_menu_ok())
        pad_row(PAD_JUKEBOX, gp_tr(N_("Jukebox")));
    pad_row(PAD_SETTINGS, gp_tr(N_("Settings")));
    pad_row(PAD_CONTROLS, gp_tr(N_("Controls")));
    pad_row(PAD_CTRL_OPTS, gp_tr(N_("Controller Options")));
    pad_row(PAD_REPORT, gp_tr(N_("Report Bug")));
    pad_row(PAD_GAP, "");
    pad_row(PAD_QUIT, gp_tr(N_("Close Game")));
    if (s_pad_to_quit) {
        s_pad_list.cursor = s_pad_quit_row;
        s_pad_to_quit = false;
    }
    gp_page_lift(lift);
    gp_prompts_y(s_pad_rows_bottom - PAD_PROMPT_GAP);
    gp_prompts_fit((box + 40.0f) / PAD_COL_SCALE);    /* into the soft edge a little */
    gp_prompts_size(PAD_PROMPT_K, PAD_PROMPT_DX);
    s_pad_list.row_pitch = PAD_ROW_PITCH;
    s_pad_list.desc_h = PAD_DESC_H;
    e = gp_list_end(&s_pad_list);
    s_pad_rows_bottom = s_pad_list.bottom / PAD_COL_SCALE;
    s_pad_rows_w = s_pad_list.rows_w;

    if (e.kind == GP_EV_BACK) {
        fprintf(stderr, "[OVERLAY] Recomp Menu: closed (B / Esc)\n");
        return 0;
    }
    if (e.kind != GP_EV_CHOOSE)
        return 1;
    switch (e.id) {
    case PAD_SETTINGS:
        InterlockedExchange(&s_want_open, MENU_SETTINGS);
        fprintf(stderr, "[OVERLAY] Recomp Menu: settings\n");
        break;
    case PAD_CONTROLS:
        InterlockedExchange(&s_want_open, MENU_CONTROLS);
        fprintf(stderr, "[OVERLAY] Recomp Menu: controls\n");
        break;
    case PAD_CTRL_OPTS:
        /* User 2026-11-15: straight to the Options window of the controller that opened
         * this list. The menus read slot 1's controller alone (read_pad; user 2026-11-07),
         * so it is slot 1's. */
        s_goto_slot_opts = 0;
        InterlockedExchange(&s_want_open, MENU_CONTROLS);
        fprintf(stderr, "[OVERLAY] Recomp Menu: controller options (slot %d)\n", s_goto_slot_opts + 1);
        break;
    case PAD_PHOTO:
        photo_request_toggle();
        fprintf(stderr, "[OVERLAY] Recomp Menu: photo mode\n");
        return 0;
    case PAD_OUTFITS:
        /* To-do 59 (the user 2026-12-04): the Outfits menu, a game-style page this list gives
         * way to (its "can't" sound where it can't open: in the air, a cutscene). */
        if (outfit_menu_open_over("Back + Start"))
            fprintf(stderr, "[OVERLAY] Recomp Menu: outfits\n");
        break;
    case PAD_JUKEBOX:
        jukebox_menu_open_over("the Back + Start list");
        break;
    case PAD_DEBUG:
        InterlockedExchange(&s_want_open, MENU_DEBUG);
        fprintf(stderr, "[OVERLAY] Recomp Menu: Debug menu\n");
        break;
    case PAD_CHEATS:
        cheat_menu_open_over("the Back + Start list");
        break;
    case PAD_REPORT:
        ask_report(REPORT_FROM_PAD_MENU);
        fprintf(stderr, "[OVERLAY] Recomp Menu: Report Bug\n");
        break;
    case PAD_QUIT:
        s_pad_asking = 1;
        gp_question_open(&s_pad_quit);
        fprintf(stderr, "[OVERLAY] Recomp Menu: close game question\n");
        break;
    default:
        break;
    }
    return 1;
}

/* Back + Start (pad_opens_menu; executor): the list, unless a menu of ours is up. */
static void pad_list_open(void)
{
    InterlockedExchange(&s_pad_fresh, 1);
    if (!game_page_open(pad_list_page, NULL, "Back + Start list"))
        InterlockedExchange(&s_pad_fresh, 0);
}

/* The console's padmenu (tests): the list as the chord opens it; 1 = it is up. */
extern "C" int overlay_pad_list_open(void)
{
    pad_list_open();
    return game_page_is(pad_list_page);
}

/* ---- the Debug menu and the console (--debug only; to-do 14, SPEC 10.3) ----- */

/* F8. The game keeps running under it, as under F2. What you run lives here,
 * plus the two debug options of to-do 129. Later: cutscene viewer, freecam,
 * wireframe, timescale. */
/* Case-insensitive "has" for the jukebox's filter. */
static bool has_ci(const char *s, const char *part)
{
    size_t n = strlen(part);
    for (; *s; s++)
        if (!_strnicmp(s, part, n))
            return true;
    return false;
}

static void pool_line(void);

static void build_debug(unsigned w, unsigned h, bool *close)
{
    char label[96];
    int page = conker_DebugPage();
    ControlKeys rk = controls_hotkeys(PHOTO_MENU);

    /* Right of the picture at first: Rare's pages print from the left. */
    place_window(MENU_DEBUG, "debug_window", w, h, 26.0f, 0.0f, true);
    ImGui::Begin("Debug", NULL,
                 ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings);
    if (!s_pad_menu)
        note("Controller: the game. Click this menu to use it.");

    /* Cheats first (to-do 194, the user 2026-11-10). */
    ImGui::SeparatorText("Cheats");
    if (ImGui::Button("Cheats"))
        cheat_menu_open_over("the Debug menu");     /* to-do 355: a game page */
    /* To-do 146: the normal game's state (without --debug), as the unlock code sets it. */
    ImGui::SameLine();
    if (cheats_menu_unlocked()) {
        if (ImGui::Button("Reset cheats"))
            cheats_reset();
        ImGui::SameLine();
        note("Locked and hidden, all off");
    } else {
        if (ImGui::Button("Unlock cheats"))
            cheats_unlock_menu();
        ImGui::SameLine();
        note("As the unlock code (without --debug)");
    }

    /* To-do 243 (the user, 2026-12-02): try the boss rush without a finished story;
     * not saved, so off at every start. */
    ImGui::SeparatorText("Boss rush");
    {
        bool on = menu_layout_boss_force() != 0;
        if (ImGui::Checkbox("Boss Rush unlocked (this run)", &on))
            menu_layout_boss_force_set(on ? 1 : 0);
        note("Its board in Menu Layout Updated (F2 > Extras), without a finished story");
    }

    /* Level warp (to-do 15): a level, then one of its checkpoints if it has any. */
    ImGui::SeparatorText("Level warp");
    {
        static int level = 0x29;        /* Training */
        static int cp = -2;             /* -1 = Soak, -2 = not looked up yet */
        const char *no = conker_WarpRefused();
        char name[80];

        if (cp == -2)
            cp = conker_WarpFirstCheckpoint(level);
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::BeginCombo("##warp_level", conker_WarpLevelName(level))) {
            s_popup_open = true;
            for (int p = 0; p < WARP_LEVELS; p++) {
                const int i = conker_LevelSorted(p);
                const char *n = conker_WarpLevelName(i);
                if (n && ImGui::Selectable(n, i == level)) {
                    level = i;
                    cp = conker_WarpFirstCheckpoint(i);
                }
                if (n && i == level)
                    ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        if (cp >= 0)
            conker_WarpCheckpoint(cp, name, sizeof(name));
        else
            snprintf(name, sizeof(name), "Soak");
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::BeginCombo("##warp_cp", name)) {
            s_popup_open = true;
            if (ImGui::Selectable("Soak", cp < 0))
                cp = -1;
            ImGui::SetItemTooltip("The level as the soak test loads it: nothing started, nothing done");
            for (int i = 0; i < WARP_CHECKPOINTS; i++) {
                if (conker_WarpCheckpoint(i, name, sizeof(name)) != level)
                    continue;
                ImGui::PushID(i);
                if (ImGui::Selectable(name, i == cp))
                    cp = i;
                if (i == cp)
                    ImGui::SetItemDefaultFocus();
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        ImGui::BeginDisabled(no != NULL);
        if (ImGui::Button("Warp")) {
            if (cp >= 0)
                conker_WarpToCheckpoint(cp);
            else
                conker_WarpSoak(level);
            *close = true;
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        note(no ? no : "Nothing is saved until the main menu");
    }

    /* Cutscene viewer (to-do 99): Watch comes back, Warp stays there. */
    ImGui::SeparatorText("Cutscene viewer");
    {
        static int level = 0x29;        /* Training */
        static int scene = 1;
        char name[32];

        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::BeginCombo("##cut_level", conker_CutsceneLevelName(level))) {
            s_popup_open = true;
            for (int p = 0; p < WARP_LEVELS; p++) {
                const int i = conker_LevelSorted(p);
                const char *n = conker_CutsceneLevelName(i);
                if (n && ImGui::Selectable(n, i == level)) {
                    unsigned long long s = conker_CutsceneScenes(i);
                    level = i;
                    for (scene = 0; scene < 63 && !(s >> scene & 1u); scene++)
                        ;
                }
                if (n && i == level)
                    ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        snprintf(name, sizeof(name), "Scene %d", scene);
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::BeginCombo("##cut_scene", name)) {
            const unsigned long long s = conker_CutsceneScenes(level);
            s_popup_open = true;
            for (int i = 0; i < 64; i++) {
                if (!(s >> i & 1u))
                    continue;
                snprintf(name, sizeof(name), "Scene %d", i);
                if (ImGui::Selectable(name, i == scene))
                    scene = i;
                if (i == scene)
                    ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        const char *no = conker_CutsceneRefused(level, 0);
        const char *no_warp = conker_CutsceneRefused(level, 1);
        ImGui::BeginDisabled(no != NULL);
        if (ImGui::Button("Watch")) {
            conker_CutsceneWatch(level, scene);
            *close = true;
        }
        ImGui::EndDisabled();
        ImGui::SetItemTooltip("Plays it, then back to where you were");
        ImGui::SameLine();
        ImGui::BeginDisabled(no_warp != NULL);
        if (ImGui::Button("Warp##cut")) {
            conker_WarpToCutscene(level, scene);
            *close = true;
        }
        ImGui::EndDisabled();
        ImGui::SetItemTooltip("Goes there and stays; nothing is saved until the main menu");
        ImGui::SameLine();
        note(no ? no : no_warp ? no_warp : "Watch comes back, Warp stays. Hold to skip");
    }

    /* Noclip (to-do 24): its key and RB + A work without this menu. */
    ImGui::SeparatorText("Tools");
    {
        const char *no = conker_NoclipRefused();
        bool on = conker_Noclip() != 0;

        ImGui::BeginDisabled(no != NULL && !on);
        snprintf(label, sizeof(label), "Noclip (%s, %s)",
                 controls_keys_label(controls_hotkeys(PHOTO_NOCLIP)),
                 chords_fn_chord_label(CHORD_NOCLIP));
        if (ImGui::Checkbox(label, &on))
            conker_SetNoclip(on);
        ImGui::EndDisabled();
        ImGui::SetItemTooltip("Conker flies through everything: left stick moves, A up, "
                              "B or RT down. Triggers still fire, he can't die, landing "
                              "does no damage");

        /* Wireframe (to-do 34). */
        {
            static const char *const wires[3] = { "Off", "Models", "All" };
            int wire = conker_Wireframe();

            ImGui::TextUnformatted("Wireframe");
            for (int i = 0; i < 3; i++) {
                ImGui::SameLine();
                if (ImGui::RadioButton(wires[i], wire == i))
                    conker_SetWireframe(i);
            }
            ImGui::SetItemTooltip("Models: characters and objects as lines, the level solid. "
                                  "All: the whole 3D scene");
        }

        /* Freecam (to-do 33): photo mode's camera with the world running. */
        on = photo_freecam() != 0;
        snprintf(label, sizeof(label), "Freecam (swap: %s, %s)",
                 controls_keys_label(controls_keys(CONTROLS_PHOTO, PHOTO_FREECAM_SWAP)),
                 chords_fn_chord_label(CHORD_FREECAM_SWAP));
        if (ImGui::Checkbox(label, &on))
            photo_freecam_set(on);
        ImGui::SetItemTooltip("Photo mode's fly camera with the world running. On from "
                              "gameplay: %s. Leave: here, its leave key or %s",
                              chords_fn_chord_label(CHORD_FREECAM),
                              chords_fn_chord_label(CHORD_PHOTO));

        /* Timescale (to-do 21): nothing to save, so not a choice in F2. */
        int ts = conker_Timescale();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12.0f);
        if (ImGui::SliderInt("Timescale", &ts, 0, 300, "%d %%"))
            conker_SetTimescale(ts);
        ImGui::SameLine();
        if (ImGui::Button("100 %"))
            conker_SetTimescale(100);
        ImGui::SetItemTooltip("The game's speed. Sound stays at normal speed; 0 freezes the "
                              "game as P does");
    }

    /* Jukebox (to-do 159): the game's sounds and its music tunes by name, read
     * from the game; a filter to find one (the keys are the filter's while it
     * is being typed in, s_debug_typing), Play (or a double click) and Stop.
     * A tune replaces the music once it plays; Stop brings the music back. */
    ImGui::SeparatorText("Jukebox");
    {
        static char filter[48];
        static int kind;                /* 0 sounds, 1 tunes */
        static int sel[2] = { -1, -1 }, sel_number[2] = { -1, -1 };
        const int n = kind ? conker_TuneCount() : conker_SoundCount();
        int shown = 0, total = 0;

        ImGui::RadioButton("Sounds", &kind, 0);
        ImGui::SetItemTooltip("Sound effects and voice lines; they play over everything");
        ImGui::SameLine();
        ImGui::RadioButton("Tunes", &kind, 1);
        ImGui::SetItemTooltip("Music: a tune replaces the level's music; Stop brings it back. "
                              "Music from another level loads first (a few seconds)");
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputTextWithHint("##jukebox_filter",
                                 kind ? "Filter: part of a name (windy, boss, pub)"
                                      : "Filter: part of a name (conk, music, berri)",
                                 filter, sizeof filter);
        s_debug_typing = ImGui::IsItemActive();
        if (ImGui::BeginChild("##jukebox_list", ImVec2(0.0f, h * 0.16f),
                              ImGuiChildFlags_Borders)) {
            for (int i = 0; i < n; i++) {
                int number = i;
                const char *name = kind ? conker_TuneName(i) : conker_SoundName(i, &number);
                char row[96];
                const char *where;
                bool bad, hit;
                if (!name || !*name)
                    continue;
                total++;
                if (filter[0] && !has_ci(name, filter))
                    continue;
                if (shown++ >= 500)
                    continue;           /* counted, not drawn */
                if (kind && !_strnicmp(name, "AD_SEQ_", 7))
                    name += 7;
                /* Known not to play here (to-do 193): greyed and not playable,
                 * the tooltip says where it does. One that failed here: greyed. */
                where = kind ? conker_TuneWhere(i) : NULL;
                bad = kind && (where || conker_TuneBad(i));
                snprintf(row, sizeof row, "%s  (%d)##jb%d_%d", name, number, kind, i);
                if (bad && !where)      /* a disabled row is dimmed already */
                    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
                hit = ImGui::Selectable(row, sel[kind] == i,
                                        ImGuiSelectableFlags_AllowDoubleClick
                                            | (where ? ImGuiSelectableFlags_Disabled : 0));
                if (bad) {
                    if (!where)
                        ImGui::PopStyleColor();
                    ImGui::SetItemTooltip("%s", where ? where
                                                      : "Didn't play in this level: its music isn't loaded here");
                }
                if (hit) {
                    sel[kind] = i;
                    sel_number[kind] = number;
                    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                        if (kind)
                            conker_TunePlay(number);
                        else
                            conker_JukeboxPlay(number);
                    }
                }
            }
            if (!shown)
                ImGui::TextDisabled(total ? "Nothing with that in its name"
                                          : kind ? "No tunes" : "No sounds");
        }
        ImGui::EndChild();
        /* A tune picked before the level changed may not play here now. */
        ImGui::BeginDisabled(sel[kind] < 0 || (kind && conker_TuneWhere(sel_number[kind])));
        if (ImGui::Button("Play")) {
            if (kind)
                conker_TunePlay(sel_number[kind]);
            else
                conker_JukeboxPlay(sel_number[kind]);
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Stop")) {
            if (kind)
                conker_TuneStop();
            else
                conker_JukeboxStop();
        }
        ImGui::SameLine();
        if (kind) {
            int failed = 0, st = conker_TuneStatus(&failed), t = conker_TunePlaying();
            const char *nm = conker_TuneName(st == TUNE_LOADING ? conker_TuneLoading()
                                             : st != TUNE_NONE ? t : failed);
            if (nm && !_strnicmp(nm, "AD_SEQ_", 7))
                nm += 7;
            if (st == TUNE_LOADING)
                ImGui::TextDisabled("Loading %s's music...", nm ? nm : "");
            else if (st == TUNE_STARTING)
                ImGui::TextDisabled("Starting %s...", nm ? nm : "");
            else if (st == TUNE_PLAYING)
                ImGui::TextDisabled("Playing %s", nm ? nm : "");
            else if (st == TUNE_ENDED)
                ImGui::TextDisabled("%s ended; Stop brings the music back", nm ? nm : "");
            else if (failed && nm)
                ImGui::TextDisabled("%s can't play here", nm);
            else
                ImGui::TextDisabled("%d shown of %d", shown < 500 ? shown : 500, total);
        } else {
            ImGui::TextDisabled("%d shown of %d", shown < 500 ? shown : 500, total);
        }
    }

    ImGui::SeparatorText("Rare's debug pages");
    note("The developers' own screens, drawn by the game. A page stays up when "
         "this menu closes.");
    /* LB / RB step through them, as they do F2's tabs (feed_pad). */
    if (s_tab_step) {
        page = console_page_step(page, s_tab_step);
        s_tab_step = 0;
        conker_SetDebugPage(page);
    }
    snprintf(label, sizeof(label), "%d: %s", page, console_page_name(page));
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::BeginCombo("##debug_page", label)) {
        s_popup_open = true;
        for (int i = 0; i < CONSOLE_DEBUG_PAGES; i++) {
            bool sel = i == page;
            if (!console_page_name(i))
                continue;
            snprintf(label, sizeof(label), "%d: %s", i, console_page_name(i));
            if (ImGui::Selectable(label, sel) && !sel)
                conker_SetDebugPage(i);
            if (sel)
                ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    if (ImGui::Button("Previous page"))
        conker_SetDebugPage(console_page_step(page, -1));
    ImGui::SameLine();
    if (ImGui::Button("Next page"))
        conker_SetDebugPage(console_page_step(page, 1));
    ImGui::SameLine();
    note("(LB / RB)");

    /* The game's own soak test (recomp_manual.c, conker_StartSoak). */
    ImGui::SeparatorText("Soak test");
    {
        int soak = conker_SoakState();
        if (soak == 2) {
            note("Running (Back hides its text; close the game to stop)");
        } else {
            ImGui::BeginDisabled(soak != 1);
            if (ImGui::Button("Start soak test")) {
                conker_StartSoak();
                *close = true;
            }
            ImGui::EndDisabled();
            note(soak == 1 ? "Every map in turn, then the chapters, over and over"
                           : "Only from the main menu");
        }
    }

    ImGui::SeparatorText("Options");
    {
        bool id = id_tool_get() != 0;   /* to-do 173; not saved, as the other tools */
        if (ImGui::Checkbox("ID Tool", &id))
            id_tool_set(id);
        ImGui::SetItemTooltip("A cross in the middle of the picture and what is there: a character's number and energy, "
                              "an object, the level, the texture's name. The console's id puts it in the log and on the clipboard");
    }
    pool_line();
    /* To-do 117: the pause key as before 0.2.3 (old_pause_on). */
    checkbox("Old P pause: holds the picture", "old_pause", true,
             "P stops the game at its next frame, everywhere; on resume it "
             "catches up on the time (a jump), and cutscene sound falls "
             "behind. Off: P freezes the game as photo mode does");
    checkbox("Note after a level warp", "warp_note", true,
             "Says nothing is saved until the main menu. Saves stay off "
             "either way");

    /* To-do 147: a save to the start of a chapter's part (recomp_manual.c
     * conker_EditSave, edit_save.c). Edit Save -> Game 1-3 -> the chapter list ->
     * yes / no. */
    ImGui::SeparatorText("Edit Save");
    {
        static int step, slot = 1, chapter, part = 1;
        static bool focus;
        static char said[256];
        char label[96];

        if (step == 0) {
            if (focus)
                ImGui::SetKeyboardFocusHere();
            focus = false;
            if (ImGui::Button("Edit Save")) {
                step = 1;
                focus = true;
                said[0] = '\0';
            }
            ImGui::SameLine();
            note("A save to the start of a chapter's part");
        } else if (step == 1) {
            note("Which game?");
            for (int g = 1; g <= 3; g++) {
                snprintf(label, sizeof label, "Game %d", g);
                if (g > 1)
                    ImGui::SameLine();
                if (focus && g == 1)
                    ImGui::SetKeyboardFocusHere();
                if (ImGui::Button(label)) {
                    const char *no = conker_EditSaveRefused(g);
                    if (no) {
                        snprintf(said, sizeof said, "Game %d: %s", g, no);
                    } else {
                        slot = g;
                        step = 2;
                        said[0] = '\0';
                    }
                }
            }
            focus = false;
            ImGui::SameLine();
            if (ImGui::Button("Back##es1"))
                step = 0, focus = true;
        } else if (step == 2) {
            snprintf(label, sizeof label, "Game %d: start it at", slot);
            note(label);
            if (ImGui::BeginListBox("##es_parts",
                                    ImVec2(-FLT_MIN, 12.0f * ImGui::GetTextLineHeightWithSpacing()))) {
                for (int c = 0; c < ES_CHAPTERS; c++) {
                    ImGui::SeparatorText(edit_save_chapter_name(c));
                    for (int p = 1; p <= edit_save_parts(c); p++) {
                        snprintf(label, sizeof label, "%d  %s##es%d_%d", p,
                                 edit_save_part_name(c, p), c, p);
                        if (focus && c == chapter && p == part)
                            ImGui::SetKeyboardFocusHere();
                        if (ImGui::Selectable(label, c == chapter && p == part)) {
                            chapter = c;
                            part = p;
                            step = 3;
                        }
                    }
                }
                focus = false;
                ImGui::EndListBox();
            }
            if (ImGui::Button("Back##es2"))
                step = 1, focus = true;
            if (step == 3)
                focus = true;
        } else {
            snprintf(label, sizeof label, "Edit Game %d to %s %d, %s?", slot,
                     edit_save_chapter_name(chapter), part,
                     edit_save_part_name(chapter, part));
            ImGui::TextWrapped("%s", label);
            if (focus)
                ImGui::SetKeyboardFocusHere();
            focus = false;
            if (ImGui::Button("Yes##es")) {
                conker_EditSave(slot, chapter, part, said, sizeof said);
                step = 0;
                focus = true;
            }
            ImGui::SameLine();
            if (ImGui::Button("No##es"))
                step = 2, focus = true;
        }
        if (said[0])
            note(said);
    }

    if (s_error[0])
        ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "%s", s_error);
    ImGui::Separator();
    if (ImGui::Button("Back to the game"))
        *close = true;
    ImGui::SameLine();
    snprintf(label, sizeof(label), "(%s%sEsc, B or Start)",
             rk ? controls_keys_label(rk) : "", rk ? ", " : "");
    note(label);
    s_item_active = ImGui::IsAnyItemActive();
    remember_window("debug_window", w, h);
    ImGui::End();
}

/* The typing line got the cursor back: at the end of what is on it. ImGui
 * would select it all, and the next key would throw away a half-typed line. */
static bool s_console_unselect;

/* The typing line's Tab and Up / Down (console.c has the lists). */
static int console_keys(ImGuiInputTextCallbackData *d)
{
    if (d->EventFlag == ImGuiInputTextFlags_CallbackAlways) {
        if (s_console_unselect) {
            d->CursorPos = d->BufTextLen;
            d->ClearSelection();
            s_console_unselect = false;
        }
    } else if (d->EventFlag == ImGuiInputTextFlags_CallbackCompletion) {
        char buf[256];
        snprintf(buf, sizeof(buf), "%s", d->Buf);
        if (console_complete(buf, sizeof(buf))) {
            d->DeleteChars(0, d->BufTextLen);
            d->InsertChars(0, buf);
        }
    } else if (d->EventFlag == ImGuiInputTextFlags_CallbackHistory) {
        const char *line = console_history(
            d->EventKey == ImGuiKey_UpArrow ? -1 : 1);
        if (line) {
            d->DeleteChars(0, d->BufTextLen);
            d->InsertChars(0, line);
        }
    }
    return 0;
}

/* The console: at first a band over the top of the picture, its edges and
 * corners can be dragged and where it ends up goes to settings.ini
 * (console_window). The game runs under it and the F1 counter goes just
 * under it when it covers the counter's corner (fps_label; metrics is typed
 * here, to-do 302: the console was pushed down under the counter instead,
 * and a tall counter left a gap that got saved). Keyboard only; the pad stays the game's. A click
 * outside it gives the keyboard and mouse to the game with the console still
 * showing (window_hook); ~ takes them back, ~ again closes it. */
static void build_console(unsigned w, unsigned h)
{
    static char input[256];
    static int last_count;
    static bool to_end = true, was_free;
    const bool free_now = s_console_free != 0;
    const float px = ImGui::GetFontSize();
    const ImGuiWindowFlags no_input = free_now
        ? ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoResize : 0;
    bool enter;

    console_poll_log();
    if (s_focus || s_replace[MENU_CONSOLE]) {
        float rx, ry, rw, rh;
        if (sscanf(settings_get("console_window"), "%f,%f,%f,%f", &rx, &ry, &rw,
                   &rh) != 4) {
            rx = ry = 0.0f;
            rw = 1.0f;
            rh = 0.45f;
        }
        ImGui::SetNextWindowPos(ImVec2(rx * (float)w, ry * (float)h),
                                ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(rw * (float)w, rh * (float)h),
                                 ImGuiCond_Always);
        s_replace[MENU_CONSOLE] = false;
    }
    ImGui::SetNextWindowSizeConstraints(ImVec2(px * 16.0f, px * 5.0f),
                                        ImVec2((float)w, (float)h));
    ImGui::SetNextWindowBgAlpha(free_now ? 0.6f : 0.85f);
    if (s_focus)
        to_end = true;                  /* just opened */
    s_focus = false;
    if (free_now != was_free) {
        fprintf(stderr, "[OVERLAY] console: %s\n",
                free_now ? "keys to the game" : "keys back");
        if (free_now) {
            ImGui::ClearActiveID();
            ImGui::SetWindowFocus(NULL);
        }
        was_free = free_now;
    }
    /* While typing, always the focus: a press on the picture is caught in
     * window_hook, and a click anywhere else must not take the keys away. */
    if (!free_now)
        ImGui::SetNextWindowFocus();
    ImGui::Begin("##console", NULL,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoScrollbar
                 | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoMove
                 | ImGuiWindowFlags_NoSavedSettings | no_input);
    static ImGuiTextBuffer copy_buf;
    static bool copy_now;
    ImGui::BeginChild("##console_out",
                      ImVec2(0.0f, -ImGui::GetFrameHeightWithSpacing()),
                      ImGuiChildFlags_None,
                      ImGuiWindowFlags_HorizontalScrollbar | no_input);
    {
        int n = console_shown();
        ImGuiListClipper clip;
        const ImGuiStyle &st = ImGui::GetStyle();
        /* To-do 185: drag over lines to select them (whole lines), Ctrl+C or a
         * right click's Copy puts them on the clipboard; Ctrl+V pastes into the
         * typing line (ImGui's own, the Windows clipboard). */
        static int sel_a = -1, sel_b = -1;
        static bool selecting;
        const float line_h = ImGui::GetTextLineHeightWithSpacing();
        const ImU32 sel_col = ImGui::GetColorU32(ImGuiCol_TextSelectedBg);
        ImDrawList *dl = ImGui::GetWindowDrawList();
        clip.Begin(n);
        while (clip.Step())
            for (int i = clip.DisplayStart; i < clip.DisplayEnd; i++) {
                int kind = CONSOLE_REPLY;
                const char *text = console_shown_line(i, &kind);
                ImVec4 col = st.Colors[ImGuiCol_Text];
                const ImVec2 at = ImGui::GetCursorScreenPos();
                const int lo = sel_a < sel_b ? sel_a : sel_b, hi = sel_a < sel_b ? sel_b : sel_a;
                if (sel_a >= 0 && i >= lo && i <= hi)
                    dl->AddRectFilled(at, ImVec2(at.x + ImGui::GetContentRegionAvail().x
                                                     + ImGui::GetScrollX(), at.y + line_h),
                                      sel_col);
                if (kind == CONSOLE_COMMAND)
                    col = ImVec4(0.55f, 0.8f, 1.0f, 1.0f);
                else if (kind == CONSOLE_ERROR)
                    col = ImVec4(1.0f, 0.75f, 0.3f, 1.0f);
                else if (kind == CONSOLE_PLAIN || kind == CONSOLE_TAGGED)
                    col = st.Colors[ImGuiCol_TextDisabled];
                ImGui::PushStyleColor(ImGuiCol_Text, col);
                ImGui::TextUnformatted(text);
                ImGui::PopStyleColor();
                {
                    const ImVec2 mp = ImGui::GetMousePos();
                    const bool over = ImGui::IsWindowHovered() && mp.y >= at.y
                                      && mp.y < at.y + line_h;
                    if (over && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                        sel_a = sel_b = i;
                        selecting = true;
                    } else if (selecting && mp.y >= at.y && mp.y < at.y + line_h) {
                        sel_b = i;
                    }
                }
            }
        clip.End();
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
            selecting = false;
        /* Dragging past the top or bottom scrolls. */
        if (selecting) {
            const float my = ImGui::GetMousePos().y, wy = ImGui::GetWindowPos().y;
            if (my < wy)
                ImGui::SetScrollY(ImGui::GetScrollY() - line_h);
            else if (my > wy + ImGui::GetWindowHeight())
                ImGui::SetScrollY(ImGui::GetScrollY() + line_h);
        }
        if (sel_a >= n || sel_b >= n)
            sel_a = sel_b = -1;
        if (sel_a >= 0 && ImGui::IsWindowHovered()
            && ImGui::IsMouseReleased(ImGuiMouseButton_Right))
            ImGui::OpenPopup("##console_copy");
        bool copy = s_console_copy && sel_a >= 0;
        s_console_copy = false;
        if (ImGui::BeginPopup("##console_copy")) {
            if (ImGui::MenuItem("Copy", "Ctrl+C"))
                copy = true;
            ImGui::EndPopup();
        }
        if (copy) {
            const int lo = sel_a < sel_b ? sel_a : sel_b, hi = sel_a < sel_b ? sel_b : sel_a;
            copy_buf.clear();
            for (int i = lo; i <= hi; i++) {
                int kind;
                copy_buf.append(console_shown_line(i, &kind));
                if (i < hi)
                    copy_buf.append("\r\n");
            }
            copy_now = true;
        }
        /* Page Up / Down read back; on the last line it follows new ones. */
        if (ImGui::IsKeyPressed(ImGuiKey_PageUp))
            ImGui::SetScrollY(ImGui::GetScrollY() - ImGui::GetWindowHeight() * 0.8f);
        if (ImGui::IsKeyPressed(ImGuiKey_PageDown))
            ImGui::SetScrollY(ImGui::GetScrollY() + ImGui::GetWindowHeight() * 0.8f);
        if (to_end || (n != last_count
                       && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1.0f))
            ImGui::SetScrollHereY(1.0f);
        to_end = false;
        last_count = n;
    }
    ImGui::EndChild();

    ImGui::SetNextItemWidth(-FLT_MIN);
    enter = ImGui::InputTextWithHint(
        "##console_in",
        free_now ? "The game has the keys: ~ to type here"
                 : "help lists the commands",
        input, sizeof(input),
        ImGuiInputTextFlags_EnterReturnsTrue
        | ImGuiInputTextFlags_CallbackCompletion
        | ImGuiInputTextFlags_CallbackHistory
        | ImGuiInputTextFlags_CallbackAlways,
        console_keys);
    if (enter) {
        console_run(input);
        input[0] = '\0';
        to_end = true;
    }
    if (!free_now && (enter || (!ImGui::IsItemActive()
                                && !ImGui::IsMouseDown(ImGuiMouseButton_Left)))) {
        ImGui::SetKeyboardFocusHere(-1);
        s_console_unselect = true;
    }
    /* After the typing line: its own Ctrl+C (the whole line when nothing in it
     * is selected) would otherwise overwrite the lines copied above. */
    if (copy_now) {
        ImGui::SetClipboardText(copy_buf.c_str());
        copy_now = false;
    }
    InterlockedExchange(&s_console_has_text, input[0] != '\0');
    s_item_active = false;              /* Esc is the console's own */
    {
        const ImVec2 pos = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
        const float pad = ImGui::GetStyle().WindowBorderHoverPadding + 1.0f;
        InterlockedExchange(&s_console_rect[0], (LONG)(pos.x - pad));
        InterlockedExchange(&s_console_rect[1], (LONG)(pos.y - pad));
        InterlockedExchange(&s_console_rect[2], (LONG)(pos.x + size.x + pad));
        InterlockedExchange(&s_console_rect[3], (LONG)(pos.y + size.y + pad));
    }
    InterlockedExchange(&s_console_cursor, (LONG)ImGui::GetMouseCursor());
    remember_window("console_window", w, h);
    ImGui::End();
}

/* ---- the controls menu (F3) ------------------------------------------------ */

/* An action's keys were set: save, hand to the toolkit, log. */
static void set_key(int set, int i, ControlKeys keys)
{
    const ControlAction *a = controls_action(set, i);
    save(a->key, controls_keys_name(keys));
    controls_apply();
    fprintf(stderr, "[OVERLAY] %s = %s\n", a->key, controls_keys_name(keys));
}

/* Do two rows share a key (a combo the same combo)? */
static bool shares_key(ControlKeys a, ControlKeys b)
{
    for (int j = 0; j < CONTROLS_MAX_KEYS; j++)
        if (controls_keys_has(b, controls_keys_get(a, j)))
            return true;
    return false;
}

/* A line for a key row's tooltip (orange), once each. */
static void add_note(char *out, size_t size, const char *fmt, ...)
{
    char line[320];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (strstr(out, line))
        return;
    if (out[0])
        strncat_s(out, size, "\n", _TRUNCATE);
    strncat_s(out, size, line, _TRUNCATE);
}

/* What a combo does to another row's keys (to-do 38, SPEC 10.1), seen from
 * either row: the hold key's own action happens too (Ctrl crouches on the
 * way to Ctrl + E), and while the hold key is down the combo takes its
 * second key from that key's own action (Shift + W: no walking forward
 * while Shift is held). other_label: the other row. */
static void combo_notes(char *out, size_t size, ControlKeys mine,
                        ControlKeys other, const char *other_label)
{
    for (int j = 0; j < CONTROLS_MAX_KEYS; j++) {
        int a = controls_keys_get(mine, j);
        for (int q = 0; a && q < CONTROLS_MAX_KEYS; q++) {
            int b = controls_keys_get(other, q);
            if (!b)
                break;
            int ah = CONTROLS_HOLD(a), ai = CONTROLS_INPUT(a);
            int bh = CONTROLS_HOLD(b), bi = CONTROLS_INPUT(b);
            if (ah && !bh && bi == ah)
                add_note(out, size, T("%s is also %s: that happens too"),
                         controls_key_label(ah), other_label);
            if (ah && !bh && bi == ai)
                add_note(out, size, T("While %s is held, %s is this, not %s"),
                         controls_key_label(ah), controls_key_label(ai),
                         other_label);
            if (!ah && bh && bh == ai)
                add_note(out, size, T("%s also starts %s (%s): this happens too"),
                         controls_key_label(ai), other_label,
                         controls_bind_label(b));
            if (!ah && bh && bi == ai)
                add_note(out, size, T("While %s is held, %s is %s, not this"),
                         controls_key_label(bh), controls_key_label(ai),
                         other_label);
        }
    }
}

/* "Press a key" for the action being set: a modal over the menu. Its two
 * buttons are for the mouse (or the pad): every key is taken as the
 * answer. A click away from them is a mouse button to bind. Up to three
 * keys a row (to-do 38): a key the row has is taken off, another added; a
 * fourth is refused and the question stays. */
static void ask_key(void)
{
    const char *id = TL("Set a key");

    if (s_capture_idx < 0)
        return;
    if (!ImGui::IsPopupOpen(id))
        ImGui::OpenPopup(id);
    if (!ImGui::BeginPopupModal(id, NULL, ImGuiWindowFlags_AlwaysAutoResize
                                | ImGuiWindowFlags_NoSavedSettings))
        return;
    s_popup_open = true;
    const ControlAction *a = controls_action(s_capture_set, s_capture_idx);
    ControlKeys keys = controls_keys(s_capture_set, s_capture_idx);
    bool done = false;
    ImGui::TextUnformatted(T("Press a key or a mouse button for:"));
    ImGui::Text("    %s", T(a->label));
    ImGui::Text(T("Keys now: %s"), keys ? controls_keys_label(keys) : T("none"));
    note(N_("A key it doesn't have is added (up to 3), a key it has is taken "
            "off. For a combo hold one key and press another. Clicking here "
            "(not on a button) is that mouse button. Esc cancels."));
    if (s_capture_first)
        ImGui::Text(T("Holding %s: press another key for a combo, or let go"),
                    controls_key_label(s_capture_first));
    if (s_capture_cancel) {
        s_capture_cancel = false;
        done = true;
    }
    if (s_capture_got >= 0 && !done) {
        if (controls_keys_has(keys, s_capture_got)) {
            set_key(s_capture_set, s_capture_idx,
                    controls_keys_remove(keys, s_capture_got));
            done = true;
        } else if (controls_keys_count(keys) >= CONTROLS_MAX_KEYS) {
            snprintf(s_capture_msg, sizeof(s_capture_msg),
                     "%s", T("Already 3 keys: press one to remove it first"));
            s_capture_got = -1;
        } else {
            set_key(s_capture_set, s_capture_idx,
                    controls_keys_add(keys, s_capture_got));
            done = true;
        }
    }
    if (s_capture_msg[0])
        ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f), "%s",
                           s_capture_msg);
    if (ImGui::Button(TL("No key"))) {
        set_key(s_capture_set, s_capture_idx, 0);
        done = true;
    }
    s_capture_hover = ImGui::IsItemHovered();
    ImGui::SameLine();
    if (ImGui::Button(TL("Cancel")))
        done = true;
    s_capture_hover = s_capture_hover || ImGui::IsItemHovered();
    if (done) {
        s_capture_idx = -1;
        s_capture_first = 0;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

/* F3's Shortcuts tab (the user 2026-12-01): the photo table's rows that work
 * anywhere and aren't photo mode's own (Report Bug, the Debug / cheat menu,
 * Noclip, Bullet time, Bat mode, Mark) have a tab of their own instead of the
 * Photo mode tab's "Toggle" list. settings.ini keeps them in [controls_photo]
 * and photo_mode.c / the message hook read them as before; only the menu (and
 * the dump the launcher reads) shows them apart. A key still clashes across
 * both tabs (keys_table looks at the whole table; the dump's clash_group). */
#define SET_SHORTCUTS (CONTROLS_PHOTO + 1)  /* the menu's own number: names, resets */
static int s_photo_part;                     /* the photo table's rows shown: 0 photo mode's, 1 the shortcuts */

static bool shortcut_row(int set, int i)
{
    return set == CONTROLS_PHOTO && i >= PHOTO_REPORT && i <= PHOTO_MARK;
}

/* The row belongs to the tab being drawn (the photo table is two tabs). */
static bool row_on_tab(int set, int i)
{
    return set != CONTROLS_PHOTO || shortcut_row(set, i) == (s_photo_part == 1);
}

static const char *set_name(int set)
{
    return set == CONTROLS_MP ? N_("multiplayer")
         : set == CONTROLS_PHOTO ? N_("photo mode")
         : set == SET_SHORTCUTS ? N_("shortcut") : N_("single player");
}

/* What "Reset all ... controls" puts back: every key of a set's table
 * (single player's of both schemes) and the set's mouse options, each once,
 * into out; returns how many. */
static int reset_keys(int set, char (*out)[48], int max)
{
    static const char *const prefix[] = { "story", "mp" };
    static const char *const mouse[] = { "_mouse_x", "_mouse_y", "_invert_y" };
    const bool shortcuts = set == SET_SHORTCUTS;
    const ControlAction *a;
    int n = 0, scheme;

    if (shortcuts)
        set = CONTROLS_PHOTO;
    for (int i = 0; (a = controls_table_row(set, i, &scheme)) && n < max;
         i++) {
        bool seen = false;
        if (set == CONTROLS_PHOTO && shortcut_row(set, i) != shortcuts)
            continue;                   /* the other tab's */
        for (int j = 0; j < n && !seen; j++)
            seen = !strcmp(out[j], a->key);
        if (!seen)
            snprintf(out[n++], sizeof(out[0]), "%s", a->key);
    }
    for (int i = 0; i < 3 && set != CONTROLS_PHOTO && n < max; i++)
        snprintf(out[n++], sizeof(out[0]), "%s%s", prefix[set], mouse[i]);
    return n;
}

/* "Reset all ... controls?" before putting every key of a set back. */
static void ask_reset(void)
{
    const char *id = TL("Reset controls");

    if (s_ask_reset < 0)
        return;
    if (!ImGui::IsPopupOpen(id))
        ImGui::OpenPopup(id);
    if (!ImGui::BeginPopupModal(id, NULL, ImGuiWindowFlags_AlwaysAutoResize
                                | ImGuiWindowFlags_NoSavedSettings))
        return;
    s_popup_open = true;
    ImGui::Text(T(s_ask_reset >= CONTROLS_PHOTO
                  ? N_("Put every %s key back to the defaults?")
                  : N_("Put every %s key and the mouse back to the defaults?")),
                T(set_name(s_ask_reset)));
    bool done = false;
    if (ImGui::Button(TL("Yes"))) {
        char keys[64][48];
        int set = s_ask_reset;
        int n = reset_keys(set, keys, 64);
        for (int i = 0; i < n; i++)
            save(keys[i], settings_default(keys[i]));
        controls_apply();
        fprintf(stderr, "[OVERLAY] %s controls reset\n", set_name(set));
        done = true;
    }
    ImGui::SameLine();
    bool no = ImGui::Button(TL("No"));
    ImGui::SetItemDefaultFocus();
    if (no || ImGui::IsKeyPressed(ImGuiKey_Escape, false)
           || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false))
        done = true;
    if (done) {
        s_ask_reset = -1;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

static bool same_section(const char *a, const char *b)
{
    return a == b || (a && b && !strcmp(a, b));
}

/* pad: single player's tables, with the controller binds' column (to-do
 * 39) and a header row naming the two. */
static bool begin_keys(const char *id, bool pad)
{
    if (!ImGui::BeginTable(id, pad ? 5 : 3, ImGuiTableFlags_RowBg
                           | ImGuiTableFlags_SizingStretchProp))
        return false;
    float px = ImGui::GetFontSize();
    ImGui::TableSetupColumn(pad ? T("Action") : "action",
                            ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn(pad ? T("Keys") : "key",
                            ImGuiTableColumnFlags_WidthFixed, px * 8.0f);
    ImGui::TableSetupColumn("##reset", ImGuiTableColumnFlags_WidthFixed,
                            ImGui::GetFrameHeight());
    if (pad) {
        ImGui::TableSetupColumn(T("Controller"), ImGuiTableColumnFlags_WidthFixed,
                                px * 10.5f);
        ImGui::TableSetupColumn("##pad_reset", ImGuiTableColumnFlags_WidthFixed,
                                ImGui::GetFrameHeight());
        ImGui::TableHeadersRow();
    }
    return true;
}

/* The keys' scheme (story_scheme; the table's rows) and the controller's
 * (story_pad_scheme; the Controller column): to-do 369, each its own. */
static bool story_modern(void)
{
    return strcmp(settings_get("story_scheme"), "modern") == 0;
}

static bool pad_modern(void)
{
    return strcmp(settings_get("story_pad_scheme"), "modern") == 0;
}

static unsigned saved_bind(int action, bool modern)
{
    const char *key = pad_binds_key(action, modern);
    unsigned b = key ? pad_binds_parse(settings_get(key)) : 0u;
    return b == ~0u ? 0u : b;
}

/* One action's controller button (to-do 39): another action with that button
 * at the same moment swaps to this one's old button; one that can't take it
 * (it clashes there too, or this one had none) is left with none; Pause can't
 * be left with none (refused). s_bind_msg says what happened. */
static void set_pad_bind(int action, bool modern, unsigned button)
{
    const unsigned old = saved_bind(action, modern);
    int c[PADB_ACTIONS], n, to[PADB_ACTIONS];
    char what[320];
    size_t len = 0;

    s_bind_msg[0] = what[0] = '\0';
    if (button == old)
        return;
    if (!button && pad_binds_required(action)) {
        snprintf(s_bind_msg, sizeof(s_bind_msg), T("%s needs a button"),
                 T(pad_binds_label(action, modern)));
        return;
    }
    n = pad_binds_clashes(action, modern, button, c, PADB_ACTIONS);
    if (n > PADB_ACTIONS)
        n = PADB_ACTIONS;
    for (int i = 0; i < n; i++) {
        int other[PADB_ACTIONS], m;
        bool clean = old != 0;
        m = clean ? pad_binds_clashes(c[i], modern, old, other, PADB_ACTIONS) : 0;
        for (int k = 0; k < m && k < PADB_ACTIONS && clean; k++)
            clean = other[k] == action;     /* it is moving away */
        to[i] = clean ? 1 : 0;
        if (!clean && pad_binds_required(c[i])) {
            snprintf(s_bind_msg, sizeof(s_bind_msg), T("%s is %s's, and %s needs a "
                     "button: give %s another first"), T(pad_binds_button_label(button)),
                     T(pad_binds_label(c[i], modern)), T(pad_binds_label(c[i], modern)),
                     T(pad_binds_label(c[i], modern)));
            return;
        }
    }
    for (int i = 0; i < n; i++) {
        save(pad_binds_key(c[i], modern), pad_binds_button_name(to[i] ? old : 0u));
        snprintf(what + len, sizeof(what) - len, "%s%s %s", len ? "; " : "",
                 T(pad_binds_label(c[i], modern)),
                 to[i] ? T("takes") : T("has no button now:"));
        len = strlen(what);
        if (to[i])
            snprintf(what + len, sizeof(what) - len, " %s",
                     T(pad_binds_button_label(old)));
        else
            snprintf(what + len, sizeof(what) - len, " %s", T("pick one"));
        len = strlen(what);
    }
    save(pad_binds_key(action, modern), pad_binds_button_name(button));
    controls_apply();
    if (what[0])
        snprintf(s_bind_msg, sizeof(s_bind_msg), "%s", what);
    fprintf(stderr, "[OVERLAY] controller bind: %s %s = %s%s%s%s\n",
            modern ? "modern" : "classic", pad_binds_name(action),
            pad_binds_button_name(button), what[0] ? " (" : "", what,
            what[0] ? ")" : "");
}

/* "Press a button" for s_bind_capture's action: a modal over the menu. The
 * pad is capture_bind's meanwhile; a drop-down for the mouse. */
static void ask_pad_bind(void)
{
    const char *id = TL("Set a controller button");

    if (s_bind_capture < 0)
        return;
    if (!ImGui::IsPopupOpen(id))
        ImGui::OpenPopup(id);
    if (!ImGui::BeginPopupModal(id, NULL, ImGuiWindowFlags_AlwaysAutoResize
                                | ImGuiWindowFlags_NoSavedSettings))
        return;
    s_popup_open = true;
    const int act = s_bind_capture;
    const bool modern = pad_modern();
    const unsigned cur = saved_bind(act, modern);
    bool done = false;
    char item[192];

    ImGui::TextUnformatted(T("On slot 1's controller, press the button for:"));
    ImGui::Text("    %s (%s)", T(pad_binds_label(act, modern)),
                modern ? T("Modern") : T("Classic"));
    ImGui::Text(T("Button now: %s"), cur ? T(pad_binds_button_label(cur)) : T("none"));
    note(N_("A button another action uses at the same moment swaps with this one. "
            "Back, Esc or Cancel: no change. Back and the D-pad can't be bound."));
    if (s_bind_cap_got) {
        unsigned b = s_bind_cap_got;
        s_bind_cap_got = 0;
        set_pad_bind(act, modern, b);
        done = saved_bind(act, modern) == b;
    }
    if (s_bind_msg[0])
        ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f), "%s", s_bind_msg);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14.0f);
    if (ImGui::BeginCombo("##pad_pick", cur ? T(pad_binds_button_label(cur)) : T("None"),
                          ImGuiComboFlags_HeightLarge)) {
        if (!pad_binds_required(act) && ImGui::Selectable(TL("None"), !cur) && cur) {
            set_pad_bind(act, modern, 0u);
            done = saved_bind(act, modern) == 0u;
        }
        for (int i = 0; i < pad_binds_choices(); i++) {
            const unsigned b = pad_binds_choice(i);
            int c[4];
            int n = pad_binds_clashes(act, modern, b, c, 4);
            int len = n > 0
                ? snprintf(item, sizeof(item), T("%s  (%s's)"),
                           T(pad_binds_button_label(b)), T(pad_binds_label(c[0], modern)))
                : snprintf(item, sizeof(item), "%s", T(pad_binds_button_label(b)));
            if (len > 0 && (size_t)len < sizeof(item))
                snprintf(item + len, sizeof(item) - (size_t)len, "###b%d", i);
            if (ImGui::Selectable(item, b == cur) && b != cur) {
                set_pad_bind(act, modern, b);
                done = saved_bind(act, modern) == b;
            }
            if (b == cur)
                ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    if (ImGui::Button(TL("Cancel")) || s_bind_cap_cancel
        || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        done = true;
        s_bind_msg[0] = '\0';
    }
    if (done) {
        s_bind_capture = -1;
        s_bind_cap_cancel = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

/* ---- To-do 356: the Advanced menu's Controls pages (controls_menu.cpp) ------
 * They ask with their own game-style boxes but take the key, the button and the
 * chord as F3 does (drain_events: keys, mouse buttons, the wheel, combos;
 * feed_pad: capture_bind, capture_chord), and change them as F3 does. Overlay
 * thread. Waiting answers -1; a key: its bind (>= 0); -2: Esc. */
extern "C" void overlay_capture_key(int set, int i)
{
    s_capture_set = set;
    s_capture_got = -1;
    s_capture_msg[0] = '\0';
    s_capture_cancel = false;
    s_capture_first = 0;
    s_capture_hover = false;            /* every click is a mouse button to set */
    s_capture_idx = i;
}

extern "C" int overlay_capture_key_poll(int *first, char *msg, size_t size)
{
    if (first)
        *first = s_capture_first;
    if (msg && size)
        snprintf(msg, size, "%s", s_capture_msg[0] ? T(s_capture_msg) : "");
    if (s_capture_cancel)
        return -2;
    return s_capture_got;
}

extern "C" void overlay_capture_key_end(void)
{
    s_capture_idx = -1;
    s_capture_got = -1;
    s_capture_first = 0;
    s_capture_cancel = false;
    s_capture_msg[0] = '\0';
}

extern "C" void overlay_set_key(int set, int i, long long keys)
{
    set_key(set, i, (ControlKeys)keys);
}

/* A controller button for single player's action (PADB_*): 0 waiting, a button's
 * bit, or -1 Back (no change); msg: why a press was not taken. */
extern "C" void overlay_capture_button(int action)
{
    s_bind_cap_got = 0;
    s_bind_cap_ready = false;
    s_bind_cap_cancel = false;
    s_bind_msg[0] = '\0';
    s_bind_capture = action;
}

extern "C" long overlay_capture_button_poll(char *msg, size_t size)
{
    if (msg && size)
        snprintf(msg, size, "%s", s_bind_msg[0] ? T(s_bind_msg) : "");
    if (s_bind_cap_cancel)
        return -1;
    return (long)s_bind_cap_got;
}

extern "C" void overlay_capture_button_end(void)
{
    s_bind_capture = -1;
    s_bind_cap_got = 0;
    s_bind_cap_cancel = false;
}

/* F3's set_pad_bind (the swap, the "needs a button" refusal); 1 = set, msg what
 * happened to another action (or why not). */
extern "C" int overlay_set_pad_bind(int action, int modern, unsigned button, char *msg,
                                    size_t size)
{
    set_pad_bind(action, modern != 0, button);
    if (msg && size)
        snprintf(msg, size, "%s", s_bind_msg);
    return saved_bind(action, modern != 0) == button;
}

/* A chord for chords' function fn: -1 waiting, a chord, -2 B alone (no change). */
extern "C" void overlay_capture_chord(int fn)
{
    s_chord_cap_got = -1;
    s_chord_cap_held = 0;
    s_chord_cap_ready = false;
    s_chord_cap_cancel = false;
    s_chord_msg[0] = '\0';
    s_chord_capture = fn;
}

extern "C" int overlay_capture_chord_poll(char *msg, size_t size)
{
    if (msg && size)
        snprintf(msg, size, "%s", s_chord_msg[0] ? T(s_chord_msg) : "");
    if (s_chord_cap_cancel)
        return -2;
    const int c = s_chord_cap_got;
    s_chord_cap_got = -1;
    return c;
}

extern "C" void overlay_capture_chord_end(void)
{
    s_chord_capture = -1;
    s_chord_cap_cancel = false;
    s_chord_msg[0] = '\0';
}

/* The row's button for the clash colours: the game's button it presses (the
 * table's), the photo table's chords as set. */
static const char *game_button(int set, int i)
{
    return set == CONTROLS_PHOTO ? controls_button(set, i)
                                 : controls_action(set, i)->button;
}

/* Swimming and the bat show no button (user 2026-10-29): there the button
 * is not the one on land. */
static bool shows_button(const ControlAction *a)
{
    return !a->section || (strcmp(a->section, "Swimming")
                           && strcmp(a->section, "Bat (Count Batula)"));
}

/* Shortcuts that do nothing in photo mode (Bullet time, Vampire Rat, the
 * Outfits menu): sharing a photo mode key with one is no clash. */
static bool not_in_photo(int i)
{
    return i == PHOTO_BULLET || i == PHOTO_BAT || i == PHOTO_OUTFIT;
}

/* The Debug menu's key with --debug, the cheat menu's once unlocked; before
 * that a normal game doesn't show it (SPEC 10.3). */
static bool row_hidden(int set, int i)
{
    /* To-do 192: the Weapon Selector's wheel key, once its cheat is unlocked. */
    if (set == CONTROLS_STORY && !cheat_unlocked(CHEAT_WEAPON)) {
        const ControlAction *a = controls_action(set, i);
        if (a && a->key && !strcmp(a->key, "story_weapon_wheel"))
            return true;
    }
    return set == CONTROLS_PHOTO
           && ((i == PHOTO_MENU && !cheats_menu_ok())
               || ((i == PHOTO_NOCLIP || i == PHOTO_MARK || i == PHOTO_FREECAM_SWAP)
                   && !settings_debug())
               || (i == PHOTO_BULLET && !cheat_unlocked(CHEAT_BULLET))
               || (i == PHOTO_BAT && !cheat_unlocked(CHEAT_BAT)));
}

static const char *row_label(int set, int i, const ControlAction *a)
{
    return set == CONTROLS_PHOTO && i == PHOTO_MENU && !settings_debug()
               ? N_("Cheat menu") : a->label;
}

/* keys_table for --dump-settings: every row of the set's table, single
 * player's with the scheme it belongs to (the launcher shows the chosen
 * scheme's), a section heading where keys_table starts a table. A row's
 * "section" and "clashes_all" say which rows its key clashes with, as
 * keys_table colours them. */
static void dump_keys(int set)
{
    static const char *const scheme_name[] = { NULL, "classic", "modern" };
    const ControlAction *a;
    const char *cur = NULL;
    int scheme;

    for (int i = 0; (a = controls_table_row(set, i, &scheme)); i++) {
        if (row_hidden(set, i) || !row_on_tab(set, i))
            continue;
        if (!same_section(a->section, cur)) {
            cur = a->section;
            section(cur);
        }
        dump_item("key", a->label, a->key);
        /* Photo mode's and the Shortcuts tab's rows are one table: their
         * keys clash across the two tabs. */
        if (set == CONTROLS_PHOTO)
            fputs(", \"clash_group\": \"photo\"", s_dump);
        /* keys_table's exception: Bullet time and Bat mode do nothing in
         * photo mode, so a photo-mode-only key shared with them is no clash. */
        if (set == CONTROLS_PHOTO && i > PHOTO_ANYWHERE_LAST)
            fputs(", \"photo_only\": true", s_dump);
        if (set == CONTROLS_PHOTO && not_in_photo(i))
            fputs(", \"not_in_photo\": true", s_dump);
        fputs(", \"button\": ", s_dump);
        settings_json_string(s_dump, set == CONTROLS_PHOTO ? controls_button(set, i)
                                                           : a->button);
        if (controls_apart(a->key, "story_interact"))
            fputs(", \"clash_free\": \"story_interact\"", s_dump);
        if (!shows_button(a))
            fputs(", \"button_shown\": false", s_dump);
        if (a->section) {
            fputs(", \"section\": ", s_dump);
            settings_json_string(s_dump, a->section);
        }
        if (scheme_name[scheme])
            fprintf(s_dump, ", \"scheme\": \"%s\"", scheme_name[scheme]);
        if (controls_table_pad(set, i) >= 0)
            fprintf(s_dump, ", \"pad\": \"%s\"",
                    pad_binds_name(controls_table_pad(set, i)));
        if (set == CONTROLS_PHOTO && i <= PHOTO_ANYWHERE_LAST)
            fputs(", \"clashes_all\": true", s_dump);
        fputs(" }", s_dump);
    }
}

/* A set's table of actions and their keys, one more table per section
 * (Swimming, Bat; Photo mode's two). A key also bound to another action of
 * the same table that presses another button shows orange; a section's keys
 * work elsewhere (in the water), so sharing a key with the main list is no
 * clash, and the bat's Launch and Fly up are both B. */
/* The controller binds for --dump-settings (to-do 39): the buttons one can
 * pick, and each action: its name (pad_<scheme>_<name> in settings.ini),
 * where it works (0 the main list, else a section's place), and whether it
 * needs a button. Two may share a button when they never act at once: Crouch
 * and Attack, a section's and the main list's, two places. */
static void dump_pad_binds(void)
{
    if (!dump_item("pad_binds", "Controller buttons", NULL))
        return;
    fputs(", \"buttons\": [", s_dump);
    for (int i = 0; i < pad_binds_choices(); i++) {
        fprintf(s_dump, "%s{ \"name\": ", i ? ", " : "");
        settings_json_string(s_dump, pad_binds_button_name(pad_binds_choice(i)));
        fputs(", \"label\": ", s_dump);
        settings_json_string(s_dump, pad_binds_button_label(pad_binds_choice(i)));
        fputs(" }", s_dump);
    }
    fputs("], \"actions\": [", s_dump);
    for (int a = 0; a < PADB_ACTIONS; a++) {
        fprintf(s_dump, "%s{ \"name\": ", a ? ", " : "");
        settings_json_string(s_dump, pad_binds_name(a));
        fprintf(s_dump, ", \"place\": %d, \"required\": %s, \"shares\": ",
                pad_binds_place(a), pad_binds_required(a) ? "true" : "false");
        settings_json_string(s_dump, a == PADB_CROUCH ? "attack"
                                     : a == PADB_ATTACK ? "crouch" : "");
        for (int m = 0; m < 2; m++) {
            fprintf(s_dump, ", \"%s\": ", m ? "modern" : "classic");
            if (pad_binds_key(a, m))
                settings_json_string(s_dump, pad_binds_label(a, m));
            else
                fputs("null", s_dump);
        }
        fputs(" }", s_dump);
    }
    fputs("] }", s_dump);
}

/* The Controller column's two cells for controller action pa (to-do 39) in
 * the controller's scheme (to-do 369): its button (a click asks for one) and
 * the reset icon; an action that scheme has none of (Aim in Classic) greyed. */
static void pad_cells(int pa, bool modern)
{
    char id[160];

    ImGui::TableNextColumn();
    if (!pad_binds_key(pa, modern)) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("-");
        ImGui::SetItemTooltip(T("Not in the controller's %s scheme"),
                              T(modern ? "Modern" : "Classic"));
        ImGui::TableNextColumn();
        return;
    }
    const unsigned cur = saved_bind(pa, modern);
    snprintf(id, sizeof(id), "%s###pad_%s", T(pad_binds_button_label(cur)),
             pad_binds_key(pa, modern));
    if (ImGui::Button(id, ImVec2(-FLT_MIN, 0.0f))) {
        s_bind_capture = pa;
        s_bind_cap_got = 0;
        s_bind_cap_ready = false;
        s_bind_cap_cancel = false;
        s_bind_msg[0] = '\0';
    }
    ImGui::SetItemTooltip("%s", T("Click, then press a button on slot 1's "
                                  "controller (or pick one)"));
    ImGui::TableNextColumn();
    const unsigned pdef = pad_binds_default(pa, modern);
    if (cur != pdef) {
        char tip[192];
        snprintf(id, sizeof(id), "##pad_reset_%s", pad_binds_key(pa, modern));
        snprintf(tip, sizeof(tip), T("Back to the default (%s)"),
                 pdef ? T(pad_binds_button_label(pdef)) : T("none"));
        if (reset_icon(id, tip))
            set_pad_bind(pa, modern, pdef);
    }
}

/* A controller action no row of the keys' scheme has (to-do 369: the
 * controller's Modern Aim with Classic keys): its own row, the keys greyed. */
static void pad_only_row(int pa)
{
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    ImGui::TextWrapped("%s", T(pad_binds_label(pa, true)));
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("-");
    ImGui::SetItemTooltip(T("Not in the keyboard's %s scheme"), T("Classic"));
    ImGui::TableNextColumn();
    pad_cells(pa, true);
}

static void keys_table(int set)
{
    char id[160];
    int n = controls_count(set);
    float gap = ImGui::GetStyle().ItemInnerSpacing.x;

    if (s_dump) {
        if (set == CONTROLS_STORY)
            dump_pad_binds();
        dump_keys(set);
        return;
    }
    {
        const char *section = NULL;
        const bool pad = set == CONTROLS_STORY;
        const bool modern = pad_modern();       /* the Controller column's (to-do 369) */
        bool open = begin_keys("##keys", pad);
        for (int i = 0; i < n; i++) {
            const ControlAction *a = controls_action(set, i);
            if (row_hidden(set, i) || !row_on_tab(set, i))
                continue;
            if (!same_section(a->section, section)) {
                if (open)
                    ImGui::EndTable();
                section = a->section;
                ImGui::SeparatorText(T(section));
                snprintf(id, sizeof(id), "##keys_%s", section);
                open = begin_keys(id, pad);
            }
            if (!open)
                continue;
            ControlKeys keys = controls_keys(set, i);
            char also[512];
            also[0] = '\0';
            /* Photo mode's "anywhere" keys (photo mode, pause, Report Bug,
             * Debug menu) clash with all its rows. Any of the row's keys
             * (to-do 38) on another row clashes, and so do a combo's side
             * effects (combo_notes). */
            for (int j = 0; j < n && keys; j++)
                if (j != i && !row_hidden(set, j)
                    && !controls_apart(a->key, controls_action(set, j)->key)
                    && (same_section(controls_action(set, j)->section,
                                     a->section)
                        || (set == CONTROLS_PHOTO
                            && (i <= PHOTO_ANYWHERE_LAST || j <= PHOTO_ANYWHERE_LAST)
                            /* Bullet time, Bat mode and Outfits do nothing in
                             * photo mode: sharing a photo mode key (the blur's
                             * B) is no clash (to-dos 184, 60, 59). */
                            && !(not_in_photo(i) && j > PHOTO_ANYWHERE_LAST)
                            && !(not_in_photo(j) && i > PHOTO_ANYWHERE_LAST)))
                    && (strcmp(game_button(set, j), game_button(set, i))
                        || !strcmp(game_button(set, i), "none"))) {
                    ControlKeys other = controls_keys(set, j);
                    const char *lj = controls_action(set, j)->label;
                    if (shares_key(keys, other))
                        add_note(also, sizeof(also), T("Also used for: %s"), T(lj));
                    combo_notes(also, sizeof(also), keys, other, T(lj));
                }

            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            /* The button beside the action when both fit, else under it:
             * the menu may be narrow. */
            char btn[96];
            snprintf(btn, sizeof(btn), "(%s)", T(controls_button(set, i)));
            ImGui::AlignTextToFramePadding();
            if (pad || !shows_button(a)) {
                ImGui::TextWrapped("%s", T(row_label(set, i, a)));
            } else if (ImGui::CalcTextSize(T(a->label)).x + gap
                + ImGui::CalcTextSize(btn).x
                <= ImGui::GetContentRegionAvail().x) {
                ImGui::TextUnformatted(T(a->label));
                ImGui::SameLine(0.0f, gap);
                ImGui::TextDisabled("%s", btn);
            } else {
                ImGui::TextWrapped("%s", T(a->label));
                ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle()
                                      .Colors[ImGuiCol_TextDisabled]);
                ImGui::TextWrapped("%s", btn);
                ImGui::PopStyleColor();
            }

            ImGui::TableNextColumn();
            snprintf(id, sizeof(id), "%s##%s", controls_keys_label(keys),
                     a->key);
            if (also[0])
                ImGui::PushStyleColor(ImGuiCol_Text,
                                      ImVec4(1.0f, 0.75f, 0.3f, 1.0f));
            if (ImGui::Button(id, ImVec2(-FLT_MIN, 0.0f))) {
                s_capture_set = set;
                s_capture_idx = i;
                s_capture_got = -1;
                s_capture_msg[0] = '\0';
                s_capture_cancel = false;
                s_capture_first = 0;
                s_capture_hover = true;   /* the click that asked */
            }
            if (also[0]) {
                ImGui::PopStyleColor();
                ImGui::SetItemTooltip("%s", also);
            }

            ImGui::TableNextColumn();
            ControlKeys def;
            if (controls_parse_keys(settings_default(a->key), &def) < 0)
                def = 0;
            if (keys != def) {
                char tip[160];
                snprintf(id, sizeof(id), "##reset_%s", a->key);
                snprintf(tip, sizeof(tip), T("Back to the default (%s)"),
                         controls_keys_label(def));
                if (reset_icon(id, tip))
                    set_key(set, i, def);
            }
            if (!pad)
                continue;
            /* The controller (to-do 39): the bind's button for the scheme,
             * or the fixed one (the sticks, Back, the D-pad, the camera
             * zoom) greyed. */
            const int pa = controls_pad_action(set, i);
            if (pa < 0) {
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle()
                                      .Colors[ImGuiCol_TextDisabled]);
                ImGui::TextWrapped("%s", T(a->button));
                ImGui::PopStyleColor();
                ImGui::SetItemTooltip("%s", T("The controller's own: not rebindable"));
                ImGui::TableNextColumn();
                continue;
            }
            pad_cells(pa, modern);
            /* To-do 369: the controller's Modern Aim has no row of the
             * keys' Classic scheme: its own row after the context action. */
            if (pa == PADB_CONTEXT && modern && !story_modern())
                pad_only_row(PADB_AIM);
        }
        if (open)
            ImGui::EndTable();
        if (pad && s_bind_msg[0] && s_bind_capture < 0)
            ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f), "%s", s_bind_msg);
    }
}

/* "Reset the controller buttons": the scheme shown's binds back to the
 * user's defaults (to-do 39), after a Yes beside it. The dump: a reset item
 * with both schemes' keys (the launcher resets the scheme shown). */
static void reset_binds_button(void)
{
    const bool modern = pad_modern();
    const char *scheme = modern ? N_("Modern") : N_("Classic");
    char q[256];

    snprintf(q, sizeof(q), T("Put every %s controller button back to its default?"),
             T(scheme));
    if (s_dump) {
        char keys[2 * PADB_ACTIONS][48];
        const char *list[2 * PADB_ACTIONS];
        int n = 0;
        for (int m = 0; m < 2; m++)
            for (int a = 0; a < PADB_ACTIONS; a++)
                if (pad_binds_key(a, m)) {
                    snprintf(keys[n], sizeof(keys[0]), "%s", pad_binds_key(a, m));
                    list[n] = keys[n];
                    n++;
                }
        dump_item("reset_pad", "Reset the controller buttons", NULL);
        fputs(", \"question\": ", s_dump);
        settings_json_string(s_dump, "Put every controller button of this scheme "
                                     "back to its default?");
        dump_list("keys", list, n);
        fputs(" }", s_dump);
        return;
    }
    if (s_binds_ask_reset) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(q);
        ImGui::SameLine();
        if (ImGui::Button(TL("Yes##binds_reset"))) {
            for (int a = 0; a < PADB_ACTIONS; a++)
                if (pad_binds_key(a, modern))
                    save(pad_binds_key(a, modern),
                         settings_default(pad_binds_key(a, modern)));
            controls_apply();
            s_bind_msg[0] = '\0';
            fprintf(stderr, "[OVERLAY] %s controller buttons reset\n", scheme);
            s_binds_ask_reset = false;
        }
        ImGui::SameLine();
        if (ImGui::Button(TL("No##binds_reset")))
            s_binds_ask_reset = false;
    } else if (ImGui::Button(TL("Reset the controller buttons"))) {
        s_binds_ask_reset = true;
    }
}

/* A set's "Reset all ... controls" button; it asks first (ask_reset). The
 * dump gives the question and what it puts back. */
static void reset_button(int set)
{
    char id[192];
    snprintf(id, sizeof(id), T("Reset all %s controls"), T(set_name(set)));
    if (s_dump) {
        char keys[64][48], q[256];
        const char *list[64];
        int n = reset_keys(set, keys, 64);
        for (int i = 0; i < n; i++)
            list[i] = keys[i];
        snprintf(q, sizeof(q), T(set >= CONTROLS_PHOTO
                 ? N_("Put every %s key back to the defaults?")
                 : N_("Put every %s key and the mouse back to the defaults?")),
                 T(set_name(set)));
        dump_item("reset", id, NULL);
        fputs(", \"question\": ", s_dump);
        settings_json_string(s_dump, q);
        dump_list("keys", list, n);
        fputs(" }", s_dump);
    }
    size_t len = strlen(id);
    snprintf(id + len, sizeof(id) - len, "###reset_set%d", set);
    if (ImGui::Button(id))
        s_ask_reset = set;
}

/* One player set's tab: the mouse, then its keys. */
static void controls_tab(int set)
{
    static const char *const prefix[] = { "story", "mp" };
    char key[64];

    section(N_("Mouse (looking around)"));
    snprintf(key, sizeof(key), "%s_mouse_x", prefix[set]);
    slider(N_("Sensitivity left and right"), key, 10.0f, 400.0f, "100",
           "%.0f %%", N_("Back to the default (100 %)"));
    snprintf(key, sizeof(key), "%s_mouse_y", prefix[set]);
    slider(N_("Sensitivity up and down"), key, 10.0f, 400.0f, "100", "%.0f %%",
           N_("Back to the default (100 %)"));
    snprintf(key, sizeof(key), "%s_invert_y", prefix[set]);
    checkbox(N_("Invert up and down"), key, true);

    section(set == CONTROLS_STORY ? N_("Keys and controller") : N_("Keys"));
    if (set == CONTROLS_STORY)
        info(N_("Click an action's keys to add or remove one (up to 3). Click its "
                "controller button to change it: slot 1's controller, for the "
                "controller scheme above (Classic and Modern each have their own). Button "
                "names are an Xbox controller's: on a PlayStation controller "
                "A / B / X / Y = Cross / Circle / Square / Triangle, LB / RB / LT / "
                "RT = L1 / R1 / L2 / R2, Start = Options."));
    else
        info(N_("Click an action's keys to add or remove one (up to 3). In "
                "brackets: the controller button it presses."));
    keys_table(set);
    reset_button(set);
    if (set == CONTROLS_STORY)
        reset_binds_button();
}

/* Photo mode's tab (SPEC 10.1): its keys only; in brackets the controller
 * button for the same thing. */
static void photo_tab(void)
{
    info(N_("Click an action's keys to add or remove one (up to 3). In brackets: "
            "the controller button that does the same."));
    s_photo_part = 0;
    keys_table(CONTROLS_PHOTO);
    reset_button(CONTROLS_PHOTO);
}

/* The Shortcuts tab: the photo table's other "anywhere" rows (see
 * SET_SHORTCUTS). */
static void shortcuts_tab(void)
{
    info(N_("Click an action's keys to add or remove one (up to 3). In brackets: "
            "the controller button that does the same."));
    s_photo_part = 1;
    keys_table(CONTROLS_PHOTO);
    s_photo_part = 0;
    reset_button(SET_SHORTCUTS);
}

/* Is input one of the four in t? */
static bool key_in(int input, const int *t)
{
    return input == t[0] || input == t[1] || input == t[2] || input == t[3];
}

/* An action's keys for the Menus tab, in table order: "E/Space/Enter";
 * all of W/A/S/D and all four arrows are shortened ("W/A/S/D or arrow
 * keys"). */
static void key_list(const int *keys, int n, char *out, size_t size)
{
    static const int wasd[4] = { 'W', 'A', 'S', 'D' };
    static const int arrows[4] = { VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT };
    bool w = true, a = true;
    size_t len;

    for (int t = 0; t < 4; t++) {
        bool hw = false, ha = false;
        for (int i = 0; i < n; i++) {
            hw |= keys[i] == wasd[t];
            ha |= keys[i] == arrows[t];
        }
        w &= hw;
        a &= ha;
    }
    snprintf(out, size, "%s", w ? "W/A/S/D" : "");
    for (int i = 0; i < n; i++) {
        if ((w && key_in(keys[i], wasd)) || (a && key_in(keys[i], arrows)))
            continue;
        len = strlen(out);
        snprintf(out + len, size - len, "%s%s", len ? "/" : "",
                 controls_key_label(keys[i]));
    }
    if (a) {
        len = strlen(out);
        snprintf(out + len, size - len, "%s", len ? T(" or arrow keys")
                                                  : T("Arrow keys"));
    }
}

/* The fixed keys of menus, cutscenes and the single player pause screen,
 * one table each: one line per action with all its keys, no controller
 * buttons (user 2026-10-26: the button column squeezed the tab). Rows
 * with the same label are one action; a row without a label is not
 * listed. width: the action column's, the same in every table so the
 * keys line up. section: only the set's rows of that section (NULL: its
 * main list; the multiplayer menu's map options are a section of the
 * menu keys). */
static void fixed_keys(int set, const char *section, const char *id,
                       float width)
{
    int n = controls_count(set);
    if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_RowBg))
        return;
    ImGui::TableSetupColumn("action", ImGuiTableColumnFlags_WidthFixed,
                            width);
    ImGui::TableSetupColumn("keys", ImGuiTableColumnFlags_WidthStretch);
    for (int i = 0; i < n; i++) {
        const char *label = controls_action(set, i)->label;
        bool seen = !*label
                    || !same_section(controls_action(set, i)->section,
                                     section);
        for (int j = 0; j < i && !seen; j++)
            seen = !strcmp(controls_action(set, j)->label, label);
        if (seen)
            continue;
        int keys[16], nk = 0;
        for (int j = i; j < n && nk < 16; j++)
            if (!strcmp(controls_action(set, j)->label, label))
                keys[nk++] = controls_key(set, j);
        char text[256];
        key_list(keys, nk, text, sizeof(text));
        if (dump_item("fixed", label, NULL)) {
            fputs(", \"keys\": ", s_dump);
            settings_json_string(s_dump, text);
            fputs(" }", s_dump);
        }
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(T(label));
        ImGui::TableNextColumn();
        ImGui::TextWrapped("%s", text);
    }
    ImGui::EndTable();
}

/* A host pad by its name: Windows' list for an Xbox pad 0-3 ("Xbox
 * Controller"), SDL's for a PlayStation pad 4-7 ("PS4 Controller"), with
 * its number when another connected one has the same name ("Xbox
 * Controller (2)"); "Controller 2" when it has no name, "Controller 3 (not
 * connected)" when it is gone (user 2026-10-28: numbers alone do not say
 * which controller is which). PlayStation and Switch pads (SDL's) count on
 * their own: "PlayStation / Switch controller 1". */
static void pad_label(int pad, char *out, size_t size)
{
    char other[96], num[96];
    bool twin = false;

    if (pad < CONTROLS_XINPUT_PADS)
        snprintf(num, sizeof(num), T("Controller %d"), pad + 1);
    else
        snprintf(num, sizeof(num), T("PlayStation / Switch controller %d"),
                 pad - CONTROLS_XINPUT_PADS + 1);
    if (!controls_pad_connected(pad)) {
        snprintf(out, size, T("%s (not connected)"), num);
        return;
    }
    if (!controls_pad_name(pad, out, (int)size)) {
        snprintf(out, size, "%s", num);
        return;
    }
    for (int q = 0; q < CONTROLS_HOST_PADS; q++)
        if (q != pad && controls_pad_name(q, other, (int)sizeof(other))
            && !strcmp(other, out))
            twin = true;
    if (twin) {
        size_t len = strlen(out);
        snprintf(out + len, size - len, " (%d)",
                 pad % CONTROLS_XINPUT_PADS + 1);
    }
}

/* A port's controller as the list shows it: No input, Any controller (with
 * the one it is now, for the port's own line), or a controller's label. */
static void port_source_name(int src, int port, char *out, size_t size)
{
    if (src == -1) {
        snprintf(out, size, "%s", T("No input"));
    } else if (src == -2) {
        int pad = port >= 0 ? controls_pad_of_port(port) : -1;
        char now[96];
        if (pad >= 0) {
            pad_label(pad, now, sizeof(now));
            snprintf(out, size, T("Any controller (%s)"), now);
        } else {
            snprintf(out, size, "%s", T("Any controller"));
        }
    } else {
        pad_label(src, out, size);
    }
}

/* To-do 356: the Advanced menu's Controller Options > Slots names them as F3 does. */
extern "C" void overlay_port_source_name(int src, int port, char *out, size_t size)
{
    port_source_name(src, port, out, size);
}

/* One slot's controller settings, F3 > Slots > Options (user 2026-11-15):
 * rumble and the sticks (to-do 29; in the Slots tab itself before) and gyro
 * aiming (to-do 35). Drawn in the Options window, and once a slot by the
 * dump (s_dump_slot), without the live parts (Calibrate, the meter). */
static void slot_options(int p)
{
    char rk[16], sk[24], dk[24], cs[24], gs[16], gm[16], gx[24], gy[24], gi[24], lk[16];
    float yaw = 0.0f, pitch = 0.0f;
    int gyro = s_dump ? CONTROLS_GYRO_HAS : controls_gyro_rate(p, &yaw, &pitch);

    snprintf(rk, sizeof(rk), "rumble%d", p + 1);
    snprintf(sk, sizeof(sk), "rumble_strength%d", p + 1);
    snprintf(dk, sizeof(dk), "stick_dead_zone%d", p + 1);
    snprintf(cs, sizeof(cs), "mp_camera_speed%d", p + 1);
    snprintf(lk, sizeof(lk), "pad_light%d", p + 1);
    snprintf(gs, sizeof(gs), "gyro_story%d", p + 1);
    snprintf(gm, sizeof(gm), "gyro_mp%d", p + 1);
    snprintf(gx, sizeof(gx), "gyro_speed_x%d", p + 1);
    snprintf(gy, sizeof(gy), "gyro_speed_y%d", p + 1);
    snprintf(gi, sizeof(gi), "gyro_invert_y%d", p + 1);

    section(N_("Rumble"));
    checkbox(N_("Rumble"), rk, true,
             N_("This controller rumbles (when the game's own Vibration option "
                "is on too); off: never"));
    /* The strength shown while rumble is on (as the Pop-in Fix's parts);
     * the dump lists it under its parent. */
    if (dumping() || strcmp(settings_get(rk), "0")) {
        ImGui::Indent();
        s_dump_parent = rk;
        slider(N_("Rumble strength"), sk, 0.0f, 200.0f, "100", "%.0f %%",
               N_("Back to the default (100 %: as the game asks)"));
        s_dump_parent = NULL;
        ImGui::Unindent();
    }
    /* To-do 499 (approved 2026-12-21): off by default. */
    checkbox(N_("Light bar"), lk, true,
             N_("A PlayStation controller's light shows Conker's energy in the story (orange, yellow, then red) and your "
                "team's colour in a match; off: its own colour"));
    /* To-do 500 (approved 2026-12-21): slot 1, off by default. */
    if (p == 0)
        checkbox(N_("Adaptive triggers"), "adaptive_triggers1", true,
                 N_("A DualSense's right trigger pushes back as the story's weapon asks: the slingshot's pull, the "
                    "shotgun's, crossbow's and bazooka's stop, the SMG's buzz"));

    section(N_("Sticks"));
    info(N_("How far a stick tilts before it moves anything: lower responds "
            "sooner, higher helps a stick that drifts (14 % is the game's "
            "own)."));
    /* Resets to the default 10 (user 2026-11-07), not the game's 14. */
    slider(N_("Stick dead zone"), dk, 0.0f, 40.0f, "10", "%.0f %%",
           N_("Back to the default (10 %)"));
    /* User 2026-11-15: the right stick's camera speed per controller, single
     * player (slot 1's alone) and multiplayer apart. */
    if (p == 0)
        slider(N_("Single player camera speed"), "story_camera_speed1", 25.0f,
               300.0f, "100", "%.0f %%", N_("Back to the default (100 %)"));
    /* To-do 498 (approved 2026-12-21): slot 1, off by default. */
    if (p == 0)
        checkbox(N_("Flick Stick"), "flick_stick1", true,
                 N_("Single player's normal camera: the right stick pushed to its edge turns the camera at once to "
                    "where it points (up = ahead, down = behind); turning the stick round turns the camera with it. "
                    "While aiming it aims as before. The gyro aims all the time then, without the left trigger"));
    slider(N_("Multiplayer camera speed"), cs, 25.0f, 300.0f, "100", "%.0f %%",
           N_("Back to the default (100 %)"));

    section(N_("Gyro aiming"));
    if (!(gyro & CONTROLS_GYRO_HAS))
        note(N_("This controller has no gyro. PlayStation controllers "
                "(DualShock 4, DualSense) and Switch controllers have one: "
                "these settings are used when one is in this slot."));
    checkbox(N_("Aim with the gyro in single player"), gs, true,
             N_("Turning the controller aims while a weapon is out and the "
                "left trigger is held"));
    checkbox(N_("Aim with the gyro in multiplayer"), gm, true,
             N_("Turning the controller aims all match long"));
    slider(N_("Gyro speed left / right"), gx, 25.0f, 1000.0f, "200", "%.0f %%",
           N_("Back to the default (200 %: the aim turns twice as far as the "
              "controller)"));
    slider(N_("Gyro speed up / down"), gy, 25.0f, 1000.0f, "200", "%.0f %%",
           N_("Back to the default (200 %: the aim turns twice as far as the "
              "controller)"));
    checkbox(N_("Invert gyro up / down"), gi, true,
             N_("Tilting the controller up aims down"));
    checkbox(N_("Correct gyro drift automatically"), "gyro_auto_calibrate", true,
             N_("While a controller is held still, its gyro's slow drift is "
                "measured and taken off (every controller). Off: only the "
                "Calibrate button does it."));
    if (s_dump)
        return;

    /* Live: Calibrate and a meter (a dot that follows the turn, square
     * root scale so a slow drift shows too). */
    bool has = (gyro & CONTROLS_GYRO_HAS) != 0;
    ImGui::BeginDisabled(!has);
    if (ImGui::Button(TL("Calibrate"))) {
        controls_gyro_calibrate(p);
        fprintf(stderr, "[OVERLAY] slot %d gyro calibrate\n", p + 1);
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("%s", T("Lay the controller down, still, and press: its "
                                  "gyro is measured for 2 seconds"));
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(!has ? ""
                           : gyro & CONTROLS_GYRO_CALIBRATING
                           ? T("Calibrating: keep it still...")
                           : gyro & CONTROLS_GYRO_STILL
                           ? T("Held still") : T("Turn the controller: the dot "
                                                 "follows"));
    if (has) {
        float s = ImGui::GetFontSize() * 4.0f;
        ImVec2 a = ImGui::GetCursorScreenPos();
        ImVec2 c(a.x + s * 0.5f, a.y + s * 0.5f);
        ImDrawList *dl = ImGui::GetWindowDrawList();
        ImU32 frame = ImGui::GetColorU32(ImGuiCol_Border);
        ImU32 dot = ImGui::GetColorU32(ImGuiCol_SliderGrabActive);
        float v[2] = { yaw, pitch };
        for (int i = 0; i < 2; i++) {
            float m = fabsf(v[i]) > 360.0f ? 1.0f : sqrtf(fabsf(v[i]) / 360.0f);
            v[i] = v[i] < 0.0f ? -m : m;
        }
        dl->AddRect(a, ImVec2(a.x + s, a.y + s), frame);
        dl->AddLine(ImVec2(c.x, a.y), ImVec2(c.x, a.y + s), frame);
        dl->AddLine(ImVec2(a.x, c.y), ImVec2(a.x + s, c.y), frame);
        dl->AddCircleFilled(ImVec2(c.x + v[0] * s * 0.5f,
                                   c.y - v[1] * s * 0.5f),
                            ImGui::GetFontSize() * 0.25f, dot);
        ImGui::Dummy(ImVec2(s, s));
        ImGui::SameLine();
        ImGui::Text("%.0f\xC2\xB0/s %s\n%.0f\xC2\xB0/s %s", fabsf(yaw),
                    yaw < 0.0f ? T("left") : T("right"), fabsf(pitch),
                    pitch < 0.0f ? T("down") : T("up"));
    }
}

/* The Options window of s_slot_opts's slot: a modal over F3, its state
 * here (not ImGui's popup stack, as ask_quit), so it is gone when the menu
 * opens again. Close, Esc or B close it (modals ignore them otherwise). */
static void slot_options_window(void)
{
    char id[128], name[160];

    if (s_slot_opts < 0)
        return;
    snprintf(id, sizeof(id), T("Slot %d controller"), s_slot_opts + 1);
    {
        size_t len = strlen(id);
        snprintf(id + len, sizeof(id) - len, "###slot_opts");
    }
    if (!ImGui::IsPopupOpen(id))
        ImGui::OpenPopup(id);
    float px = ImGui::GetFontSize();
    ImGui::SetNextWindowSizeConstraints(
        ImVec2(px * 24.0f, 0.0f),
        ImVec2(px * 40.0f, ImGui::GetIO().DisplaySize.y * 0.85f));
    if (!ImGui::BeginPopupModal(id, NULL, ImGuiWindowFlags_AlwaysAutoResize
                                | ImGuiWindowFlags_NoSavedSettings)) {
        s_slot_opts = -1;
        return;
    }
    s_popup_open = true;
    port_source_name(controls_port_source(s_slot_opts), s_slot_opts, name,
                     sizeof(name));
    ImGui::TextDisabled("%s", name);
    slot_options(s_slot_opts);
    ImGui::Separator();
    bool close = ImGui::Button(TL("Close"));
    if (close || (!s_item_active
                  && (ImGui::IsKeyPressed(ImGuiKey_Escape, false)
                      || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight,
                                             false)))) {
        s_slot_opts = -1;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

/* ---- F3 Slots > Chords (to-do 39; the user's plan 2026-11-17) -------------- */

/* A function's chord saved and in effect (chords_apply), c -1 = none. */
static void set_chord(int fn, int c)
{
    save(chords_fn_key(fn), c >= 0 ? chords_name(c) : "none");
    chords_apply();
    fprintf(stderr, "[OVERLAY] chord: %s = %s\n", chords_fn_label(fn),
            chords_fn_chord_label(fn));
}

/* "Press the chord" for s_chord_capture's function: a modal over the Chords
 * window. The pad is capture_chord's meanwhile; its buttons are for the
 * mouse and the keyboard. */
static void ask_chord(void)
{
    const char *id = TL("Set a chord");

    if (s_chord_capture < 0)
        return;
    if (!ImGui::IsPopupOpen(id))
        ImGui::OpenPopup(id);
    if (!ImGui::BeginPopupModal(id, NULL, ImGuiWindowFlags_AlwaysAutoResize
                                | ImGuiWindowFlags_NoSavedSettings))
        return;
    s_popup_open = true;
    const int fn = s_chord_capture;
    bool done = false;
    ImGui::TextUnformatted(T("On slot 1's controller, hold two buttons together for:"));
    ImGui::Text("    %s", T(chords_fn_label(fn)));
    ImGui::Text(T("Chord now: %s"), T(chords_fn_chord_label(fn)));
    note(N_("Hold one button and press the other: {Back} or {RB} with another button, "
            "a D-pad direction with {A}, {B}, {X}, {Y}, {LB}, {Start}, {RB} or {Back}, or both "
            "sticks clicked. {B} alone, Esc or Cancel: no change."));
    if (s_chord_cap_got >= 0) {
        const int c = s_chord_cap_got;
        const int o = chords_taken_by(fn, c);
        s_chord_cap_got = -1;
        if (c == chords_fn_chord(fn)) {
            done = true;
        } else if (o >= 0) {
            snprintf(s_chord_msg, sizeof(s_chord_msg), T("%s is %s's: pick another"),
                     T(chords_label(c)), T(chords_fn_label(o)));
        } else {
            set_chord(fn, c);
            done = true;
        }
    }
    if (s_chord_msg[0])
        ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f), "%s", s_chord_msg);
    if (!chords_fn_required(fn)) {
        if (ImGui::Button(TL("No chord"))) {
            set_chord(fn, -1);
            done = true;
        }
        ImGui::SameLine();
    }
    if (ImGui::Button(TL("Cancel")) || s_chord_cap_cancel
        || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        done = true;
    if (done) {
        s_chord_capture = -1;
        s_chord_cap_cancel = false;
        s_chord_msg[0] = '\0';
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

/* The chords and the functions for --dump-settings: the launcher's Slots
 * table has the same Chords button (the rows that show now: --debug, the
 * cheat unlocked; a shown function may not take a chord another shown one
 * has unless one is Photo Mode's and the other Cheats / Debug's). */
static void dump_chords(void)
{
    if (!dump_item("chords", "Chords", NULL))
        return;
    fputs(", \"chords\": [", s_dump);
    for (int c = 0; c < chords_count(); c++) {
        fprintf(s_dump, "%s{ \"name\": ", c ? ", " : "");
        settings_json_string(s_dump, chords_name(c));
        fputs(", \"label\": ", s_dump);
        settings_json_string(s_dump, chords_label(c));
        fputs(" }", s_dump);
    }
    fputs("], \"groups\": [", s_dump);
    for (int g = 0; g < CHORD_GROUPS; g++) {
        fprintf(s_dump, "%s{ \"name\": ", g ? ", " : "");
        settings_json_string(s_dump, chords_group_name(g));
        fputs(", \"tip\": ", s_dump);
        settings_json_string(s_dump, chords_group_tip(g));
        fputs(" }", s_dump);
    }
    fputs("], \"functions\": [", s_dump);
    bool first = true;
    for (int fn = 0; fn < CHORD_FNS; fn++) {
        if (!chords_fn_shown(fn))
            continue;
        fprintf(s_dump, "%s{ \"key\": ", first ? "" : ", ");
        first = false;
        settings_json_string(s_dump, chords_fn_key(fn));
        fputs(", \"label\": ", s_dump);
        settings_json_string(s_dump, chords_fn_label(fn));
        fputs(", \"tip\": ", s_dump);
        settings_json_string(s_dump, chords_fn_tip(fn));
        fprintf(s_dump, ", \"group\": %d, \"required\": %s }",
                chords_fn_group(fn), chords_fn_required(fn) ? "true" : "false");
    }
    fputs("] }", s_dump);
}

/* One function's row: its name, a drop-down of the chords (one another
 * function has and may not share: greyed, with its name), Press, reset. */
static void chord_row(int fn)
{
    char id[160], item[192];
    const int cur = chords_fn_chord(fn);
    const bool req = chords_fn_required(fn) != 0;

    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(T(chords_fn_label(fn)));
    ImGui::SetItemTooltip("%s", T(chords_fn_tip(fn)));
    if (req) {
        ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
        ImGui::TextDisabled("%s", T("(required)"));
        ImGui::SetItemTooltip("%s", T(chords_fn_tip(fn)));
    }

    ImGui::TableNextColumn();
    snprintf(id, sizeof(id), "##chord_%s", chords_fn_key(fn));
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::BeginCombo(id, cur >= 0 ? T(chords_label(cur)) : T("None"),
                          ImGuiComboFlags_HeightLarge)) {
        s_popup_open = true;
        if (!req && ImGui::Selectable(TL("None"), cur < 0) && cur >= 0)
            set_chord(fn, -1);
        for (int c = 0; c < chords_count(); c++) {
            const int o = chords_taken_by(fn, c);
            if (o >= 0)
                snprintf(item, sizeof(item), "%s  (%s)###c%d", T(chords_label(c)),
                         T(chords_fn_label(o)), c);
            else
                snprintf(item, sizeof(item), "%s###c%d", T(chords_label(c)), c);
            if (ImGui::Selectable(item, c == cur,
                                  o >= 0 ? ImGuiSelectableFlags_Disabled : 0)
                && c != cur)
                set_chord(fn, c);
            if (c == cur)
                ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }

    ImGui::TableNextColumn();
    snprintf(id, sizeof(id), "%s###press_%s", T("Press"), chords_fn_key(fn));
    if (ImGui::Button(id)) {
        s_chord_capture = fn;
        s_chord_cap_got = -1;
        s_chord_cap_held = 0;
        s_chord_cap_ready = false;
        s_chord_cap_cancel = false;
        s_chord_msg[0] = '\0';
    }
    ImGui::SetItemTooltip("%s", T("Set it by holding the chord on slot 1's controller"));

    ImGui::TableNextColumn();
    const int def = chords_find(settings_default(chords_fn_key(fn)));
    if (cur != def) {
        char tip[192];
        snprintf(id, sizeof(id), "##chord_reset_%s", chords_fn_key(fn));
        snprintf(tip, sizeof(tip), T("Back to the default (%s)"),
                 def >= 0 ? T(chords_label(def)) : T("none"));
        if (reset_icon(id, tip)) {
            if (chords_taken_by(fn, def) >= 0)
                snprintf(s_chord_msg, sizeof(s_chord_msg), T("%s is %s's now: "
                         "change that one first"), T(chords_label(def)),
                         T(chords_fn_label(chords_taken_by(fn, def))));
            else
                set_chord(fn, def);
        }
    }
}

/* The Chords window: a modal over F3 like a slot's Options, its state here.
 * The functions by group (Universal, Photo Mode, Cheats / Debug), the rows
 * that show now. Close, Esc or B close it. */
static void chords_window(void)
{
    const char *id = TL("Controller chords###chords");

    if (!s_chords_open)
        return;
    if (!ImGui::IsPopupOpen(id))
        ImGui::OpenPopup(id);
    float px = ImGui::GetFontSize();
    ImGui::SetNextWindowSizeConstraints(
        ImVec2(px * 30.0f, 0.0f),
        ImVec2(px * 44.0f, ImGui::GetIO().DisplaySize.y * 0.85f));
    if (!ImGui::BeginPopupModal(id, NULL, ImGuiWindowFlags_AlwaysAutoResize
                                | ImGuiWindowFlags_NoSavedSettings)) {
        s_chords_open = false;
        return;
    }
    s_popup_open = true;
    /* The columns as wide as their longest text, so nothing is cut. */
    const ImGuiStyle &style = ImGui::GetStyle();
    float w_fn = 0.0f, w_chord = 0.0f;
    for (int fn = 0; fn < CHORD_FNS; fn++) {
        float w = ImGui::CalcTextSize(T(chords_fn_label(fn))).x;
        if (chords_fn_required(fn))
            w += style.ItemInnerSpacing.x + ImGui::CalcTextSize(T("(required)")).x;
        w_fn = w > w_fn ? w : w_fn;
    }
    for (int c = 0; c < chords_count(); c++) {
        float w = ImGui::CalcTextSize(T(chords_label(c))).x;
        w_chord = w > w_chord ? w : w_chord;
    }
    w_chord += style.FramePadding.x * 2.0f + ImGui::GetFrameHeight();
    note(N_("Two buttons held together for our own extras, on slot 1's "
            "controller; one set for every controller, apart from its normal "
            "controls. Button names are an Xbox controller's: on a PlayStation "
            "controller Back = Share / Create, Start = Options, LB / RB = "
            "L1 / R1, A / B / X / Y = Cross / Circle / Square / Triangle."));
    for (int g = 0; g < CHORD_GROUPS; g++) {
        int fn, shown = 0;
        for (fn = 0; fn < CHORD_FNS; fn++)
            shown += chords_fn_group(fn) == g && chords_fn_shown(fn);
        if (!shown)
            continue;
        ImGui::SeparatorText(T(chords_group_name(g)));
        note(chords_group_tip(g));
        char tid[32];
        snprintf(tid, sizeof(tid), "##chords%d", g);
        if (!ImGui::BeginTable(tid, 4, ImGuiTableFlags_RowBg
                               | ImGuiTableFlags_SizingFixedFit))
            continue;
        ImGui::TableSetupColumn("fn", ImGuiTableColumnFlags_WidthFixed, w_fn);
        ImGui::TableSetupColumn("chord", ImGuiTableColumnFlags_WidthFixed, w_chord);
        ImGui::TableSetupColumn("press", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("reset", ImGuiTableColumnFlags_WidthFixed,
                                ImGui::GetFrameHeight());
        for (fn = 0; fn < CHORD_FNS; fn++)
            if (chords_fn_group(fn) == g && chords_fn_shown(fn))
                chord_row(fn);
        ImGui::EndTable();
    }
    if (s_chord_msg[0] && s_chord_capture < 0)
        ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f), "%s", s_chord_msg);
    ImGui::Separator();
    if (s_chords_ask_reset) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(T("Put every chord back to its default?"));
        ImGui::SameLine();
        if (ImGui::Button(TL("Yes##chords_reset"))) {
            for (int fn = 0; fn < CHORD_FNS; fn++)
                save(chords_fn_key(fn), settings_default(chords_fn_key(fn)));
            chords_apply();
            s_chord_msg[0] = '\0';
            fprintf(stderr, "[OVERLAY] chords reset\n");
            s_chords_ask_reset = false;
        }
        ImGui::SameLine();
        if (ImGui::Button(TL("No##chords_reset")))
            s_chords_ask_reset = false;
    } else if (ImGui::Button(TL("Reset all chords"))) {
        s_chords_ask_reset = true;
    }
    bool close = ImGui::Button(TL("Close"));
    ImGui::SetItemDefaultFocus();
    if (s_chord_capture < 0
        && (close || (!s_item_active
                      && (ImGui::IsKeyPressed(ImGuiKey_Escape, false)
                          || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight,
                                                 false))))) {
        s_chords_open = false;
        s_chords_ask_reset = false;
        s_chord_msg[0] = '\0';
        ImGui::CloseCurrentPopup();
    }
    ask_chord();
    ImGui::EndPopup();
}

/* The Slots tab: the game's four players, each with a list of
 * controllers and a box for the keyboard and mouse (user 2026-10-28). A
 * controller is one port's at a time: picking one another port has puts
 * that port back to No input. The keyboard boxes are one choice: ticking
 * one moves the keyboard there, unticking it turns the keyboard off (the
 * same as "Use keyboard and mouse" at the top). */
static void ports_tab(void)
{
    static const char *const values[] = {
        "none", "any", "1", "2", "3", "4", "ps1", "ps2", "ps3", "ps4",
    };
    static const int sources[] = { -1, -2, 0, 1, 2, 3, 4, 5, 6, 7 };
    bool kbm = strcmp(settings_get("keyboard_mouse"), "0") != 0;
    int kb = controls_keyboard_port();
    char key[32], name[192], id[96];

    if (!s_dump && s_goto_slot_opts >= 0) {     /* Back + Start's way in */
        s_slot_opts = s_goto_slot_opts;
        s_goto_slot_opts = -1;
    }

#ifndef _WIN32
    info(N_("Which controller is each player: slot 1 is player 1 (controller "
            "port 1 on the Xbox). The list shows the connected controllers by "
            "their names; PlayStation "
            "controllers (DualShock 4, DualSense) and Switch controllers "
            "(Pro Controller, a pair of Joy-Cons) work without other "
            "programs. A slot with "
            "no controller and no keyboard is empty, as if nothing were "
            "plugged in there; the game sees the change after a second."));
#else
    info(N_("Which controller is each player: slot 1 is player 1 (controller "
            "port 1 on the Xbox). The list shows the connected controllers by "
            "the names in Windows' game controller list; PlayStation "
            "controllers (DualShock 4, DualSense) and Switch controllers "
            "(Pro Controller, a pair of Joy-Cons) work without other "
            "programs. A slot with "
            "no controller and no keyboard is empty, as if nothing were "
            "plugged in there; the game sees the change after a second."));
#endif
    /* The launcher names the controllers from --list-pads; a controller is
     * one slot's at a time, and the keyboard boxes are one choice, as
     * below. */
    if (dump_item("slots", "Slots", NULL)) {
        fputs(", \"count\": 4, \"key\": \"controller_slot\", "
              "\"keyboard_key\": \"keyboard_slot\", "
              "\"keyboard_on_key\": \"keyboard_mouse\"", s_dump);
        dump_list("values", values, (int)(sizeof(values) / sizeof(values[0])));
        fputs(" }", s_dump);
    }
    if (!ImGui::BeginTable("##ports", 4, ImGuiTableFlags_SizingFixedFit))
        return;
    ImGui::TableSetupColumn(T("Slot"), ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableSetupColumn(T("Controller"), ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn(T("Keyboard"), ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableHeadersRow();
    for (int p = 0; p < 4; p++) {
        int cur = controls_port_source(p);
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::Text(T("Slot %d"), p + 1);

        ImGui::TableNextColumn();
        port_source_name(cur, p, name, sizeof(name));
        snprintf(id, sizeof(id), "##slot%d", p + 1);
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::BeginCombo(id, name)) {
            s_popup_open = true;
            for (int i = 0; i < (int)(sizeof(sources) / sizeof(sources[0]));
                 i++) {
                bool sel = sources[i] == cur;
                /* Only connected controllers, and the one set if it is
                 * gone, so the list says what the slot is set to. */
                if (sources[i] >= 0 && !sel
                    && !controls_pad_connected(sources[i]))
                    continue;
                port_source_name(sources[i], sel ? p : -1, name, sizeof(name));
                size_t len = strlen(name);
                snprintf(name + len, sizeof(name) - len, "###src%d", i);
                if (ImGui::Selectable(name, sel) && !sel) {
                    if (sources[i] != -1)
                        for (int q = 0; q < 4; q++)
                            if (q != p && controls_port_source(q) == sources[i]) {
                                snprintf(key, sizeof(key),
                                         "controller_slot%d", q + 1);
                                save(key, "none");
                            }
                    snprintf(key, sizeof(key), "controller_slot%d", p + 1);
                    save(key, values[i]);
                    controls_apply();
                    fprintf(stderr, "[OVERLAY] slot %d = %s\n", p + 1,
                            values[i]);
                }
                if (sel)
                    ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }

        ImGui::TableNextColumn();
        bool on = kbm && kb == p;
        snprintf(id, sizeof(id), "##kb%d", p + 1);
        if (ImGui::Checkbox(id, &on)) {
            if (on) {
                snprintf(name, sizeof(name), "%d", p + 1);
                save("keyboard_slot", name);
                save("keyboard_mouse", "1");
            } else {
                save("keyboard_mouse", "0");
            }
            controls_apply();
            fprintf(stderr, "[OVERLAY] keyboard and mouse: %s\n",
                    on ? name : "off");
        }
        ImGui::SetItemTooltip("%s", on ? T("The keyboard and mouse are this player")
                                       : T("Make the keyboard and mouse this player"));

        /* User 2026-11-15: each slot's controller settings behind its own
         * Options button (rumble, sticks, gyro). */
        ImGui::TableNextColumn();
        snprintf(id, sizeof(id), "%s###opts%d", T("Options"), p + 1);
        if (ImGui::Button(id)) {
            s_slot_opts = p;
            fprintf(stderr, "[OVERLAY] slot %d options\n", p + 1);
        }
        ImGui::SetItemTooltip(T("Rumble, sticks and gyro aiming for slot %d's "
                                "controller"), p + 1);
    }
    ImGui::EndTable();
    slot_options_window();
    /* User 2026-11-17: one Chords button for every controller. */
    dump_chords();
    if (ImGui::Button(TL("Chords"))) {
        s_chords_open = true;
        fprintf(stderr, "[OVERLAY] chords window\n");
    }
    ImGui::SetItemTooltip("%s", T("Two buttons held together for the menus, photo mode "
                                  "and cheats (every controller)"));
    chords_window();
    /* Always shown: a note coming and going moved the boxes under the
     * pointer. */
    info(N_("The mouse turns the camera directly only on slot 1; on another "
            "slot it works as that player's right stick."));
    checkbox(N_("Control when out of focus"), "control_out_of_focus", true,
             N_("Controllers keep playing the game while another window is in "
                "front. Off: they do nothing until the game window is in front "
                "again (the keyboard always waits)."));
    {   /* The user 2026-12-25: which button pictures the prompts show
         * (prompt_set.c reads it a few times a second). */
        static const char *const bp_values[] = { "auto", "xbox", "playstation", "switch",
                                                 "generic", "keyboard" };
        static const char *const bp_names[] = { N_("Automatic"), "Xbox", "PlayStation",
                                                "Switch", N_("Generic"), N_("Keyboard") };
        choice(N_("Button Prompts"), "button_prompts", bp_values, bp_names,
               (int)(sizeof(bp_values) / sizeof(bp_values[0])), true,
               N_("Which buttons and keys the game's prompts show. Automatic follows the "
                  "controller or keyboard you used last; the Generic buttons are for the "
                  "Steam Deck and controllers that are not Xbox, PlayStation or Switch ones."));
    }
    /* The dump: every slot's Options entries, each marked with its slot
     * (the launcher puts them behind that slot's Options button). */
    if (s_dump)
        for (int p = 0; p < 4; p++) {
            s_dump_slot = p + 1;
            slot_options(p);
            s_dump_slot = 0;
        }
}

/* One scheme's Classic / Modern on a line (to-do 369: the keys' and the
 * controller's, each its own), the buttons from x along it. */
static void scheme_choice(const char *label, const char *key, float x)
{
    static const char *const values[] = { "classic", "modern" };
    static const char *const names[] = { N_("Classic"), N_("Modern") };

    if (dump_item("radio", label, key)) {
        dump_list("values", values, 2);
        dump_list("names", names, 2);
        fputs(" }", s_dump);
    }
    int was = strcmp(settings_get(key), "modern") ? 0 : 1;
    int scheme = was;
    ImGui::PushID(key);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(T(label));
    ImGui::SameLine(x);
    ImGui::RadioButton(TL(names[0]), &scheme, 0);
    ImGui::SameLine();
    ImGui::RadioButton(TL(names[1]), &scheme, 1);
    ImGui::PopID();
    if (scheme != was) {
        save(key, values[scheme]);
        controls_apply();
        fprintf(stderr, "[OVERLAY] %s = %s\n", key, values[scheme]);
    }
}

static void story_tab(void)
{
    section(N_("Scheme"));
    {
        const float wk = ImGui::CalcTextSize(T("Keyboard scheme")).x;
        const float wc = ImGui::CalcTextSize(T("Controller scheme")).x;
        const float x = ImGui::GetCursorPosX() + ImGui::GetStyle().ItemSpacing.x * 2.0f
                      + (wk > wc ? wk : wc);
        scheme_choice(N_("Keyboard scheme"), "story_scheme", x);
        scheme_choice(N_("Controller scheme"), "story_pad_scheme", x);
    }
    {   /* To-do 495 (approved 2026-12-21): the controller's crouch and Modern's aim on a press. */
        static const char *const hold_values[] = { "hold", "toggle" };
        static const char *const hold_names[] = { N_("Hold"), N_("Toggle") };
        choice(N_("Crouch on the controller"), "story_crouch_mode", hold_values, hold_names, 2, true);
        if (pad_modern() || s_dump) {
            s_dump_scheme = "modern";
            choice(N_("Aim on the controller"), "story_aim_mode", hold_values, hold_names, 2, true);
            s_dump_scheme = NULL;
        }
    }
    controls_tab(CONTROLS_STORY);
}

static void mp_tab(void)
{
    static const char *const zoom_values[] = { "toggle", "hold" };
    static const char *const zoom_names[] = {
        N_("Toggle (press to zoom in, press again to zoom out)"),
        N_("Hold (zoomed in while the key is held)"),
    };

    /* To-do 368: the keys work whatever the profile's scheme (mp_keys_scheme): the
     * line asking for Emily is gone. */
    section(N_("Zoom"));
    choice(N_("Zoom key"), "mp_zoom_mode", zoom_values, zoom_names, 2, true);
    controls_tab(CONTROLS_MP);
}

static void menus_tab(void)
{
    static const int sets[] = {
        CONTROLS_MENU, CONTROLS_CUTSCENE, CONTROLS_PAUSE,
    };
    float w = 0.0f;

    checkbox(N_("Mouse in menus"), "menu_mouse", true,
             N_("The mouse in the game's menus: the pointer shows when the "
                "mouse moves; on the main menu the arrows at the sides (or a "
                "drag) turn, a click in the middle opens; right click goes "
                "back, the wheel moves up and down."));
    info(N_("Fixed keys, the same in every menu: the main menu, the "
            "multiplayer menus and pause menu. Esc goes back on the main "
            "menu and the multiplayer menus, and closes the multiplayer "
            "pause menu."));
    for (int set : sets)
        for (int i = 0; i < controls_count(set); i++) {
            float x = ImGui::CalcTextSize(T(controls_action(set, i)->label)).x;
            if (x > w)
                w = x;
        }
    w += ImGui::GetFontSize();
    section(N_("Menus"));
    fixed_keys(CONTROLS_MENU, NULL, "##menu_keys", w);
    section(N_("Cutscenes"));
    fixed_keys(CONTROLS_CUTSCENE, NULL, "##cutscene_keys", w);
    section(N_("Single player pause screen"));
    fixed_keys(CONTROLS_PAUSE, NULL, "##pause_keys", w);
    section(N_("Multiplayer menu"));
    fixed_keys(CONTROLS_MENU, "Multiplayer menu", "##mp_menu_keys", w);
}

struct ControlsTab {
    const char *name;
    void (*body)(void);
};
static const ControlsTab s_controls_tabs[] = {
    { N_("Single player"), story_tab },
    { N_("Multiplayer"), mp_tab },
    { N_("Photo mode"), photo_tab },
    { N_("Shortcuts"), shortcuts_tab },   /* the user 2026-12-01 */
    { N_("Menus"), menus_tab },
    { N_("Slots"), ports_tab },
};

static void build_controls(unsigned w, unsigned h, bool *close)
{
    place_window(MENU_CONTROLS, "controls_window", w, h, 40.0f, 0.85f);
    ImGui::Begin(TL("Controls"), NULL,
                 ImGuiWindowFlags_NoCollapse
                 | ImGuiWindowFlags_NoSavedSettings);
    checkbox(N_("Use keyboard and mouse"), "keyboard_mouse", true);
    {
        static const char *const now[] = {
            N_("In use now: the single player keys."),
            N_("In use now: the multiplayer keys (the game is in multiplayer)."),
            N_("In use now: the menu keys (see Menus)."),
            N_("In use now: the pause screen keys (see Menus)."),
            N_("In use now: the menu keys, Esc closes the menu (see Menus)."),
            N_("In use now: the cutscene keys (see Menus)."),
            N_("In use now: the single player keys, swimming at the surface."),
            N_("In use now: the single player keys, underwater."),
            N_("In use now: the single player keys on the beehive gun "
               "(Forward aims up, Back aims down)."),
            N_("In use now: the multiplayer keys in the Mule 52's gun seat "
               "(Forward aims up, Back aims down)."),
            /* The Vault's suit and the alien's tail: not listed (user
             * 2026-10-28). */
            N_("In use now: the single player keys."),
            N_("In use now: the single player keys."),
            N_("In use now: the single player keys, the bat on the ground."),
            N_("In use now: the single player keys, the bat flying."),
            N_("In use now: the photo mode keys."),
        };
        /* One line per key set (controls.h); photo mode was missing and
         * F3 in photo mode crashed on the read past the end (user
         * 2026-10-29). */
        static_assert(sizeof(now) / sizeof(now[0]) == CONTROLS_PHOTO + 1,
                      "a line per key set");
        int set = controls_mode();
        if (set >= 0 && set <= CONTROLS_PHOTO)
            note(now[set]);
    }

    /* The dump goes through every tab; the menu shows the chosen one. */
    if (s_dump) {
        for (const ControlsTab &t : s_controls_tabs) {
            if (dump_item("tab", t.name, NULL))
                fputs(" }", s_dump);
            t.body();
        }
    } else {
        /* F2's wrapping rows of tabs (to-do 229: German / French names
         * squeezed ImGui's tab bar to "Einzelsp..."); LB / RB step through
         * them as in F2. Back + Start's Controller Options: the Slots tab
         * chosen (ports_tab then opens the slot's window). */
        static int cur;
        const int n = (int)(sizeof(s_controls_tabs) / sizeof(s_controls_tabs[0]));
        const bool stepped = s_tab_step != 0;
        if (stepped)
            cur = (cur + s_tab_step + n) % n;
        s_tab_step = 0;
        if (s_goto_slot_opts >= 0)
            for (int i = 0; i < n; i++)
                if (s_controls_tabs[i].body == ports_tab)
                    cur = i;
        cur = wrapped_tabs("##sets", s_controls_tabs, n, cur, stepped);
        s_controls_tabs[cur].body();
    }

    if (s_error[0])
        ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "%s", s_error);
    ImGui::Separator();
    if (ImGui::Button(TL("Back to the game")))
        *close = true;
    ImGui::SameLine();
    note(N_("(F3, Esc, {B} or {Start})"));
    ask_key();
    ask_pad_bind();
    ask_reset();
    s_item_active = ImGui::IsAnyItemActive();
    remember_window("controls_window", w, h);
    ImGui::End();
}

/* ---- photos ---------------------------------------------------------------- */

/* A photo: the back buffer as the overlay hook gets it (after the filter
 * chain, before any ImGui text) copied to a staging texture and read back
 * at once (one short stall, the world is frozen anyway), turned into
 * 24-bit BGR rows and handed to a thread that writes the PNG with WIC, so
 * the executor does not wait for the encoder. Into photo_dir,
 * conker_<date>_<time>.png (_2, _3 ... when taken in the same second). */
struct Shot {
    BYTE *bgr;
    unsigned w, h;
    wchar_t path[MAX_PATH];
    char name[MAX_PATH];
    long seq;                       /* a console shot's number (0 = a photo) */
    char tag[16];                   /* a big photo's "_4x", before .png (to-do 514) */
    bool big;                       /* s_big_writing is this one's */
    bool less;                      /* smaller than asked: the memory */
};
static volatile LONG s_big_writing; /* a big photo's PNG is being written */

static void dev_shot_result(long seq, int state, const char *msg);

static char s_shot_msg[160];        /* the last photo's outcome (s_lock): its argument */
static const char *s_shot_fmt;      /* and its English format, translated when shown */
static DWORD s_shot_msg_at;         /* GetTickCount when it was set */

static void shot_message(const char *fmt, const char *arg)
{
    EnterCriticalSection(&s_lock);
    s_shot_fmt = fmt;
    snprintf(s_shot_msg, sizeof(s_shot_msg), "%s", arg);
    s_shot_msg_at = GetTickCount();
    LeaveCriticalSection(&s_lock);
}

/* The message while it is fresh (4 s), else false. */
static bool shot_message_now(char *out, size_t size)
{
    bool fresh;
    EnterCriticalSection(&s_lock);
    fresh = s_shot_fmt && GetTickCount() - s_shot_msg_at < 4000;
    if (fresh)
        snprintf(out, size, T(s_shot_fmt), s_shot_msg);
    LeaveCriticalSection(&s_lock);
    return fresh;
}

template <class T> static void release(T *&p)
{
    if (p) {
        p->Release();
        p = NULL;
    }
}

/* 24-bit BGR rows (w x h) as a PNG at path, with WIC; COM is set up on
 * this thread. No half-written file is left behind. Native Linux (N3.10):
 * src/png_write.c instead (winui_posix.cpp). */
#ifndef _WIN32
static HRESULT write_png(const wchar_t *path, const BYTE *bgr, unsigned w,
                         unsigned h)
{
    char p[MAX_PATH * 4];
    if (!conker_wpath_utf8(path, p, sizeof p))
        return E_INVALIDARG;
    return conker_png_write_bgr(p, bgr, w, h) == 0 ? S_OK : E_FAIL;
}
#else
static HRESULT write_png(const wchar_t *path, const BYTE *bgr, unsigned w,
                         unsigned h)
{
    IWICImagingFactory *fac = NULL;
    IWICStream *st = NULL;
    IWICBitmapEncoder *enc = NULL;
    IWICBitmapFrameEncode *fr = NULL;
    WICPixelFormatGUID fmt = GUID_WICPixelFormat24bppBGR;
    UINT stride = w * 3;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, NULL,
                                  CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&fac));
    bool made = false;

    if (SUCCEEDED(hr))
        hr = fac->CreateStream(&st);
    if (SUCCEEDED(hr))
        hr = st->InitializeFromFilename(path, GENERIC_WRITE);
    if (SUCCEEDED(hr)) {
        made = true;
        hr = fac->CreateEncoder(GUID_ContainerFormatPng, NULL, &enc);
    }
    if (SUCCEEDED(hr))
        hr = enc->Initialize(st, WICBitmapEncoderNoCache);
    if (SUCCEEDED(hr))
        hr = enc->CreateNewFrame(&fr, NULL);
    if (SUCCEEDED(hr))
        hr = fr->Initialize(NULL);
    if (SUCCEEDED(hr))
        hr = fr->SetSize(w, h);
    if (SUCCEEDED(hr))
        hr = fr->SetPixelFormat(&fmt);
    if (SUCCEEDED(hr) && fmt != GUID_WICPixelFormat24bppBGR)
        hr = E_FAIL;
    if (SUCCEEDED(hr))
        hr = fr->WritePixels(h, stride, stride * h, (BYTE *)bgr);
    if (SUCCEEDED(hr))
        hr = fr->Commit();
    if (SUCCEEDED(hr))
        hr = enc->Commit();
    release(fr);
    release(enc);
    release(st);
    release(fac);
    if (FAILED(hr) && made)
        DeleteFileW(path);
    return hr;
}
#endif

static DWORD WINAPI write_shot(void *arg)
{
    Shot *s = (Shot *)arg;
    HRESULT com = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    HRESULT hr = write_png(s->path, s->bgr, s->w, s->h);
    char msg[160];

    if (s->big)                     /* before its message: photo_shot_tick's "Taking" can't come after it */
        InterlockedExchange(&s_big_writing, 0);
    if (s->seq) {
        if (SUCCEEDED(hr)) {
            snprintf(msg, sizeof(msg), "Shot saved: %s (%ux%u)", s->name, s->w, s->h);
            fprintf(stderr, "[SHOT] saved %s (%ux%u)\n", s->name, s->w, s->h);
        } else {
            snprintf(msg, sizeof(msg), "Shot %s could not be written (0x%08lX)", s->name,
                     (unsigned long)hr);
            fprintf(stderr, "[SHOT] %s could not be written: 0x%08lX\n", s->name,
                    (unsigned long)hr);
        }
        dev_shot_result(s->seq, SUCCEEDED(hr) ? 1 : -1, msg);
    } else if (SUCCEEDED(hr)) {
        shot_message(s->less ? N_("Photo saved, smaller than set (not enough video memory): %s")
                             : N_("Photo saved: %s"), s->name);
        fprintf(stderr, "[PHOTO] saved %s (%ux%u)\n", s->name, s->w, s->h);
    } else {
        snprintf(msg, sizeof(msg), "0x%08lX", (unsigned long)hr);
        shot_message(N_("The photo could not be saved (%s)"), msg);
        fprintf(stderr, "[PHOTO] %s could not be written: 0x%08lX\n",
                s->name, (unsigned long)hr);
    }
    free(s->bgr);
    delete s;
    if (SUCCEEDED(com))
        CoUninitialize();
    return 0;
}

/* The folder photos go to: photo_folder (UTF-8, chosen in the photo
 * panel), else Photos\ in the save folder. Executor thread (settings). */
static void photo_dir(wchar_t *out, size_t n)
{
    const char *f = settings_get("photo_folder");
    wchar_t save[MAX_PATH];

    if (f && f[0] && MultiByteToWideChar(CP_UTF8, 0, f, -1, out, (int)n) > 0)
        return;
    if (!MultiByteToWideChar(CP_ACP, 0, settings_save_dir(), -1, save,
                             MAX_PATH))
        save[0] = L'\0';
    swprintf(out, n, L"%ls\\Photos", save);
}

/* The folder made if missing; a name not yet taken. */
static bool shot_path(Shot *s)
{
    wchar_t dir[MAX_PATH], name[64];
    char stamp[32];
    time_t t = time(NULL);
    struct tm tm;

    photo_dir(dir, MAX_PATH);
    SHCreateDirectoryExW(NULL, dir, NULL);
    localtime_s(&tm, &t);
    strftime(stamp, sizeof(stamp), "%Y-%m-%d_%H-%M-%S", &tm);
    for (int n = 1; n < 100; n++) {
        if (n == 1)
            snprintf(s->name, sizeof(s->name), "conker_%s%s.png", stamp, s->tag);
        else
            snprintf(s->name, sizeof(s->name), "conker_%s_%d%s.png", stamp, n, s->tag);
        MultiByteToWideChar(CP_ACP, 0, s->name, -1, name, 64);
        if (swprintf(s->path, MAX_PATH, L"%ls\\%ls", dir, name) < 0)
            return false;
        if (GetFileAttributesW(s->path) == INVALID_FILE_ATTRIBUTES)
            return true;
    }
    return false;
}

/* ---- the photo folder ------------------------------------------------------ */

/* The photo panel's folder buttons: the folder dialog (pick) or Explorer
 * (open) on a thread of their own, as both wait on the shell. The dialog
 * hands the chosen folder back through s_picked; the executor saves it. */
struct FolderJob {
    bool pick;
    wchar_t dir[MAX_PATH];
};

static volatile LONG s_picking;     /* the folder dialog is up */
static volatile LONG s_picked_new;  /* s_picked holds a new choice */
static char s_picked[MAX_PATH];     /* UTF-8 (s_lock) */

static DWORD WINAPI folder_job(void *arg)
{
    FolderJob *j = (FolderJob *)arg;
    HRESULT com = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED
                                 | COINIT_DISABLE_OLE1DDE);

    if (!j->pick) {
        SHCreateDirectoryExW(NULL, j->dir, NULL);
        HINSTANCE r = ShellExecuteW(NULL, L"open", j->dir, NULL, NULL,
                                    SW_SHOWNORMAL);
        fprintf(stderr, "[PHOTO] folder opened%s\n",
                (INT_PTR)r > 32 ? "" : " (failed)");
#ifndef _WIN32
    } else {
        /* Native Linux (N3.10): SDL's folder dialog (the desktop portal, else
         * zenity / kdialog), asked through the game window. */
        char start[MAX_PATH * 4], got[MAX_PATH * 4];
        int rc;
        SHCreateDirectoryExW(NULL, j->dir, NULL);
        conker_wpath_utf8(j->dir, start, sizeof start);
        rc = conker_pick_folder(start, "Photo folder", got, sizeof got);
        if (rc == 1) {
            EnterCriticalSection(&s_lock);
            snprintf(s_picked, MAX_PATH, "%s", got);
            InterlockedExchange(&s_picked_new, 1);
            LeaveCriticalSection(&s_lock);
        } else if (rc < 0) {
            /* SDL answers at once without a portal or zenity (checked in
             * WSL): said under the buttons, as a photo's outcome is. */
            fprintf(stderr, "[PHOTO] no folder dialog on this desktop\n");
            shot_message(N_("No folder dialog on this desktop (zenity or a desktop portal "
                            "is needed); the folder is unchanged"), "");
        }
        InterlockedExchange(&s_picking, 0);
    }
#else
    } else {
        IFileOpenDialog *dlg = NULL;
        IShellItem *item = NULL;
        wchar_t *path = NULL;
        DWORD o = 0;
        HRESULT hr = CoCreateInstance(__uuidof(FileOpenDialog), NULL,
                                      CLSCTX_INPROC_SERVER,
                                      IID_PPV_ARGS(&dlg));
        if (SUCCEEDED(hr)) {
            dlg->GetOptions(&o);
            dlg->SetOptions(o | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM
                            | FOS_PATHMUSTEXIST);
            dlg->SetTitle(L"Photo folder");
            SHCreateDirectoryExW(NULL, j->dir, NULL);
            if (SUCCEEDED(SHCreateItemFromParsingName(j->dir, NULL,
                                                      IID_PPV_ARGS(&item)))) {
                dlg->SetFolder(item);
                item->Release();
                item = NULL;
            }
            hr = dlg->Show(s_hwnd);
        }
        if (SUCCEEDED(hr))
            hr = dlg->GetResult(&item);
        if (SUCCEEDED(hr))
            hr = item->GetDisplayName(SIGDN_FILESYSPATH, &path);
        if (SUCCEEDED(hr)) {
            EnterCriticalSection(&s_lock);
            if (WideCharToMultiByte(CP_UTF8, 0, path, -1, s_picked, MAX_PATH,
                                    NULL, NULL) > 0)
                InterlockedExchange(&s_picked_new, 1);
            LeaveCriticalSection(&s_lock);
        }
        if (path)
            CoTaskMemFree(path);
        if (item)
            item->Release();
        if (dlg)
            dlg->Release();
        InterlockedExchange(&s_picking, 0);
    }
#endif
    delete j;
    if (SUCCEEDED(com))
        CoUninitialize();
    return 0;
}

static void start_folder_job(bool pick)
{
    FolderJob *j = new FolderJob();
    j->pick = pick;
    photo_dir(j->dir, MAX_PATH);
    if (pick)
        InterlockedExchange(&s_picking, 1);
    HANDLE t = CreateThread(NULL, 0, folder_job, j, 0, NULL);
    if (t) {
        CloseHandle(t);
    } else {
        delete j;
        InterlockedExchange(&s_picking, 0);
    }
}

/* A folder the dialog chose, to settings.ini (executor thread). */
static void take_picked_folder(void)
{
    char dir[MAX_PATH];

    if (!s_picked_new || !InterlockedExchange(&s_picked_new, 0))
        return;
    EnterCriticalSection(&s_lock);
    snprintf(dir, sizeof(dir), "%s", s_picked);
    LeaveCriticalSection(&s_lock);
    save("photo_folder", dir);
    fprintf(stderr, "[PHOTO] photo folder: %s\n", dir);
}

/* The back buffer as the overlay hook gets it (after the filter chain,
 * before any ImGui) as 24-bit BGR rows, malloc'd, *pw x *ph; NULL with a
 * reason in *why. A staging copy read back at once: one short stall. */
/* A 16-bit float as an 8-bit value, as the GPU writes a 0..1 colour into
 * an 8-bit target (clamped, rounded to nearest). */
static BYTE half_to_byte(UINT16 h)
{
    const unsigned e = (h >> 10) & 0x1F, m = h & 0x3FF;
    float f;

    if (h & 0x8000)
        return 0;
    if (e == 31)
        return m ? 0 : 255;                     /* NaN, +inf */
    f = e ? ldexpf((float)(m | 0x400), (int)e - 25)
          : ldexpf((float)m, -24);
    return f >= 1.0f ? 255 : (BYTE)(f * 255.0f + 0.5f);
}

static BYTE *grab_back_buffer(ID3D11Device *dev, ID3D11DeviceContext *ctx,
                              ID3D11RenderTargetView *rtv, unsigned *pw,
                              unsigned *ph, const char **why)
{
    ID3D11Resource *res = NULL;
    ID3D11Texture2D *bb = NULL, *flat = NULL, *stage = NULL, *src;
    D3D11_TEXTURE2D_DESC d, sd;
    D3D11_MAPPED_SUBRESOURCE m;
    BYTE *bgr = NULL;
    int order;          /* 0 BGRA, 1 RGBA, 2 RGB10A2, 3 RGBA 16-bit float */

    *why = NULL;
    rtv->GetResource(&res);
    if (!res || FAILED(res->QueryInterface(IID_PPV_ARGS(&bb)))) {
        *why = "no back buffer";
        goto done;
    }
    bb->GetDesc(&d);
    switch (d.Format) {
    case DXGI_FORMAT_B8G8R8A8_UNORM: case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8X8_UNORM: case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
        order = 0;
        break;
    case DXGI_FORMAT_R8G8B8A8_UNORM: case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        order = 1;
        break;
    case DXGI_FORMAT_R10G10B10A2_UNORM:
        order = 2;
        break;
    case DXGI_FORMAT_R16G16B16A16_FLOAT:
        /* HDR output (to-do 239): the SDR picture before the HDR step. */
        order = 3;
        break;
    default:
        *why = "back buffer format not handled";
        goto done;
    }
    src = bb;
    if (d.SampleDesc.Count > 1) {
        sd = d;
        sd.SampleDesc.Count = 1;
        sd.SampleDesc.Quality = 0;
        sd.MipLevels = sd.ArraySize = 1;
        sd.BindFlags = 0;
        sd.MiscFlags = 0;
        sd.Usage = D3D11_USAGE_DEFAULT;
        sd.CPUAccessFlags = 0;
        if (FAILED(dev->CreateTexture2D(&sd, NULL, &flat))) {
            *why = "no resolve texture";
            goto done;
        }
        ctx->ResolveSubresource(flat, 0, bb, 0, d.Format);
        src = flat;
    }
    sd = d;
    sd.SampleDesc.Count = 1;
    sd.SampleDesc.Quality = 0;
    sd.MipLevels = sd.ArraySize = 1;
    sd.BindFlags = 0;
    sd.MiscFlags = 0;
    sd.Usage = D3D11_USAGE_STAGING;
    sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(dev->CreateTexture2D(&sd, NULL, &stage))) {
        *why = "no staging texture";
        goto done;
    }
    ctx->CopySubresourceRegion(stage, 0, 0, 0, 0, src, 0, NULL);
    if (FAILED(ctx->Map(stage, 0, D3D11_MAP_READ, 0, &m))) {
        *why = "the copy could not be read";
        goto done;
    }
    bgr = (BYTE *)malloc((size_t)d.Width * d.Height * 3);
    if (bgr) {
        const unsigned step = order == 3 ? 8 : 4;
        for (unsigned y = 0; y < d.Height; y++) {
            const BYTE *in = (const BYTE *)m.pData + (size_t)y * m.RowPitch;
            BYTE *out = bgr + (size_t)y * d.Width * 3;
            for (unsigned x = 0; x < d.Width; x++, in += step, out += 3) {
                if (order == 3) {
                    UINT16 v[3];
                    memcpy(v, in, sizeof v);
                    out[2] = half_to_byte(v[0]);
                    out[1] = half_to_byte(v[1]);
                    out[0] = half_to_byte(v[2]);
                } else if (order == 0) {
                    out[0] = in[0]; out[1] = in[1]; out[2] = in[2];
                } else if (order == 1) {
                    out[0] = in[2]; out[1] = in[1]; out[2] = in[0];
                } else {
                    UINT32 v;
                    memcpy(&v, in, 4);
                    out[2] = (BYTE)((v & 0x3FF) >> 2);
                    out[1] = (BYTE)(((v >> 10) & 0x3FF) >> 2);
                    out[0] = (BYTE)(((v >> 20) & 0x3FF) >> 2);
                }
            }
        }
    }
    ctx->Unmap(stage, 0);
    if (!bgr)
        *why = "out of memory";
    *pw = d.Width;
    *ph = d.Height;
done:
    release(stage);
    release(flat);
    release(bb);
    release(res);
    return bgr;
}

static void take_shot(ID3D11Device *dev, ID3D11DeviceContext *ctx,
                      ID3D11RenderTargetView *rtv, bool less)
{
    const char *why = NULL;
    unsigned w = 0, h = 0;
    BYTE *bgr = grab_back_buffer(dev, ctx, rtv, &w, &h, &why);

    if (bgr) {
        Shot *s = new Shot();
        s->bgr = bgr;
        s->w = w;
        s->h = h;
        s->less = less;
        if (!shot_path(s)) {
            why = "no free file name in Photos";
        } else {
            HANDLE t = CreateThread(NULL, 0, write_shot, s, 0, NULL);
            if (t) {
                CloseHandle(t);
                s = NULL;               /* the thread's now */
            } else {
                why = "no writer thread";
            }
        }
        if (s) {
            free(s->bgr);
            delete s;
        }
    }
    if (why) {
        shot_message(N_("The photo could not be taken (%s)"), why);
        fprintf(stderr, "[PHOTO] no photo: %s\n", why);
    }
}

/* Super-resolution photos (to-do 514, approved 2026-12-21: "photo mode's picture taken at 2-4x the window's size: the
 * frozen frame drawn again at a higher render scale for the PNG only"). photo_size 2-4: big_start puts the render scale up
 * and asks the toolkit for the frame drawn at it (xbox_GrabFrame), a few presents later big_got has its rows, puts the
 * scale back (big_end) and gives them to the writer thread. The scale is back in every case: a grab that fails or
 * never comes (big_got with a reason: the toolkit gives up after 60 presents, or at once without a swap chain),
 * photo mode left or another level (photo_shot_tick), 30 s gone. It goes back to what F2 and Automatic resolution say at
 * that moment, not to a remembered number, so a change made meanwhile holds. No picture at that size: once more a
 * size smaller, then the ordinary photo, so one always comes out. All on the executor thread. */
struct BigShot {
    int factor;                     /* asked of the toolkit now */
    unsigned bw, bh;                /* the picture's own size */
    bool less;                      /* smaller than set */
    bool retried;
    bool plain;                     /* nothing big came: the ordinary photo at the next hook */
    DWORD t0;
};
static BigShot s_big;

struct PhotoSize {
    unsigned w, h;
    int pct;                        /* the render scale it needs, for xbox_SetRenderScale */
    int limit;                      /* why it is smaller than asked: xbox_RenderScaleSizeAt's, 0 = it isn't */
};

static int photo_factor(void)
{
    const int f = atoi(settings_get("photo_size"));
    return f < 1 ? 1 : f > 4 ? 4 : f;
}

/* A photo f times a bw x bh picture. A render scale already above that stays: the grab shrinks its frame. */
static PhotoSize photo_size_at(int f, unsigned bw, unsigned bh)
{
    PhotoSize p;
    const int top = ar_top();

    p.pct = top > f * 100 ? top : f * 100;
    if (p.pct > 1000)               /* the most xbox_SetRenderScale takes; it refuses more */
        p.pct = 1000;
    p.limit = 0;
    p.w = bw * (unsigned)f;
    p.h = bh * (unsigned)f;
    if (f > 1) {
        unsigned w = 0, h = 0;
        int limit = 0;
        xbox_RenderScaleSizeAt(p.pct, &w, &h, &limit);
        if (w < p.w && h < p.h) {
            p.w = w;
            p.h = h;
            p.limit = limit ? limit : 3;
        }
    }
    return p;
}

/* The player's scale back, and Automatic resolution goes on (not on the windows with the stutter in them). */
static void big_end(void)
{
    const int back = ar_on() && s_ar_cur ? s_ar_cur : ar_top();

    if (!xbox_SetRenderScale(back))
        xbox_SetRenderScale(100);
    s_ar_skip = 2;
    s_ar_hot = s_ar_cool = 0;
    s_ar_check_from = 0;
    s_ar_quiet_until = GetTickCount64() + 2000;
    InterlockedExchange(&s_big_on, 0);
}

/* The rows to the writer thread; NULL, or why not. */
static const char *big_write(const BYTE *bgra, unsigned w, unsigned h, unsigned pitch)
{
    const char *why = NULL;
    BYTE *bgr = (BYTE *)malloc((size_t)w * h * 3);
    Shot *s;

    if (!bgr)
        return "out of memory";
    for (unsigned y = 0; y < h; y++) {
        const BYTE *in = bgra + (size_t)y * pitch;
        BYTE *out = bgr + (size_t)y * w * 3;
        for (unsigned x = 0; x < w; x++, in += 4, out += 3) {
            out[0] = in[0]; out[1] = in[1]; out[2] = in[2];
        }
    }
    s = new Shot();
    s->bgr = bgr;
    s->w = w;
    s->h = h;
    s->less = s_big.less;
    s->big = true;
    snprintf(s->tag, sizeof(s->tag), "_%.2gx", (double)w / (s_big.bw ? s_big.bw : 1));
    if (!shot_path(s)) {
        why = "no free file name in Photos";
    } else {
        InterlockedExchange(&s_big_writing, 1);
        HANDLE t = CreateThread(NULL, 0, write_shot, s, 0, NULL);
        if (t) {
            CloseHandle(t);
            return NULL;                /* the thread's now */
        }
        InterlockedExchange(&s_big_writing, 0);
        why = "no writer thread";
    }
    free(s->bgr);
    delete s;
    return why;
}

static bool big_ask(int f);

/* xbox_GrabFrame's answer, inside a present, before its overlay. */
static void big_got(void *user, const void *bgra, unsigned w, unsigned h, unsigned pitch, const char *why)
{
    (void)user;
    if (bgra) {
        why = big_write((const BYTE *)bgra, w, h, pitch);
        if (!why) {
            fprintf(stderr, "[PHOTO] %ux%u drawn in %lu ms\n", w, h, (unsigned long)(GetTickCount() - s_big.t0));
            big_end();
            return;
        }
    }
    fprintf(stderr, "[PHOTO] no photo at %dx: %s\n", s_big.factor, why ? why : "?");
    s_big.less = true;
    if (!s_big.retried) {
        const unsigned was = photo_size_at(s_big.factor, s_big.bw, s_big.bh).w;
        s_big.retried = true;
        for (int f = s_big.factor - 1; f >= 2; f--)
            if (photo_size_at(f, s_big.bw, s_big.bh).w < was && big_ask(f))
                return;
    }
    s_big.plain = true;
    big_end();
}

static bool big_ask(int f)
{
    const PhotoSize p = photo_size_at(f, s_big.bw, s_big.bh);

    s_big.factor = f;
    if (!xbox_GrabFrame(p.w, p.h, big_got, NULL))
        return false;
    if (!xbox_SetRenderScale(p.pct)) {
        xbox_GrabCancel();
        return false;
    }
    fprintf(stderr, "[PHOTO] drawing it at %ux%u (%dx, render scale %d %%)\n", p.w, p.h, f, p.pct);
    return true;
}

/* False: take the ordinary photo (s_big.less = because the memory is short). */
static bool big_start(int f, unsigned bw, unsigned bh)
{
    const int asked = f;

    s_big = BigShot();
    s_big.bw = bw;
    s_big.bh = bh;
    while (f >= 2 && !xbox_RenderScaleFits(photo_size_at(f, bw, bh).pct))
        f--;
    s_big.less = f < asked;
    if (s_big.less)
        fprintf(stderr, "[PHOTO] not enough video memory free for %dx: %dx\n", asked, f);
    if (f < 2 || photo_size_at(f, bw, bh).w <= bw + bw / 20)
        return false;
    s_big.t0 = GetTickCount();
    InterlockedExchange(&s_big_on, 1);
    if (big_ask(f))
        return true;
    big_end();
    return false;
}

/* "Taking the photo..." while one is drawn or written; under the lock, so that the writer's "Photo saved" stays. */
static void big_say_busy(void)
{
    EnterCriticalSection(&s_lock);
    if (s_big_on || s_big_writing)
        shot_message(N_("Taking the photo..."), "");
    LeaveCriticalSection(&s_lock);
}

/* Each present: a photo asked for, a big one watched over. */
static void photo_shot_tick(ID3D11Device *dev, ID3D11DeviceContext *ctx, ID3D11RenderTargetView *rtv,
                            unsigned w, unsigned h)
{
    const bool want = s_shot_want && InterlockedExchange(&s_shot_want, 0);
    const char *stop = NULL;
    int f;

    if (s_big_on) {
        if (!photo_active())            /* left, or the world went to another level */
            stop = "photo mode was left";
        else if (GetTickCount() - s_big.t0 > 30000u)
            stop = "it took too long";
        if (stop) {
            xbox_GrabCancel();
            big_end();
            shot_message(N_("The photo could not be taken (%s)"), stop);
            fprintf(stderr, "[PHOTO] no photo: %s\n", stop);
        }
    }
    if (s_big.plain) {
        s_big.plain = false;
        take_shot(dev, ctx, rtv, true);
        return;
    }
    big_say_busy();
    if (!want || s_big_on || s_big_writing)
        return;                         /* one at a time: a press meanwhile is told so */
    f = photo_factor();
    if (f > 1 && photo_active()) {
        if (!big_start(f, w, h))
            take_shot(dev, ctx, rtv, s_big.less);
        return;
    }
    take_shot(dev, ctx, rtv, false);
}

/* The panel's row: the sizes with what each gives here, and why one gives less. */
static void photo_size_row(float right, unsigned bw, unsigned bh)
{
    const int cur = photo_factor();
    PhotoSize p = photo_size_at(cur, bw, bh);
    char line[200];

    ImGui::TextUnformatted(T("Photo size"));
    ImGui::SetNextItemWidth(right);
    snprintf(line, sizeof(line), "%dx   %u x %u", cur, p.w, p.h);
    if (ImGui::BeginCombo("##photo_size", line)) {
        s_popup_open = true;
        for (int f = 1; f <= 4; f++) {
            const PhotoSize q = photo_size_at(f, bw, bh);
            snprintf(line, sizeof(line), "%dx   %u x %u", f, q.w, q.h);
            if (ImGui::Selectable(line, f == cur) && f != cur) {
                char v[4];
                snprintf(v, sizeof(v), "%d", f);
                save("photo_size", v);
            }
            if (f == cur)
                ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    } else {
        ImGui::SetItemTooltip("%s", T("Above 1x the frame is drawn again that much bigger, for the photo only: sharper, "
                                      "but it takes a moment and makes a big file"));
    }
    if (p.limit) {
        snprintf(line, sizeof(line),
                 p.limit == 1 ? T("%.1fx is the most here: the graphics card's largest texture size")
                 : p.limit == 2 ? T("%.1fx is the most here: the video memory")
                                : T("%.1fx is the most here"),
                 (double)p.w / (bw ? bw : 1));
        note(line);
    }
}

/* Console shots (shot, mark; to-dos 167, 168, --debug): the same picture as
 * a photo (the back buffer before any menu of ours), to the path the
 * console chose, no message on screen (it would be in the next shot). Each
 * has a number; the console asks for its outcome (DEV_SHOTS kept). The
 * request and the grab are on the executor, the outcome comes from the
 * writer thread (s_lock). */
#define DEV_SHOTS 16

struct DevShot {
    long seq;
    int state;                      /* 0 waits, 1 saved, -1 failed */
    char msg[200];
};

static DevShot s_dev_res[DEV_SHOTS];
static long s_dev_seq;              /* the last number handed out */
static volatile LONG s_dev_want;    /* one waits for the next present */
static long s_dev_want_seq;
static char s_dev_path[MAX_PATH];

static void dev_shot_result(long seq, int state, const char *msg)
{
    EnterCriticalSection(&s_lock);
    DevShot *d = &s_dev_res[seq % DEV_SHOTS];
    d->seq = seq;
    d->state = state;
    snprintf(d->msg, sizeof(d->msg), "%s", msg);
    LeaveCriticalSection(&s_lock);
}

extern "C" long overlay_dev_shot(const char *path, char *why, size_t why_size)
{
    if (s_dev_want) {
        snprintf(why, why_size, "a shot already waits for the picture");
        return 0;
    }
    if (!s_gpu_seen) {
        snprintf(why, why_size, "no picture yet");
        return 0;
    }
    s_dev_want_seq = ++s_dev_seq;
    snprintf(s_dev_path, sizeof(s_dev_path), "%s", path);
    dev_shot_result(s_dev_want_seq, 0, "");
    InterlockedExchange(&s_dev_want, 1);
    return s_dev_want_seq;
}

extern "C" int overlay_dev_shot_result(long seq, char *msg, size_t size)
{
    int state = 0;

    if (seq < 1 || seq > s_dev_seq)
        return 0;
    EnterCriticalSection(&s_lock);
    const DevShot *d = &s_dev_res[seq % DEV_SHOTS];
    if (d->seq == seq && d->state) {
        state = d->state;
        snprintf(msg, size, "%s", d->msg);
    }
    LeaveCriticalSection(&s_lock);
    return state;
}

static void take_dev_shot(ID3D11Device *dev, ID3D11DeviceContext *ctx,
                          ID3D11RenderTargetView *rtv)
{
    const char *why = NULL;
    const long seq = s_dev_want_seq;
    unsigned w = 0, h = 0;
    BYTE *bgr = grab_back_buffer(dev, ctx, rtv, &w, &h, &why);
    char msg[200];

    if (bgr) {
        Shot *s = new Shot();
        s->bgr = bgr;
        s->w = w;
        s->h = h;
        s->seq = seq;
        snprintf(s->name, sizeof(s->name), "%s", s_dev_path);
        if (MultiByteToWideChar(CP_ACP, 0, s_dev_path, -1, s->path, MAX_PATH) <= 0) {
            why = "the path is too long";
        } else {
            HANDLE t = CreateThread(NULL, 0, write_shot, s, 0, NULL);
            if (t) {
                CloseHandle(t);
                s = NULL;               /* the thread's now */
            } else {
                why = "no writer thread";
            }
        }
        if (s) {
            free(s->bgr);
            delete s;
        }
    }
    if (why) {
        snprintf(msg, sizeof(msg), "No shot (%s)", why);
        fprintf(stderr, "[SHOT] %s\n", msg);
        dev_shot_result(seq, -1, msg);
    }
}

/* ---- the photo panel ------------------------------------------------------- */

/* Start or Tab in photo mode: zoom, roll, speed, the HUD and Conker, depth
 * of field, and the keys. Every change shows at once (the camera holds
 * still while the panel is open); fly speed and blur strength go to
 * settings.ini when let go. */
/* The panel's picture toggles (to-do 32, SPEC 10.1): photo mode's own pop-in
 * fix, haze, vignette, screen drops and CRT. They go straight to the same
 * setters as F2's, never to F2's settings, which come back when photo mode
 * ends; "Save photo settings" keeps them (photo_picture, one line in
 * settings.ini; empty = photo mode starts from F2's). Executor thread. */
struct PhotoPicture {
    int detail;         /* character & foliage detail: low, original, extended */
    bool grass, chars, fur, particles, haze, vignette, drops;
    float density, crt_strength;
    int crt;                        /* xbox_SetCrt's order: off, scanlines, crt */
    int look;                       /* to-do 516: xbox_SetLook's order; no F2 row, off outside photo mode */
    float look_strength, grain, fringe;
    int cut_blur;                   /* photo_cut_blur: -1 as F2 says */
};
static PhotoPicture s_pp;
static bool s_pp_on;                /* photo mode's are in force */
static bool s_pp_f2_open;

static bool on_setting(const char *key)
{
    return strcmp(settings_get(key), "0") != 0;
}

static int crt_setting(void)
{
    const char *v = settings_get("crt");
    return !_stricmp(v, "scanlines") ? 1 : !_stricmp(v, "crt") ? 2 : !_stricmp(v, "n64") ? 3 : 0;
}

static void pp_from_settings(PhotoPicture *p)
{
    {
        const char *v = settings_get("character_foliage_detail");
        p->detail = !_stricmp(v, "low") ? 0 : !_stricmp(v, "original") ? 1 : 2;
    }
    p->grass = on_setting("popin_grass");
    p->chars = on_setting("popin_characters");
    p->fur = on_setting("popin_fur");
    p->particles = on_setting("popin_particles");
    p->density = slide_value(slide_for("particle_density"));
    p->haze = on_setting("screen_haze");
    p->vignette = on_setting("vignette");
    p->drops = on_setting("screen_drops");
    p->crt = crt_setting();
    p->crt_strength = slide_value(slide_for("crt_strength"));
    p->look = 0;
    p->look_strength = 100.0f;
    p->grain = slide_value(slide_for("film_grain"));
    p->fringe = slide_value(slide_for("colour_fringing"));
    p->cut_blur = -1;
}

static float pp_field(const char *line, const char *name, float def)
{
    char key[24];
    const char *at;

    snprintf(key, sizeof(key), "%s=", name);
    at = strstr(line, key);
    return at ? (float)atof(at + strlen(key)) : def;
}

/* Over F2's values, so a line from an older version still works. */
static void pp_from_saved(PhotoPicture *p, const char *line)
{
    /* Before 0.3.4 a Pop-in Fix checkbox: popin=0 / 1 (to-do 219). */
    if (strstr(line, "detail="))
        p->detail = (int)pp_field(line, "detail", (float)p->detail);
    else if (strstr(line, "popin="))
        p->detail = pp_field(line, "popin", 1.0f) != 0.0f ? 2 : 1;
    if (p->detail < 0 || p->detail > 2)
        p->detail = 2;
    p->grass = pp_field(line, "grass", p->grass) != 0.0f;
    p->chars = pp_field(line, "chars", p->chars) != 0.0f;
    p->fur = pp_field(line, "fur", p->fur) != 0.0f;
    p->particles = pp_field(line, "particles", p->particles) != 0.0f;
    p->density = pp_field(line, "density", p->density);
    p->haze = pp_field(line, "haze", p->haze) != 0.0f;
    p->vignette = pp_field(line, "vignette", p->vignette) != 0.0f;
    p->drops = pp_field(line, "drops", p->drops) != 0.0f;
    p->crt = (int)pp_field(line, "crt", (float)p->crt);
    p->crt_strength = pp_field(line, "strength", p->crt_strength);
    /* Not "look_strength": pp_field finds a name anywhere in the line, and that one ends in the CRT's. */
    p->look = (int)pp_field(line, "look", (float)p->look);
    if (p->look < 0 || p->look > 6)
        p->look = 0;
    p->look_strength = pp_field(line, "lookamt", p->look_strength);
    p->grain = pp_field(line, "grain", p->grain);
    p->fringe = pp_field(line, "fringe", p->fringe);
    p->cut_blur = (int)pp_field(line, "blur", (float)p->cut_blur);
}

static void pp_save(const PhotoPicture *p)
{
    char line[250];                 /* a setting holds MAX_PATH */

    snprintf(line, sizeof(line), "detail=%d grass=%d chars=%d fur=%d particles=%d "
             "density=%.0f haze=%d vignette=%d drops=%d crt=%d strength=%.0f blur=%d "
             "look=%d lookamt=%.0f grain=%.0f fringe=%.0f",
             p->detail, p->grass, p->chars, p->fur, p->particles, p->density,
             p->haze, p->vignette, p->drops, p->crt, p->crt_strength, p->cut_blur,
             p->look, p->look_strength, p->grain, p->fringe);
    save("photo_picture", line);
}

/* As F2 does it: a setting the environment overrides stays with that. */
static void pp_apply(const PhotoPicture *p)
{
    if (!settings_env_override("character_foliage_detail"))
        conker_SetDetailDistance(p->detail);
    if (!settings_env_override("popin_grass"))
        conker_SetPopinPart(0, p->grass);
    if (!settings_env_override("popin_characters"))
        conker_SetPopinPart(1, p->chars);
    if (!settings_env_override("popin_fur"))
        conker_SetPopinPart(2, p->fur);
    if (!settings_env_override("popin_particles"))
        conker_SetPopinPart(3, p->particles);
    if (!settings_env_override("particle_density"))
        conker_SetParticleDensity(p->density);
    if (!settings_env_override("screen_haze"))
        conker_SetScreenHaze(p->haze);
    if (!settings_env_override("vignette"))
        conker_SetVignette(p->vignette);
    if (!settings_env_override("screen_drops"))
        conker_SetScreenDrops(p->drops);
    xbox_SetCrt(settings_env_override("crt") ? -1 : p->crt,
                settings_env_override("crt_strength") ? -1.0f : p->crt_strength);
    xbox_SetLook(p->look, p->look_strength);
    if (!settings_env_override("film_grain"))
        xbox_SetGrain(p->grain);
    if (!settings_env_override("colour_fringing"))
        xbox_SetFringe(p->fringe);
}

/* Each present: photo mode's picture in when it starts, F2's back when it
 * ends; F2 changed meanwhile (that menu applies at once): photo mode's again
 * when it closes; B changed the blur: kept when saving. */
static void follow_photo_picture(void)
{
    bool active = photo_active() != 0;
    bool f2 = s_open && s_menu == MENU_SETTINGS;
    static unsigned grain_frame;

    /* The film grain moves with the world and stands still with it (to-do 516). */
    if (!photo_frozen() || photo_world_running())
        xbox_SetGrainFrame(++grain_frame);
    if (active != s_pp_on) {
        PhotoPicture p;
        s_pp_on = active;
        pp_from_settings(&p);
        if (active) {
            const char *line = settings_get("photo_picture");
            if (line[0]) {
                pp_from_saved(&p, line);
                photo_set_cut_blur(p.cut_blur);
                fprintf(stderr, "[PHOTO] saved picture settings: %s\n", line);
            }
            s_pp = p;
        }
        pp_apply(&p);
    } else if (active) {
        if (s_pp_f2_open && !f2)
            pp_apply(&s_pp);
        if (s_pp.cut_blur != photo_cut_blur()) {
            s_pp.cut_blur = photo_cut_blur();
            if (settings_get("photo_picture")[0])
                pp_save(&s_pp);
        }
    }
    s_pp_f2_open = f2;
}

/* The panel's section. */
static void build_photo_picture(float right, float gap)
{
    static const char *const crt_names[] = { N_("Off"), N_("Scanlines"), N_("CRT"), "N64" };
    static const char *const detail_names[] = { N_("Low"), N_("Original"), N_("Extended") };
    const char *crt_shown[4], *detail_shown[3];
    for (int i = 0; i < 3; i++) {
        crt_shown[i] = T(crt_names[i]);
        detail_shown[i] = T(detail_names[i]);
    }
    crt_shown[3] = crt_names[3];        /* to-do 505 */
    bool keep = settings_get("photo_picture")[0] != 0;
    bool changed = false, moved = false, done = false;

    (void)gap;
    ImGui::SeparatorText(T("Picture"));
    note(N_("Only in photo mode: your own settings stay as they are."));
    ImGui::TextUnformatted(T("Character & foliage detail"));
    ImGui::SetNextItemWidth(right);
    changed |= ImGui::Combo("##pp_detail", &s_pp.detail, detail_shown, 3);
    if (s_pp.detail == 2) {
        ImGui::Indent();
        changed |= checkbox_wrap(TL("Grass & flowers"), &s_pp.grass);
        changed |= checkbox_wrap(TL("Characters"), &s_pp.chars);
        changed |= checkbox_wrap(TL("Fur"), &s_pp.fur);
        changed |= checkbox_wrap(TL("Ambient Particles (experimental)"), &s_pp.particles);
        if (s_pp.particles) {
            ImGui::TextUnformatted(T("Particle density"));
            ImGui::SetNextItemWidth(right);
            moved |= ImGui::SliderFloat("##pp_density", &s_pp.density, 0.0f, 100.0f,
                                        "%.0f %%", ImGuiSliderFlags_AlwaysClamp);
            done |= ImGui::IsItemDeactivatedAfterEdit();
        }
        ImGui::Unindent();
    }
    changed |= checkbox_wrap(TL("Haze"), &s_pp.haze);
    changed |= checkbox_wrap(TL("Vignette"), &s_pp.vignette);
    changed |= checkbox_wrap(TL("Screen drops"), &s_pp.drops);
    ImGui::TextUnformatted(T("CRT / scanlines"));
    ImGui::SetNextItemWidth(right);
    changed |= ImGui::Combo("##pp_crt", &s_pp.crt, crt_shown, 4);
    if (s_pp.crt) {
        ImGui::TextUnformatted(T("CRT strength"));
        ImGui::SetNextItemWidth(right);
        moved |= ImGui::SliderFloat("##pp_crt_strength", &s_pp.crt_strength, 0.0f,
                                    100.0f, "%.0f %%", ImGuiSliderFlags_AlwaysClamp);
        done |= ImGui::IsItemDeactivatedAfterEdit();
    }
    /* To-do 516; the looks are the user's pick of 2026-12-25 (all six), photo mode only. */
    {
        static const char *const look_names[7] = { N_("Off"), N_("Black & White"), N_("Sepia"), N_("Warm"),
                                                   N_("Cool"), N_("Faded"), N_("High Contrast") };
        const char *look_shown[7];
        for (int i = 0; i < 7; i++)
            look_shown[i] = T(look_names[i]);
        ImGui::TextUnformatted(T("Colour look"));
        ImGui::SetNextItemWidth(right);
        changed |= ImGui::Combo("##pp_look", &s_pp.look, look_shown, 7);
        if (s_pp.look) {
            ImGui::TextUnformatted(T("Look strength"));
            ImGui::SetNextItemWidth(right);
            moved |= ImGui::SliderFloat("##pp_look_strength", &s_pp.look_strength, 0.0f,
                                        100.0f, "%.0f %%", ImGuiSliderFlags_AlwaysClamp);
            done |= ImGui::IsItemDeactivatedAfterEdit();
        }
        ImGui::TextUnformatted(T("Film grain"));
        ImGui::SetNextItemWidth(right);
        moved |= ImGui::SliderFloat("##pp_grain", &s_pp.grain, 0.0f, 100.0f,
                                    "%.0f %%", ImGuiSliderFlags_AlwaysClamp);
        done |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::TextUnformatted(T("Colour fringing"));
        ImGui::SetNextItemWidth(right);
        moved |= ImGui::SliderFloat("##pp_fringe", &s_pp.fringe, 0.0f, 100.0f,
                                    "%.0f %%", ImGuiSliderFlags_AlwaysClamp);
        done |= ImGui::IsItemDeactivatedAfterEdit();
    }
    if (changed || moved)
        pp_apply(&s_pp);
    if (checkbox_wrap(TL("Save photo settings"), &keep)) {
        if (keep)
            pp_save(&s_pp);
        else
            save("photo_picture", "");
    } else if (keep && (changed || done)) {
        pp_save(&s_pp);
    }
    ImGui::SetItemTooltip("%s", T("Photo mode starts with these from now on, also after "
                                  "a restart. Off: it starts from your settings."));
}

/* A row of photo mode's Outfit section: the label, a list of what is unlocked. The entry picked now, -1 none. */
static int photo_outfit_row(const char *id, const char *label, const char *const *names, int n, int at,
                            const char *other, bool off, const char *tip)
{
    int got = -1;

    ImGui::TextUnformatted(T(label));
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::BeginDisabled(off);
    if (ImGui::BeginCombo(id, at >= 0 ? T(names[at]) : T(other))) {
        s_popup_open = true;
        for (int i = 0; i < n; i++) {
            if (ImGui::Selectable(TL(names[i]), i == at) && i != at)
                got = i;
            if (i == at)
                ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    } else if (tip && ImGui::BeginItemTooltip()) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 32.0f);
        ImGui::TextUnformatted(T(tip));
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
    ImGui::EndDisabled();
    return got;
}

/* Outfits from photo mode (to-do 517; the user 2026-12-25: he keeps the outfit after it): the Outfits page's picks
 * and rules (docs/outfits.md) on the frozen Conker, the same ones for the whole PC. The Vault suit is another
 * character, not a look: not offered here. An accessory's own frame step: outfit_acc.c. */
static void build_photo_outfit(void)
{
    static const char *const step = N_("The world moves on by one frame when an accessory goes on or off.");
    static const int toggles[2] = { ACC_CIGAR, ACC_GASMASK };
    int pick[OUTFIT_COUNT + 2], hats[ACC_COUNT + 1], n, i, at, got, loading = 0;
    const char *names[OUTFIT_COUNT + 2], *hat_names[ACC_COUNT + 1];
    const int cur = outfit_get();

    ImGui::SeparatorText(T("Outfit"));
    if (cur == OUTFIT_SUIT) {
        note(N_("He wears the Vault suit. The Outfits menu changes it."));
        return;
    }
    if (!outfit_menu_ok() || !outfit_story_conker()) {
        note(N_("Only with Conker in the story."));
        return;
    }
    n = outfit_pick_list(pick, 0);
    for (i = 0, at = -1; i < n; i++) {
        names[i] = outfit_title(pick[i]);
        if (pick[i] == cur)
            at = i;
    }
    got = photo_outfit_row("##photo_outfit", N_("Outfit"), names, n, at, outfit_title(OUTFIT_CUSTOM), false, NULL);
    if (got >= 0)
        outfit_pick(pick[got]);
    for (int p = 0; p < OUTFIT_PART_COUNT; p++) {
        char id[32];
        const int v = outfit_get_part(p);
        for (i = 0, at = 0; i < n; i++)
            if (pick[i] == v)
                at = i;
        snprintf(id, sizeof id, "##photo_part%d", p);
        got = photo_outfit_row(id, outfit_part_title(p), names, n, at, "", false, NULL);
        if (got >= 0)
            outfit_pick_part(p, pick[got]);
        loading |= v != OUTFIT_GAME && outfit_drawn_part(p) != v;
    }
    if (loading)
        note(N_("Loading..."));
    n = outfit_acc_hat_list(hats);
    if (n > 1) {
        for (i = 0, at = 0; i < n; i++) {
            hat_names[i] = outfit_acc_title(hats[i]);
            if (hats[i] == outfit_acc_hat())
                at = i;
        }
        got = photo_outfit_row("##photo_hat", N_("Hats"), hat_names, n, at, "", !outfit_acc_hats_fit(), step);
        if (got >= 0)
            outfit_acc_set_hat(hats[got]);
    }
    if (outfit_acc_unlocked(ACC_SUNGLASSES)) {
        static const char *const g[3] = { "Off", "1", "2" };
        got = photo_outfit_row("##photo_glasses", outfit_acc_title(ACC_SUNGLASSES), g, 3, outfit_acc_glasses(), "", false,
                               step);
        if (got >= 0)
            outfit_acc_set_glasses(got);
    }
    for (i = 0; i < 2; i++) {
        bool on;
        if (!outfit_acc_unlocked(toggles[i]))
            continue;
        on = outfit_acc_on(toggles[i]) != 0;
        if (checkbox_wrap(TL(outfit_acc_title(toggles[i])), &on))
            outfit_acc_set(toggles[i], on);
        if (ImGui::BeginItemTooltip()) {
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 32.0f);
            ImGui::TextUnformatted(T(step));
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
    }
}

/* Poses in photo mode (to-do 515; the user 2026-12-25: a short list with proper names): Conker held in a moment of one of
 * his animations, his own pose again on leaving. Only the poses whose clip is here. The game thread does it (photo_pose.c). */
static void build_photo_pose(float right)
{
    static int sel = -1, asked;         /* the list's pose, the ImGui frame it was asked for in */
    static float at = 50.0f;
    const char *names[33];
    char said[200];
    int idx[33], n = 0, now = 0, got;

    if (!outfit_menu_ok() || !outfit_story_conker())
        return;                         /* the Outfit section above says so */
    if (!photo_pose_status(said, sizeof said) && ImGui::GetFrameCount() - asked > 30)
        sel = -1;                       /* photo mode was left, or it was refused */
    names[n] = N_("His own");
    idx[n++] = -1;
    for (int i = 0; photo_pose_at(i) && n < 33; i++) {
        if (!photo_pose_here(i))
            continue;
        if (i == sel)
            now = n;
        names[n] = photo_pose_at(i)->name;
        idx[n++] = i;
    }
    ImGui::SeparatorText(T("Pose"));
    got = photo_outfit_row("##photo_pose", N_("Pose"), names, n, now, "", false,
                           N_("What he held is put away while he poses. His own pose comes back when you leave photo mode."));
    if (got >= 0) {
        sel = idx[got];
        if (sel >= 0)
            at = photo_pose_at(sel)->at;
        photo_pose_ask(sel >= 0 ? photo_pose_at(sel)->clip : NULL, at);
        asked = ImGui::GetFrameCount();
    }
    ImGui::BeginDisabled(sel < 0);
    ImGui::TextUnformatted(T("Moment"));
    const bool playing = sel >= 0 && photo_pose_playing() != 0;
    if (playing)
        at = photo_pose_moment();
    /* play / pause beside the slider (the user 2026-12-26): the animation runs, also while the world is held */
    const float side = ImGui::GetFrameHeight(), k = side * 0.24f;
    const ImVec2 at0 = ImGui::GetCursorScreenPos(), mid(at0.x + side * 0.5f, at0.y + side * 0.5f);
    if (ImGui::Button("##photo_pose_play", ImVec2(side, side)))
        photo_pose_play(!playing);
    ImGui::SetItemTooltip("%s", playing ? T("Hold the animation at this moment") : T("Play the animation, also while the world is held"));
    const ImU32 ink = ImGui::GetColorU32(ImGuiCol_Text);
    if (playing) {
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(mid.x - k, mid.y - k), ImVec2(mid.x - k * 0.3f, mid.y + k), ink);
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(mid.x + k * 0.3f, mid.y - k), ImVec2(mid.x + k, mid.y + k), ink);
    } else
        ImGui::GetWindowDrawList()->AddTriangleFilled(ImVec2(mid.x - k * 0.75f, mid.y - k), ImVec2(mid.x + k, mid.y),
                                                      ImVec2(mid.x - k * 0.75f, mid.y + k), ink);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(right);     /* (up to `right` from the panel's edge) */
    if (ImGui::SliderFloat("##photo_moment", &at, 0.0f, 100.0f, "%.0f %%", ImGuiSliderFlags_AlwaysClamp) && sel >= 0) {
        photo_pose_ask(photo_pose_at(sel)->clip, at);
        asked = ImGui::GetFrameCount();
    }
    ImGui::EndDisabled();
}

/* The console's `photo` command (--debug; to-do 516): photo mode's panel by script, so that a test needs no clicks on it.
 * argv[1] on: what to set. 1 = done (out says what), 0 = refused (out says why). Executor thread, as the panel. */
extern "C" int overlay_photo_cmd(int argc, char **argv, char *out, size_t size)
{
    PhotoOptions *o = photo_options();
    const char *what = argc >= 2 ? argv[1] : "";
    const float v = argc >= 3 ? (float)atof(argv[2]) : -1.0f;
    const float v2 = argc >= 4 ? (float)atof(argv[3]) : -1.0f;

    if (!strcmp(what, "on") || !strcmp(what, "off")) {
        const bool on = what[1] == 'n';
        if (on != (photo_active() != 0))
            photo_request_toggle();
        snprintf(out, size, "Photo mode %s from the next frame", on ? "on" : "off");
        return 1;
    }
    if (!photo_active() || !s_pp_on) {
        snprintf(out, size, "photo %s needs photo mode (photo on)", what);
        return 0;
    }
    if (!strcmp(what, "take")) {
        overlay_photo_shot();
        snprintf(out, size, "Photo asked for ([PHOTO] saved ... in the log)");
        return 1;
    }
    if (!strcmp(what, "size") && v >= 1.0f && v <= 4.0f) {
        char f[4];
        snprintf(f, sizeof(f), "%d", (int)v);
        save("photo_size", f);
        const PhotoSize p = photo_size_at((int)v, (unsigned)s_bb_w, (unsigned)s_bb_h);
        snprintf(out, size, "Photo size %sx: %ux%u%s", f, p.w, p.h,
                 p.limit == 1 ? " (the largest texture size)" : p.limit == 2 ? " (the video memory)"
                 : p.limit ? " (the most)" : "");
        return 1;
    }
    if (!strcmp(what, "look") && v >= 0.0f && v <= 6.0f) {
        s_pp.look = (int)v;
        if (v2 >= 0.0f && v2 <= 100.0f)
            s_pp.look_strength = v2;
        pp_apply(&s_pp);
        snprintf(out, size, "Colour look %d at %.0f %%", s_pp.look, s_pp.look_strength);
        return 1;
    }
    if ((!strcmp(what, "grain") || !strcmp(what, "fringe")) && v >= 0.0f && v <= 100.0f) {
        (what[0] == 'g' ? s_pp.grain : s_pp.fringe) = v;
        pp_apply(&s_pp);
        snprintf(out, size, "%s %.0f %%", what[0] == 'g' ? "Film grain" : "Colour fringing", v);
        return 1;
    }
    if (!strcmp(what, "tilt")) {
        if (argc >= 3 && !strcmp(argv[2], "off")) {
            o->tilt = 0;
            snprintf(out, size, "Tilt-shift off");
            return 1;
        }
        if (v >= 0.0f && v <= 100.0f)
            o->tilt_at = v;
        if (v2 >= 0.0f && v2 <= 100.0f)
            o->tilt_band = v2;
        o->dof = 0;
        o->tilt = 1;
        snprintf(out, size, "Tilt-shift: sharp at %.0f %% of the height, %.0f %% tall, blur %.0f %%", o->tilt_at,
                 o->tilt_band, o->blur);
        return 1;
    }
    snprintf(out, size, "photo wants on, off, take, size <1-4>, look <0-6> [strength], grain <0-100>, fringe <0-100> or "
             "tilt off | [place 0-100] [width 0-100]");
    return 0;
}

static void build_photo(unsigned w, unsigned h, bool *close)
{
    PhotoOptions *o = photo_options();
    float gap = ImGui::GetStyle().ItemInnerSpacing.x;
    float right = -(ImGui::GetFrameHeight() + gap);
    char msg[320], v[32];
    bool b;

    (void)close;
    place_window(MENU_PHOTO, "photo_window", w, h, 22.0f, 0.0f);
    ImGui::Begin(TL("Photo mode"), NULL,
                 ImGuiWindowFlags_NoCollapse
                 | ImGuiWindowFlags_NoSavedSettings);
    if (ImGui::Button(TL("Take a photo")))
        overlay_photo_shot();
    photo_size_row(right, w, h);        /* to-do 514 */
    /* Where photos go (user 2026-10-29): another folder, or Explorer on it. */
    take_picked_folder();
    ImGui::BeginDisabled(s_picking != 0);
    if (ImGui::Button(TL("Change Photo Directory")))
        start_folder_job(true);
    ImGui::EndDisabled();
    {
        const char *open = TL("Open Photo Directory");
        float bw = ImGui::CalcTextSize(open, NULL, true).x
                 + ImGui::GetStyle().FramePadding.x * 2.0f;
        if (ImGui::GetContentRegionAvail().x
            >= ImGui::GetItemRectSize().x + gap * 2.0f + bw)
            ImGui::SameLine(0.0f, gap);
        if (ImGui::Button(open))
            start_folder_job(false);
    }
    if (settings_get("photo_folder")[0]) {
        ImGui::SameLine(0.0f, gap);
        if (reset_icon("##reset_folder",
                       N_("Back to the default (Photos in the save folder)")))
            save("photo_folder", "");
    }
    {
        wchar_t dir[MAX_PATH];
        char shown[MAX_PATH], line[MAX_PATH + 160];
        photo_dir(dir, MAX_PATH);
        if (WideCharToMultiByte(CP_UTF8, 0, dir, -1, shown, sizeof(shown),
                                NULL, NULL) > 0) {
            snprintf(line, sizeof(line), T("Photos go to %s"), shown);
            note(line);
        }
    }
    /* Under the buttons, so they stay put when it comes and goes. */
    if (shot_message_now(msg, sizeof(msg)))
        note(msg);

    ImGui::SeparatorText(T("Camera"));
    ImGui::TextUnformatted(T("Zoom (field of view)"));
    ImGui::SetNextItemWidth(right);
    ImGui::SliderFloat("##fov", &o->fov, 5.0f, 100.0f, T("%.0f degrees"),
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SameLine(0.0f, gap);
    snprintf(msg, sizeof(msg), T("Back to the game's (%.0f degrees)"),
             o->fov_game);
    if (reset_icon("##reset_fov", msg))
        o->fov = o->fov_game;
    ImGui::TextUnformatted(T("Roll"));
    ImGui::SetNextItemWidth(right);
    ImGui::SliderAngle("##roll", &o->roll, -180.0f, 180.0f, T("%.0f degrees"),
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SameLine(0.0f, gap);
    if (reset_icon("##reset_roll", N_("Level (0 degrees)")))
        o->roll = 0.0f;
    ImGui::TextUnformatted(T("Fly speed"));
    ImGui::SetNextItemWidth(right);
    ImGui::SliderFloat("##speed", &o->speed, 25.0f, 400.0f, "%.0f %%",
                       ImGuiSliderFlags_AlwaysClamp);
    if (ImGui::IsItemDeactivatedAfterEdit()) {
        snprintf(v, sizeof(v), "%.0f", o->speed);
        save("photo_speed", v);
    }
    ImGui::SameLine(0.0f, gap);
    if (reset_icon("##reset_speed", N_("Back to the default (100 %)"))) {
        o->speed = 100.0f;
        save("photo_speed", "100");
    }
    if (ImGui::Button(TL("Camera back to the start")))
        photo_ask_reset();

    ImGui::SeparatorText(T("Show"));
    b = o->hud != 0;
    if (checkbox_wrap(TL("HUD and speech bubbles"), &b))
        o->hud = b;
    b = o->hide_conker != 0;
    if (checkbox_wrap(TL("Hide Conker"), &b))
        o->hide_conker = b;

    /* Off / the F2 choice ("updated" if that is off), photo mode only. */
    b = photo_cut_blur() >= 0 ? photo_cut_blur() != 0 : conker_CutsceneBlurOn();
    if (checkbox_wrap(TL("Cutscene blur (the game's own)"), &b))
        photo_toggle_cut_blur();

    build_photo_outfit();
    build_photo_pose(right);

    ImGui::SeparatorText(T("Depth of field"));
    b = o->dof != 0;
    if (checkbox_wrap(TL("Depth of field (blur away from the focus)"), &b))
        if ((o->dof = b) != 0)
            o->tilt = 0;
    /* To-do 516: a level band sharp, the rest blurred, as a model railway's photo. The same pass as the depth of field, so
     * one or the other. */
    b = o->tilt != 0;
    if (checkbox_wrap(TL("Tilt-shift (looks like a small model)"), &b))
        if ((o->tilt = b) != 0)
            o->dof = 0;
    if (o->tilt) {
        ImGui::Indent();
        ImGui::TextUnformatted(T("Sharp band (0 % = top)"));
        ImGui::SetNextItemWidth(right);
        ImGui::SliderFloat("##tilt_at", &o->tilt_at, 0.0f, 100.0f, "%.0f %%",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::TextUnformatted(T("Band width"));
        ImGui::SetNextItemWidth(right);
        ImGui::SliderFloat("##tilt_band", &o->tilt_band, 0.0f, 100.0f, "%.0f %%",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::Unindent();
    }
    ImGui::BeginDisabled(!o->dof);
    ImGui::TextUnformatted(T("Focus distance"));
    ImGui::SetNextItemWidth(right);
    ImGui::SliderFloat("##focus", &o->focus, 10.0f, 20000.0f, "%.0f",
                       ImGuiSliderFlags_AlwaysClamp
                       | ImGuiSliderFlags_Logarithmic);
    if (ImGui::Button(TL("Focus on Conker")))
        photo_ask_focus_conker();
    note(N_("Game units: Conker is about 60 tall."));
    ImGui::EndDisabled();
    ImGui::BeginDisabled(!o->dof && !o->tilt);      /* the strength is both's */
    ImGui::TextUnformatted(T("Blur strength"));
    ImGui::SetNextItemWidth(right);
    ImGui::SliderFloat("##blur", &o->blur, 0.0f, 100.0f, "%.0f %%",
                       ImGuiSliderFlags_AlwaysClamp);
    if (ImGui::IsItemDeactivatedAfterEdit()) {
        snprintf(v, sizeof(v), "%.0f", o->blur);
        save("photo_blur", v);
    }
    ImGui::SameLine(0.0f, gap);
    if (reset_icon("##reset_blur", N_("Back to the default (50 %)"))) {
        o->blur = 50.0f;
        save("photo_blur", "50");
    }
    ImGui::EndDisabled();

    build_photo_picture(right, gap);

    if (ImGui::CollapsingHeader(TL("Keys"))) {
        if (ImGui::BeginTable("##photo_keys", 2,
                              ImGuiTableFlags_RowBg
                              | ImGuiTableFlags_SizingStretchProp)) {
            for (int i = PHOTO_FORWARD; i < PHOTO_ROWS; i++) {
                const ControlAction *a = controls_action(CONTROLS_PHOTO, i);
                ControlKeys ks = controls_keys(CONTROLS_PHOTO, i);
                const char *k = ks ? controls_keys_label(ks) : "";
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextWrapped("%s", T(a->label));
                ImGui::TableNextColumn();
                ImGui::TextWrapped("%s%s%s", k[0] ? k : "", k[0] ? " / " : "",
                                   T(controls_button(CONTROLS_PHOTO, i)));
            }
            ImGui::EndTable();
        }
        note(N_("F3 > Photo mode changes the keys."));
    }
    note(N_("{Start}, Tab, {B} or Esc closes the panel."));
    remember_window("photo_window", w, h);
    ImGui::End();
}

/* ---- Report Bug (to-do 12) ------------------------------------------------- */

/* F10 or F2's "Report Bug..." (SPEC 9.2 "Report Bug"). report_begin freezes
 * the game as the pause key does where photo mode can (unless it is frozen
 * already) and report_end lets it go; the picture of the moment was grabbed
 * just before (report_grab, at the top of the hook: no menu on it). The
 * window takes a description and whether the saves go in; Create Report
 * hands them to a thread of its own (report_job: the PNG, bug_report_write,
 * bug_report_issue) so the picture keeps drawing, and the window cannot
 * close meanwhile. Then the zip's name, Open Folder (Explorer with it
 * selected), Open GitHub Issue (the prefilled new-issue page, its text put
 * on the clipboard first) and Close, each shell call on a thread of its
 * own too. Executor thread, except the jobs; their results come through
 * s_lock. */
enum { REPORT_EDIT, REPORT_WORKING, REPORT_DONE, REPORT_FAILED };
static volatile LONG s_report_stage;
static LONG s_report_shown = -1;  /* the stage the window last drew */
static bool s_report_up;          /* report_begin ran, report_end not yet */
static bool s_report_paused;      /* report_begin froze the game */
static bool s_report_saves = true;
static char s_report_desc[4096];  /* UTF-8; kept after Cancel, emptied once
                                   * a report was made */
/* The picture (BGR rows), read by the job while s_report_busy: freed only
 * when no job runs (the window cannot close then). */
static BYTE *s_report_px;
static unsigned s_report_w, s_report_h;
/* The job's results (s_lock): the zip's full path or why it failed; the
 * issue page and its text (malloc'd, NULL when they could not be made). */
static char s_report_zip[MAX_PATH * 2];
static char *s_report_url, *s_report_text;
static char s_report_note[200];   /* what the last button did */

static void report_grab(ID3D11Device *dev, ID3D11DeviceContext *ctx,
                        ID3D11RenderTargetView *rtv)
{
    const char *why = NULL;

    if (s_report_busy)
        return;                     /* never: the window is up meanwhile */
    free(s_report_px);
    s_report_px = grab_back_buffer(dev, ctx, rtv, &s_report_w, &s_report_h,
                                   &why);
    if (!s_report_px)
        fprintf(stderr, "[REPORT] no picture: %s\n", why ? why : "?");
}

static void report_begin(void)
{
    s_report_up = true;
    s_report_shown = -1;
    s_report_unfocus = false;
    if (s_report_stage == REPORT_DONE)
        s_report_desc[0] = '\0';
    if (!s_report_busy)
        InterlockedExchange(&s_report_stage, REPORT_EDIT);
    s_report_saves = true;
    s_report_note[0] = '\0';
    /* Frozen as under P (to-do 117), where photo mode can freeze; refused
     * elsewhere, and the game runs on under the window as under F2. */
    if (!photo_frozen() && !s_want_pause) {
        want_pause(true);
        s_report_paused = true;
    }
    fprintf(stderr, "[REPORT] window open (%s; picture %ux%u%s)\n",
            s_report_from == REPORT_FROM_KEY ? "its key"
            : s_report_from == REPORT_FROM_PAD_MENU ? "the Recomp Menu"
            : "F2's button",
            s_report_px ? s_report_w : 0, s_report_px ? s_report_h : 0,
            s_report_px ? "" : ", none");
}

static void report_end(void)
{
    if (!s_report_up)
        return;
    s_report_up = false;
    if (!s_report_busy) {
        free(s_report_px);
        s_report_px = NULL;
    }
    if (s_report_paused) {
        s_report_paused = false;
        if (s_want_pause)
            want_pause(false);
    }
    fprintf(stderr, "[REPORT] window closed\n");
}

/* report.txt's game state lines. */
static void report_extra(char *out, size_t n)
{
    const char *audio = !decensor_available(0) ? "no patch"
        : strcmp(settings_get("uncensored_audio"), "0") ? "on" : "off";
    const char *text = !decensor_available(1) ? "no patch"
        : strcmp(settings_get("uncensored_text"), "0") ? "on" : "off";
    snprintf(out, n, "Uncensored audio: %s\r\nUncensored text: %s\r\n"
             "Debug mode: %s\r\n", audio, text,
             settings_debug() ? "on (--debug)" : "off");
}

struct ReportJob {
    const BYTE *px;               /* s_report_px, or NULL */
    unsigned w, h;
    char save[MAX_PATH * 2];
    char *desc;
    int saves;
    char extra[256];
    const char *origin;           /* report.txt's "Made: ..., <origin>" */
};

static DWORD WINAPI report_job(void *arg)
{
    ReportJob *j = (ReportJob *)arg;
    HRESULT com = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    char shot[MAX_PATH * 2] = "", full[MAX_PATH * 2], zip[MAX_PATH * 2];
    char *url = NULL, *text = NULL;
    BugReport r;
    int rc;

    /* The picture as a PNG beside the reports; zipped, then deleted. */
    if (j->px) {
        wchar_t wpath[MAX_PATH * 2];
        HRESULT hr = E_FAIL;
        if (!GetFullPathNameA(j->save, sizeof(full), full, NULL))
            snprintf(full, sizeof(full), "%s", j->save);
        snprintf(shot, sizeof(shot), "%s\\reports", full);
        SHCreateDirectoryExA(NULL, shot, NULL);
        snprintf(shot, sizeof(shot), "%s\\reports\\screenshot_%lu.png", full,
                 (unsigned long)GetCurrentProcessId());
        if (MultiByteToWideChar(CP_ACP, 0, shot, -1, wpath, MAX_PATH * 2) > 0)
            hr = write_png(wpath, j->px, j->w, j->h);
        if (FAILED(hr)) {
            fprintf(stderr, "[REPORT] the picture could not be written: "
                    "0x%08lX\n", (unsigned long)hr);
            shot[0] = '\0';
        }
    }
    memset(&r, 0, sizeof(r));
    r.save_dir = j->save;
    r.description = j->desc;
    r.shot_png = shot[0] ? shot : NULL;
    r.include_saves = j->saves;
    r.origin = j->origin;
    r.extra = j->extra;
    rc = bug_report_write(&r, zip, sizeof(zip));
    if (shot[0])
        DeleteFileA(shot);
    if (rc == 0 && bug_report_issue(j->desc, zip, &url, &text) != 0)
        fprintf(stderr, "[REPORT] no issue text (out of memory)\n");
    if (rc != 0)
        fprintf(stderr, "[REPORT] failed: %s\n", zip);
    else if (url)
        fprintf(stderr, "[REPORT] issue page: %u characters\n",
                (unsigned)strlen(url));

    EnterCriticalSection(&s_lock);
    snprintf(s_report_zip, sizeof(s_report_zip), "%s", zip);
    free(s_report_url);
    free(s_report_text);
    s_report_url = url;
    s_report_text = text;
    LeaveCriticalSection(&s_lock);
    InterlockedExchange(&s_report_stage, rc ? REPORT_FAILED : REPORT_DONE);
    InterlockedExchange(&s_report_busy, 0);
    free(j->desc);
    delete j;
    if (SUCCEEDED(com))
        CoUninitialize();
    return 0;
}

static void report_create(void)
{
    ReportJob *j = new ReportJob();
    HANDLE t;

    j->px = s_report_px;
    j->w = s_report_w;
    j->h = s_report_h;
    snprintf(j->save, sizeof(j->save), "%s", settings_save_dir());
    j->desc = _strdup(s_report_desc);
    j->saves = s_report_saves ? 1 : 0;
    report_extra(j->extra, sizeof(j->extra));
    j->origin = s_report_from == REPORT_FROM_KEY ? "in the game, its Report Bug key"
                : s_report_from == REPORT_FROM_PAD_MENU ? "in the game, the Recomp Menu"
                : "in the game, F2's Report Bug button";
    fprintf(stderr, "[REPORT] creating (description %u bytes, saves %s, "
            "picture %s)\n", (unsigned)strlen(s_report_desc),
            s_report_saves ? "in" : "out", s_report_px ? "in" : "none");
    InterlockedExchange(&s_report_busy, 1);
    InterlockedExchange(&s_report_stage, REPORT_WORKING);
    t = CreateThread(NULL, 0, report_job, j, 0, NULL);
    if (t) {
        CloseHandle(t);
        return;
    }
    free(j->desc);
    delete j;
    EnterCriticalSection(&s_lock);
    snprintf(s_report_zip, sizeof(s_report_zip), "no thread to write it");
    LeaveCriticalSection(&s_lock);
    InterlockedExchange(&s_report_stage, REPORT_FAILED);
    InterlockedExchange(&s_report_busy, 0);
}

static void report_open_issue(void)
{
    int rc;

    EnterCriticalSection(&s_lock);
    rc = bug_report_open_issue(s_report_url, s_report_text, s_hwnd);
    LeaveCriticalSection(&s_lock);
#ifdef _WIN32
    snprintf(s_report_note, sizeof(s_report_note), "%s",
             rc == 0 ? "Opening the issue page in your browser; its text is on "
                       "the clipboard too."
                     : "The issue page could not be opened.");
#else
    /* Linux: the clipboard's text lives only as long as the program that
     * put it there, unless a clipboard manager keeps it (Game Mode has
     * none); the user, 2026-12-01: say so. */
    snprintf(s_report_note, sizeof(s_report_note), "%s",
             rc == 0 ? "Opening the issue page in your browser; its text is on "
                       "the clipboard too. Keep the game open until the text "
                       "is pasted."
                     : "The issue page could not be opened.");
#endif
}

/* The window, in the middle of the picture. On a stage's first frame the
 * keyboard / pad cursor goes to its main item: the description when the
 * key opened it (to type at once), else Create Report; Open GitHub Issue;
 * Back. */
static void build_report(unsigned w, unsigned h, bool *close)
{
    float px = ImGui::GetFontSize();
    float wide = px * 26.0f;
    LONG stage = s_report_stage;
    bool fresh = stage != s_report_shown;
    char zip[MAX_PATH * 2];

    s_report_shown = stage;
    ImGui::SetNextWindowPos(ImVec2(w * 0.5f, h * 0.5f), ImGuiCond_Always,
                            ImVec2(0.5f, 0.5f));
    if (s_focus) {
        ImGui::SetNextWindowFocus();
        s_focus = false;
    }
    ImGui::Begin("Report Bug", NULL,
                 ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoMove
                 | ImGuiWindowFlags_NoSavedSettings
                 | ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wide);
    EnterCriticalSection(&s_lock);
    snprintf(zip, sizeof(zip), "%s", s_report_zip);
    LeaveCriticalSection(&s_lock);

    if (stage == REPORT_EDIT) {
        ImGui::TextUnformatted("What went wrong, and what were you doing? "
                               "(optional)");
        /* Esc / B in the box: it lets go, the text kept (drain_events). */
        if (s_report_unfocus) {
            ImGui::ClearActiveID();
            s_report_unfocus = false;
        }
        if (fresh && s_report_by_key)
            ImGui::SetKeyboardFocusHere();
        ImGui::InputTextMultiline("##description", s_report_desc,
                                  sizeof(s_report_desc),
                                  ImVec2(wide, ImGui::GetTextLineHeight()
                                               * 8.0f));
        ImGui::Checkbox("Include save files", &s_report_saves);
#ifndef _WIN32
        note(N_("Makes a .zip to attach to a GitHub issue: this picture, the "
                "game's last logs, its settings, the saves when ticked and the "
                "PC's details (Linux distribution and desktop, graphics card, "
                "processor, memory). Your Linux user name is left out."));
#else
        note(N_("Makes a .zip to attach to a GitHub issue: this picture, the "
                "game's last logs, its settings, the saves when ticked and the "
                "PC's details (Windows, graphics card, processor, memory, "
                "monitors). The Windows user name is left out."));
#endif
        if (fresh && !s_report_by_key)
            ImGui::SetKeyboardFocusHere();
        if (ImGui::Button("Create Report"))
            report_create();
        ImGui::SameLine();
        if (ImGui::Button("Cancel"))
            *close = true;
    } else if (stage == REPORT_WORKING) {
        static const char *const dots[] = { "", ".", "..", "..." };
        ImGui::Text("Creating the report%s",
                    dots[(int)(ImGui::GetTime() * 3.0) % 4]);
    } else if (stage == REPORT_DONE) {
        const char *name = strrchr(zip, '\\');
        ImGui::Text("Report saved: %s", name ? name + 1 : zip);
        if (ImGui::Button("Open Folder"))
            bug_report_open_folder(zip);
        ImGui::SameLine();
        if (fresh)
            ImGui::SetKeyboardFocusHere();
        if (ImGui::Button("Open GitHub Issue"))
            report_open_issue();
        ImGui::SameLine();
        if (ImGui::Button("Close"))
            *close = true;
        note(N_("Open GitHub Issue opens a new issue with its text filled in "
                "and copies that text too: if the page comes up empty, paste "
                "it there (Ctrl+V). Then drag the zip into the issue. Posting "
                "needs a free GitHub account."));
        if (s_report_note[0])
            ImGui::TextUnformatted(s_report_note);
    } else {
        ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f),
                           "The report could not be made:");
        ImGui::TextUnformatted(zip);
        if (fresh)
            ImGui::SetKeyboardFocusHere();
        if (ImGui::Button("Back"))
            InterlockedExchange(&s_report_stage, REPORT_EDIT);
        ImGui::SameLine();
        if (ImGui::Button("Close"))
            *close = true;
    }
    s_item_active = ImGui::IsAnyItemActive();
    ImGui::PopTextWrapPos();
    ImGui::End();
}

/* The pause key with the menu closed: a small note in the corner. It takes
 * no input and never the focus. Photo mode's note likewise, with its main
 * keys and the last photo's outcome. */
static void pause_label(unsigned h, bool photo)
{
    float m = h * 0.03f;
    float y = s_fps_bottom > 0.0f ? s_fps_bottom + h * 0.01f : m;
    ImGui::SetNextWindowPos(ImVec2(m, y), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.6f);
    ImGui::Begin("##paused", NULL,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs
                 | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove
                 | ImGuiWindowFlags_NoFocusOnAppearing
                 | ImGuiWindowFlags_NoSavedSettings
                 | ImGuiWindowFlags_AlwaysAutoResize);
    if (photo && !s_paused) {
        char msg[320];
        ImGui::Text(T("Photo mode   Photo: %s / A   Settings: %s / Start   "
                      "Leave: %s / %s"),
                    controls_keys_label(controls_keys(CONTROLS_PHOTO, PHOTO_TAKE)),
                    controls_keys_label(controls_keys(CONTROLS_PHOTO, PHOTO_PANEL)),
                    controls_keys_label(controls_keys(CONTROLS_PHOTO, PHOTO_LEAVE)),
                    chords_fn_chord_label(CHORD_PHOTO));
        if (photo_world_resumed())
            ImGui::Text(T("The world is running   Pause it: %s / %s"),
                        controls_keys_label(controls_keys(CONTROLS_PHOTO, PHOTO_RESUME)),
                        chords_fn_chord_label(CHORD_PHOTO_PAUSE));
        if (shot_message_now(msg, sizeof(msg)))
            ImGui::TextUnformatted(msg);
    } else
        ImGui::Text(T("Paused (%s to resume)"),
                    controls_keys_label(controls_hotkeys(PHOTO_PAUSE)));
    ImGui::End();
}

/* Input display (to-do 153, SPEC 10.1): slot 1's controller as the player
 * works it (the keyboard's keys bound to it show as the buttons they press),
 * bottom left, small: the sticks with their dots (bright when clicked), the
 * D-pad, A B X Y in their colours, White and Black, the triggers as bars,
 * Back and Start. From recomp_manual.c's pad filter, before any of our
 * changes to what the game gets. Not over photo mode or a menu of ours. */
/* To-do 182: the input display and the speedrun timer move with the mouse while
 * F2 is open (a see-through window over each takes the drag), their place saved
 * as parts of the picture (input_display_window, speedrun_window: left, top,
 * width, height, as menu_window); empty = the default corner. Fixed otherwise. */
static bool overlay_drag_on(void)
{
    return s_open && s_menu == MENU_SETTINGS;
}

/* Where a movable overlay's top left goes: its saved place, else def; kept in
 * the picture. */
static ImVec2 overlay_place(const char *key, unsigned w, unsigned h, ImVec2 def,
                            float pw, float ph)
{
    float rx, ry, rw, rh;
    ImVec2 p = def;
    if (sscanf(settings_get(key), "%f,%f,%f,%f", &rx, &ry, &rw, &rh) == 4)
        p = ImVec2(rx * w, ry * h);
    p.x = p.x > (float)w - pw ? (float)w - pw : p.x;
    p.y = p.y > (float)h - ph ? (float)h - ph : p.y;
    p.x = p.x < 0.0f ? 0.0f : p.x;
    p.y = p.y < 0.0f ? 0.0f : p.y;
    return p;
}

/* Under F2: a see-through window over the panel takes the drag, saved when
 * let go. Returns the panel's top left this frame. */
static ImVec2 overlay_drag(const char *id, const char *key, unsigned w, unsigned h,
                           ImVec2 at, float pw, float ph)
{
    ImVec2 p;
    if (!overlay_drag_on())
        return at;
    ImGui::SetNextWindowPos(at, ImGuiCond_Appearing);
    ImGui::SetNextWindowSize(ImVec2(pw, ph), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.0f);
    ImGui::Begin(id, NULL,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings
                 | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing);
    p = ImGui::GetWindowPos();
    if (ImGui::IsWindowHovered())
        ImGui::SetTooltip("%s", T("Drag to move (kept when let go)"));
    ImGui::GetWindowDrawList()->AddRect(p, ImVec2(p.x + pw, p.y + ph),
                                        IM_COL32(255, 255, 255, 140), 6.0f, 0, 1.5f);
    ImGui::End();
    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)
        && (fabsf(p.x - at.x) > 0.5f || fabsf(p.y - at.y) > 0.5f)) {
        char v[64];
        snprintf(v, sizeof v, "%.3f,%.3f,%.3f,%.3f", p.x / w, p.y / h,
                 pw / w > 1.0f ? 1.0f : pw / w, ph / h > 1.0f ? 1.0f : ph / h);
        save(key, v);
    }
    return p;
}

static void input_display(unsigned w, unsigned h)
{
    unsigned short buttons = 0;
    unsigned char an[8] = { 0 };
    short st[4] = { 0 };
    (void)w;
    conker_InputDisplayState(&buttons, an, st);

    const float u = (float)h / 1080.0f;           /* one unit: a pixel at 1080 */
    const float m = h * 0.015f;
    const float pw = 330.0f * u, ph = 150.0f * u;
    /* Top left of the panel: bottom left, or where it was dragged (to-do 182). */
    const ImVec2 o = overlay_drag("##drag_input", "input_display_window", w, h,
                                  overlay_place("input_display_window", w, h,
                                                ImVec2(m, (float)h - m - ph), pw, ph),
                                  pw, ph);
    ImDrawList *dl = ImGui::GetBackgroundDrawList();
    const ImU32 off = IM_COL32(255, 255, 255, 70), on = IM_COL32(255, 255, 255, 230);
    auto P = [&](float x, float y) { return ImVec2(o.x + x * u, o.y + y * u); };
    auto pressed = [&](int i) { return an[i] > 30; };

    dl->AddRectFilled(o, ImVec2(o.x + pw, o.y + ph), IM_COL32(0, 0, 0, 110), 10.0f * u);

    /* Triggers: bars filled by how far they are pulled. */
    for (int t = 0; t < 2; t++) {
        const float x0 = t ? 220.0f : 20.0f, x1 = x0 + 90.0f;
        const float f = an[6 + t] / 255.0f;
        dl->AddRect(P(x0, 10), P(x1, 22), off, 3.0f * u, 0, 1.5f * u);
        if (f > 0.0f)
            dl->AddRectFilled(P(t ? x1 - 90.0f * f : x0, 10), P(t ? x1 : x0 + 90.0f * f, 22),
                              on, 3.0f * u);
        dl->AddText(P(t ? x1 + 4 : x0 - 14, 8), off, t ? "R" : "L");
    }

    /* A stick: its ring, the dot where it points, bright when clicked. */
    auto stick = [&](float cx, float cy, short sx, short sy, bool click) {
        const float r = 30.0f;
        dl->AddCircle(P(cx, cy), r * u, click ? on : off, 32, 2.0f * u);
        dl->AddCircleFilled(P(cx + sx / 32767.0f * (r - 8), cy - sy / 32767.0f * (r - 8)),
                            8.0f * u, click ? on : IM_COL32(255, 255, 255, 170));
    };
    stick(60, 70, st[0], st[1], (buttons & 0x0040) != 0);
    stick(205, 112, st[2], st[3], (buttons & 0x0080) != 0);

    /* D-pad. */
    {
        const float cx = 115, cy = 115, a = 9, b = 3;
        const struct { unsigned short bit; float x, y; } d[4] = {
            { 0x0001, 0, -1 }, { 0x0002, 0, 1 }, { 0x0004, -1, 0 }, { 0x0008, 1, 0 } };
        for (const auto &k : d) {
            const float x = cx + k.x * 2 * a, y = cy + k.y * 2 * a;
            dl->AddRectFilled(P(x - a + b, y - a + b), P(x + a - b, y + a - b),
                              (buttons & k.bit) ? on : off, 2.0f * u);
        }
    }

    /* Back and Start. */
    dl->AddRectFilled(P(122, 52), P(144, 62), (buttons & 0x0020) ? on : off, 4.0f * u);
    dl->AddRectFilled(P(154, 52), P(176, 62), (buttons & 0x0010) ? on : off, 4.0f * u);

    /* A B X Y in their colours, and White / Black. */
    {
        const float cx = 275, cy = 70, d = 22, r = 11;
        const struct { int i; float x, y; ImU32 c; const char *t; } f[4] = {
            { 0, 0, 1, IM_COL32(60, 200, 60, 255), "A" },
            { 1, 1, 0, IM_COL32(220, 50, 50, 255), "B" },
            { 2, -1, 0, IM_COL32(60, 110, 230, 255), "X" },
            { 3, 0, -1, IM_COL32(230, 200, 40, 255), "Y" } };
        for (const auto &k : f) {
            const ImVec2 c = P(cx + k.x * d, cy + k.y * d);
            if (pressed(k.i))
                dl->AddCircleFilled(c, r * u, k.c);
            else
                dl->AddCircle(c, r * u, k.c, 24, 2.0f * u);
            const ImVec2 ts = ImGui::CalcTextSize(k.t);
            dl->AddText(ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f),
                        pressed(k.i) ? IM_COL32(0, 0, 0, 255) : IM_COL32(255, 255, 255, 200), k.t);
        }
        dl->AddCircleFilled(P(262, 122), 7.0f * u, pressed(5) ? IM_COL32(255, 255, 255, 240)
                                                             : IM_COL32(255, 255, 255, 60));
        dl->AddCircleFilled(P(290, 122), 7.0f * u, pressed(4) ? IM_COL32(20, 20, 20, 255)
                                                             : IM_COL32(0, 0, 0, 120));
        dl->AddCircle(P(290, 122), 7.0f * u, off, 16, 1.5f * u);
    }
}

/* The speedrun timer (to-do 154): top right, the total game time without
 * loads and the current part's, from a new game (speedrun.c). */
static void fmt_time(char *out, size_t n, double ms)
{
    long long cs = (long long)(ms / 10.0);
    int h = (int)(cs / 360000), m = (int)(cs / 6000 % 60), s = (int)(cs / 100 % 60);
    if (h)
        snprintf(out, n, "%d:%02d:%02d.%02d", h, m, s, (int)(cs % 100));
    else
        snprintf(out, n, "%d:%02d.%02d", m, s, (int)(cs % 100));
}

extern "C" void conker_GetHud(int *shape, int *area, int *bubble43, int *pause43);     /* recomp_manual.c */

static float voice_hud_x(unsigned w, unsigned h)
{
    /* The radar's right edge is 0.427 of the height from the left; HUD Shape and HUD Placement move it. */
    int shape, area, bubble, pause;
    conker_GetHud(&shape, &area, &bubble, &pause);
    const float wide = (float)w / (float)h * 0.75f;
    if (voice_board_up())               /* under the board's left end */
        return wide <= 1.0f || !pause ? (float)w * 0.03f : ((float)w - h / 0.75f) * 0.5f + h * 0.04f;
    return wide <= 1.0f ? h * 0.445f : !shape ? h * 0.445f * wide
         : h * 0.445f + (1.0f - (float)area / 100.0f) * 0.5f * ((float)w - h / 0.75f);
}

/* Who is talking (to-do 429's "a speaker mark on who talks"): up to four names over the letter's place, the HUD's light
 * blue, a small loudspeaker before each. */
static int voice_talkers(VoicePerson *who)
{
    VoicePerson all[16];
    int n = 0;
    if (!voice_on() || !strcmp(settings_get("voice_names"), "0"))
        return 0;
    for (int i = 0, m = voice_people(all, 16); i < m && n < 4; i++)
        if (all[i].talking && !all[i].muted)
            who[n++] = all[i];
    return n;
}

static void voice_talkers_draw(unsigned w, unsigned h, const VoicePerson *who, int n)
{
    ImDrawList *dl = ImGui::GetBackgroundDrawList();    /* our menus over it */
    const bool board = voice_board_up() != 0;
    const float fs = h * 0.029f, row = fs * 1.25f, u = fs * 0.1f, o = ImMax(1.0f, h / 720.0f);
    const ImU32 ink = IM_COL32(176, 222, 240, 255), dark = IM_COL32(0, 8, 16, 190);
    float x = voice_hud_x(w, h) + (board ? h * 0.062f : 0.0f);      /* a board: in a line right of the letter */
    for (int i = 0; i < n; i++) {
        const float y = board ? h * 0.91f : h * 0.72f - row * (float)(n - i), cy = y + fs * 0.5f;
        for (int pass = 0; pass < 2; pass++) {
            const float d = pass ? 0.0f : o;
            const ImU32 c = pass ? ink : dark;
            dl->AddRectFilled(ImVec2(x + d, cy - 1.6f * u + d), ImVec2(x + 2.2f * u + d, cy + 1.6f * u + d), c);
            dl->AddTriangleFilled(ImVec2(x + 1.0f * u + d, cy + d), ImVec2(x + 4.6f * u + d, cy - 3.6f * u + d),
                                  ImVec2(x + 4.6f * u + d, cy + 3.6f * u + d), c);
            dl->PathArcTo(ImVec2(x + 4.6f * u + d, cy + d), 2.6f * u, -0.9f, 0.9f, 8);
            dl->PathStroke(c, 0, 0.9f * u);
            dl->AddText(ImGui::GetFont(), fs, ImVec2(x + 9.5f * u + d, y + d), c, who[i].name);
        }
        if (board)
            x += 9.5f * u + ImGui::GetFont()->CalcTextSizeA(fs, FLT_MAX, 0.0f, who[i].name).x + fs;
    }
}

/* To-do 429 (the user 2026-12-15: "an unobtrusive but noticeable "W" or "T" somewhere on the hud when your microphone is
 * active"): a small box right of the radar, dim while the microphone is open and lit while the others hear you; P in
 * the proximity chat of the modes without teams. */
static void voice_letter(unsigned w, unsigned h, int letter, int heard)
{
    ImDrawList *dl = ImGui::GetBackgroundDrawList();
    const float x = voice_hud_x(w, h);
    const float s = h * 0.046f, y = h * (voice_board_up() ? 0.9f : 0.735f), a = heard ? 1.0f : 0.5f;
    const char t[2] = { (char)letter, 0 };
    const float fs = s * 0.82f;
    const ImVec2 ts = ImGui::GetFont()->CalcTextSizeA(fs, FLT_MAX, 0.0f, t);
    const ImU32 gold = IM_COL32(255, 214, 110, (int)(255.0f * a));
    dl->AddRectFilled(ImVec2(x, y), ImVec2(x + s, y + s), heard ? IM_COL32(40, 70, 100, 215) : IM_COL32(10, 16, 24, 130),
                      s * 0.22f);
    dl->AddRect(ImVec2(x, y), ImVec2(x + s, y + s), gold, s * 0.22f, 0, heard ? h / 360.0f : h / 720.0f);
    dl->AddText(ImGui::GetFont(), fs, ImVec2(x + (s - ts.x) * 0.5f, y + (s - ts.y) * 0.5f), gold, t);
}

static void speedrun_label(unsigned w, unsigned h)
{
    double total, part;
    int chapter, partno;
    char t[32], pt[32];
    const float m = h * 0.015f;
    const bool on = conker_Speedrun(&total, &part, &chapter, &partno) != 0;
    static ImVec2 size(200.0f, 60.0f);  /* last frame's: the drag window's size */
    ImVec2 at;

    /* Top right, or where it was dragged (to-do 182). */
    at = overlay_place("speedrun_window", w, h, ImVec2((float)w - m - size.x, m), size.x, size.y);
    at = overlay_drag("##drag_speedrun", "speedrun_window", w, h, at, size.x, size.y);
    ImGui::SetNextWindowPos(at, ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.5f);
    ImGui::Begin("##speedrun", NULL,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs
                 | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove
                 | ImGuiWindowFlags_NoFocusOnAppearing
                 | ImGuiWindowFlags_NoSavedSettings
                 | ImGuiWindowFlags_AlwaysAutoResize);
    if (!on) {
        ImGui::TextUnformatted("0:00.00");
        ImGui::TextDisabled("%s", T("starts with a game"));
    } else {
        fmt_time(t, sizeof t, total);
        ImGui::SetWindowFontScale(1.4f);
        ImGui::TextUnformatted(t);
        ImGui::SetWindowFontScale(1.0f);
        if (chapter >= 0) {
            double best, sd;
            int sk;
            fmt_time(pt, sizeof pt, part);
            ImGui::Text("%s: %s  %s", edit_save_chapter_name(chapter),
                        edit_save_part_name(chapter, partno + 1), pt);
            /* To-do 507: the gap to this part's best (green ahead, red behind) and, for 5 s after a split, that
             * split's gap (or "new best" the first time a part is timed). */
            const int known = conker_SpeedrunBest(&best, &sd, &sk);
            const ImVec4 ahead(0.35f, 0.95f, 0.45f, 1.0f), behind(1.0f, 0.40f, 0.35f, 1.0f);
            if (known) {
                char d[32];
                fmt_time(d, sizeof d, part < best ? best - part : part - best);
                ImGui::SameLine();
                ImGui::TextColored(part < best ? ahead : behind, "%s%s", part < best ? "-" : "+", d);
            }
            if (sk) {
                char d[32];
                fmt_time(d, sizeof d, sd < 0.0 ? -sd : sd);
                if (sk == 2)
                    ImGui::TextColored(ahead, "%s", T("first time: a new best"));
                else
                    ImGui::TextColored(sd < 0.0 ? ahead : behind, "%s%s%s%s", sd < 0.0 ? "-" : "+", d,
                                       sk == 3 ? "  " : "", sk == 3 ? T("new best") : "");
            }
        }
    }
    size = ImGui::GetWindowSize();
    ImGui::End();
}

/* The console's spawns (to-do 474, --debug): which spawn spot this is, top middle. */
static void spawn_tour_panel(unsigned w, unsigned h, const SpawnTourView *v)
{
    const ImVec4 red(1.0f, 0.35f, 0.30f, 1.0f), amber(1.0f, 0.78f, 0.30f, 1.0f);
    ImGui::SetNextWindowPos(ImVec2((float)w * 0.5f, h * 0.015f), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
    ImGui::SetNextWindowBgAlpha(0.8f);
    ImGui::Begin("##spawns", NULL,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs
                 | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove
                 | ImGuiWindowFlags_NoFocusOnAppearing
                 | ImGuiWindowFlags_NoSavedSettings
                 | ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::SetWindowFontScale(1.4f);
    ImGui::TextUnformatted(v->title);
    ImGui::SetWindowFontScale(1.0f);
    if (!v->loading) {
        ImGui::TextUnformatted(v->kind);
        if (v->bad)
            ImGui::TextColored(amber, "%s", v->where);
        else
            ImGui::TextUnformatted(v->where);
        if (v->note[0])
            ImGui::TextColored(v->marked ? red : amber, "%s", v->note);
        ImGui::TextUnformatted(v->keys);
    }
    ImGui::End();
}

/* F1: the frame rate in the top left corner, like the pause label (which
 * then goes under it). Level 1 the fps alone, 2 with the frame times. With
 * the console open over that corner it goes just under the console (to-do
 * 302, the user's choice 2026-11-29; the console's place from last frame). */
/* The game's graphics memory (to-do 246, --debug): F1's "what limits" and the Debug menu. Red under 1 MB in one piece:
 * a model of ours that needs more finds no place. */
static void pool_line(void)
{
    PoolInfo p;

    if (!caff_pool_info(&p))
        return;
    const bool low = p.gap_b < 1048576u;
    if (low)
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.35f, 0.3f, 1.0f));
    ImGui::Text("Game memory: %.2f MB free", p.free_b / 1048576.0);     /* two lines: one is wider than the Debug menu */
    ImGui::Text("  largest gap %.2f MB, %u of %u blocks", p.gap_b / 1048576.0, p.blocks, p.most);
    if (low)
        ImGui::PopStyleColor();
}

static void fps_label(unsigned h)
{
    static ImVec2 size(120.0f, 30.0f);  /* last frame's */
    float m = h * 0.015f, y = m;
    if (s_open && s_menu == MENU_CONSOLE) {
        const ImGuiWindow *con = ImGui::FindWindowByName("##console");
        if (con && con->WasActive && con->Pos.x < m + size.x && con->Pos.x + con->Size.x > m
            && con->Pos.y < m + size.y && con->Pos.y + con->Size.y > m)
            y = con->Pos.y + con->Size.y + m * 0.5f;
    }
    ImGui::SetNextWindowPos(ImVec2(m, y), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.5f);
    ImGui::Begin("##fps", NULL,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs
                 | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove
                 | ImGuiWindowFlags_NoFocusOnAppearing
                 | ImGuiWindowFlags_NoSavedSettings
                 | ImGuiWindowFlags_AlwaysAutoResize);
    if (!s_fps_have)
        ImGui::TextUnformatted("-- fps");
    else if (s_fps == 1)
        ImGui::Text("%.0f fps", s_fps_rate);
    else
        ImGui::Text(T("%.1f fps  %.1f ms  (max %.1f)"), s_fps_rate, s_fps_ms,
                    s_fps_long);
    if (s_fps == 3) {
        if (s_lim_have) {
            if (s_lim_busy >= 0.0)
                ImGui::Text(T("game %.1f ms  graphics %.1f ms  GPU %.1f ms,"
                              " %.0f %% busy"), s_lim_game, s_lim_exec,
                            s_lim_gpu, 100.0 * s_lim_busy);
            else
                ImGui::Text(T("game %.1f ms  graphics %.1f ms  GPU %.1f ms"),
                            s_lim_game, s_lim_exec, s_lim_gpu);
            ImGui::Text(T("limited by: %s"), T(s_lim_verdict));
            ImGui::TextDisabled("%s", T(s_lim_hint));
        } else {
            ImGui::TextUnformatted(T("limited by: measuring..."));
        }
        if (ar_on() && s_ar_cur) {
            char a[16], b[16];
            ImGui::Text(T("automatic resolution: %s (at most %s)"),
                        ar_x(s_ar_cur, a, sizeof a),
                        ar_x(s_ar_top, b, sizeof b));
        }
    }
    if (s_fps >= 2 && settings_debug())
        ImGui::Text("RAM %u MB  GPU %u of %u MB", s_mem_ram, s_mem_gpu,
                    s_mem_gpu_budget);
    if (s_fps == 3 && settings_debug())
        pool_line();
    size = ImGui::GetWindowSize();
    s_fps_bottom = ImGui::GetWindowPos().y + size.y;
    ImGui::End();
}

/* Conker's tail along the ring (to-do 16, the user's photo): the first
 * 10 % white like its tip, then 40 % yellow, the last 50 % orange, with a
 * short blend at each change. f = 0..1 round the circle; alpha 0..255. */
static ImU32 tail_colour(float f, int alpha = 255)
{
    static const float tip[3] = { 255, 246, 208 }, yel[3] = { 247, 210, 62 },
                       org[3] = { 238, 122, 18 };
    const float bl = 0.04f;
    const float *a = tip, *b = yel;
    float k;

    if (f < 0.1f - bl)
        k = 0.0f;
    else if (f < 0.1f + bl)
        k = (f - (0.1f - bl)) / (2.0f * bl);
    else if (f < 0.5f - bl)
        k = 1.0f;
    else {
        a = yel;
        b = org;
        k = f < 0.5f + bl ? (f - (0.5f - bl)) / (2.0f * bl) : 1.0f;
    }
    return IM_COL32((int)(a[0] + (b[0] - a[0]) * k),
                    (int)(a[1] + (b[1] - a[1]) * k),
                    (int)(a[2] + (b[2] - a[2]) * k), alpha);
}

/* Tail look (F2 Cutscenes "Tail-shaped ring", --debug only): fur strands along the ring, leaning back towards the tip as
 * on Conker's tail, longer outside than inside; each strand's length is
 * fixed by its number, so nothing shimmers. tw(f) = the stroke's width. */
static void skip_ring_fur(ImDrawList *dl, ImVec2 c, float r, float th, float p)
{
    const float pi = 3.14159265f;
    const int strands = 84;             /* a full circle, per side */
    const float half = pi / strands * 0.75f;

    for (int i = 0; i < strands; i++) {
        float f = (i + 0.5f) / strands;
        if (f > p)
            break;
        float rnd = (float)(((unsigned)i * 2654435761u >> 16) & 255) / 255.0f;
        float a = -pi * 0.5f + f * 2.0f * pi;
        float tw = th * (0.55f + 0.9f * f);
        ImU32 col = tail_colour(f);
        for (int side = 0; side < 2; side++) {
            float s = side ? -1.0f : 1.0f;
            float len = tw * (side ? 0.4f : 0.85f) * (0.6f + 0.7f * rnd);
            float r0 = r + s * tw * 0.4f, rt = r0 + s * len;
            float at = a - 0.8f * len / r;      /* lean back, towards the tip */
            dl->AddTriangleFilled(ImVec2(c.x + cosf(a - half) * r0, c.y + sinf(a - half) * r0),
                                  ImVec2(c.x + cosf(a + half) * r0, c.y + sinf(a + half) * r0),
                                  ImVec2(c.x + cosf(at) * rt, c.y + sinf(at) * rt), col);
        }
    }
}

/* The hold-to-skip ring (conker_SkipRing, recomp_manual.c): a hollow
 * circle in the bottom right corner that draws itself clockwise from
 * 12 o'clock as the skip button is held, with a soft glow of its own
 * colours fading out from it (user 2026-11-04: no dark edge). Sized by the
 * picture's height. */
/* One band of the ring, 12 o'clock to p round, as a single triangle strip
 * with a colour per corner (no joins to show): from d0 to d1 off the
 * ring's edge (outward, or inward with sign -1; the body from its middle),
 * alpha a0 to a1 across it. tail: the width grows from the tip. */
static void ring_band(ImDrawList *dl, ImVec2 c, float r, float th, float p,
                      bool tail, float sign, float d0, float d1, int a0, int a1)
{
    const float pi = 3.14159265f;
    const int segs = 120;               /* a full circle */
    int n = (int)(p * segs + 0.999f), i;
    ImVec2 uv = ImGui::GetFontTexUvWhitePixel();

    if (n < 1)
        return;
    dl->PrimReserve(n * 6, (n + 1) * 2);
    unsigned base = dl->_VtxCurrentIdx;
    for (i = 0; i <= n; i++) {
        float f = i < n ? (float)i / segs : p;
        float a = -pi * 0.5f + f * 2.0f * pi;
        float half = (tail ? th * (0.55f + 0.9f * f) : th) * 0.5f;
        float ra = r + sign * (half + d0), rb = r + sign * (half + d1);
        if (d0 < 0.0f)                  /* the body: across its middle */
            ra = r - half, rb = r + half;
        dl->PrimWriteVtx(ImVec2(c.x + cosf(a) * ra, c.y + sinf(a) * ra), uv,
                         tail_colour(f, a0));
        dl->PrimWriteVtx(ImVec2(c.x + cosf(a) * rb, c.y + sinf(a) * rb), uv,
                         tail_colour(f, a1));
    }
    for (i = 0; i < n; i++) {
        unsigned v = base + (unsigned)i * 2;
        dl->PrimWriteIdx((ImDrawIdx)v);
        dl->PrimWriteIdx((ImDrawIdx)(v + 1));
        dl->PrimWriteIdx((ImDrawIdx)(v + 3));
        dl->PrimWriteIdx((ImDrawIdx)v);
        dl->PrimWriteIdx((ImDrawIdx)(v + 3));
        dl->PrimWriteIdx((ImDrawIdx)(v + 2));
    }
}

static void skip_ring(unsigned w, unsigned h, float p)
{
    ImDrawList *dl = ImGui::GetForegroundDrawList();
    float r = h * 0.03f, th = h * 0.009f, m = h * 0.05f, glow;
    ImVec2 c((float)w - m - r, (float)h - m - r);
    bool tail = settings_debug() && strcmp(settings_get("skip_ring_tail"), "0");

    if (th < 2.0f)
        th = 2.0f;
    glow = th * 0.8f;                   /* 1.6 was too wide (user 2026-11-04) */
    /* The soft edge: the ring's own colours fading out both ways (110 at
     * the ring was too strong, user 2026-11-04). */
    ring_band(dl, c, r, th, p, tail, 1.0f, 0.0f, glow, 50, 0);
    ring_band(dl, c, r, th, p, tail, -1.0f, 0.0f, glow * 0.8f, 50, 0);
    if (tail)
        skip_ring_fur(dl, c, r, th, p);
    ring_band(dl, c, r, th, p, tail, 1.0f, -1.0f, 0.0f, 255, 255);
}

/* To-do 492: the autosave icon (conker_SaveIconAge, recomp_manual.c's writer wrapper): a ring of eight dots turning
 * in the bottom right corner (the skip ring's place; above it while that shows), in the skip ring's colours (the
 * leading dot white, then yellow, the last orange: the user 2026-12-22), shown for SAVE_ICON_MS after a story save
 * ends and fading in its last 400 ms, so a save of a few milliseconds is seen. F2 Display > On screen
 * "Saving icon" (save_icon, on by default). */
#define SAVE_ICON_MS 1600
static float save_icon_alpha(void)
{
    const char *v = settings_live("save_icon");
    const long long age = conker_SaveIconAge();
    if ((v && *v == '0') || age < 0 || age >= SAVE_ICON_MS)
        return 0.0f;
    return age > SAVE_ICON_MS - 400 ? (float)(SAVE_ICON_MS - age) / 400.0f : 1.0f;
}

static void save_icon(unsigned w, unsigned h, float a, bool above_ring)
{
    ImDrawList *dl = ImGui::GetForegroundDrawList();
    const float r = h * 0.018f, m = h * 0.05f, dot = h * 0.0045f;
    const float up = above_ring ? h * 0.08f : 0.0f;
    const ImVec2 c((float)w - m - h * 0.03f, (float)h - m - h * 0.03f - up);
    const float t = (float)fmod(ImGui::GetTime() * 1.6, 1.0);
    dl->AddCircleFilled(c, r * 1.75f, IM_COL32(0, 0, 0, (int)(90.0f * a)), 32);
    for (int i = 0; i < 8; i++) {
        const float ang = 6.2831853f * ((float)i / 8.0f + t) - 1.5707963f;
        const float lead = (float)i / 7.0f;             /* the newest dot brightest */
        dl->AddCircleFilled(ImVec2(c.x + cosf(ang) * r, c.y + sinf(ang) * r), dot * (0.6f + 0.5f * lead),
                            tail_colour(1.0f - lead, (int)(a * (120.0f + 135.0f * lead))), 12);
    }
}

/* To-do 493: the air meter: an upright bar to the right of the oxygen head (which ends ~50 of 640 units from the edge),
 * in the head's own place and shape (HUD Shape, HUD Placement), the colour falling from the top as the air goes: blue,
 * amber below a half, red below a quarter. The user's look 2026-12-22: upright, a dim outline, the empty part a
 * faint dark tint ("Faint dark tint", picked over fully clear from shots of both). */
static bool air_bar_now(float *left, float *anchor, float *shape)
{
    const char *v = settings_live("air_meter");
    return v && *v == '1' && conker_AirMeter(left, anchor, shape);
}

static void air_bar(unsigned w, unsigned h, float left, float anchor, float shape)
{
    ImDrawList *dl = ImGui::GetBackgroundDrawList();
    const float u = (float)h / 480.0f, ux = shape > 0.5f ? u : (float)w / 640.0f, right = anchor * (float)w;
    const float x0 = right - 39.0f * ux, x1 = right - 28.0f * ux, y0 = 122.0f * u, y1 = 214.0f * u;
    const float rnd = (x1 - x0) * 0.5f, line = 1.3f * u, gap = 1.6f * u, f = left < 0.0f ? 0.0f : left > 1.0f ? 1.0f : left;
    const float top = y1 - gap - (y1 - y0 - 2.0f * gap) * f;
    const ImU32 col = f > 0.5f ? IM_COL32(90, 200, 255, 235) : f > 0.25f ? IM_COL32(255, 190, 60, 235)
                                                                        : IM_COL32(240, 70, 50, 235);
    dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), IM_COL32(0, 0, 0, 70), rnd);
    /* the full bar's rounded shape, cut at the level */
    dl->PushClipRect(ImVec2(x0, top), ImVec2(x1, y1), true);
    dl->AddRectFilled(ImVec2(x0 + gap, y0 + gap), ImVec2(x1 - gap, y1 - gap), col, rnd);
    dl->PopClipRect();
    dl->AddRect(ImVec2(x0, y0), ImVec2(x1, y1), IM_COL32(255, 255, 255, 105), rnd, 0, line);
}

/* --precompile-shaders: B on any controller stops the pass as Esc does
 * (user 2026-11-07: any controller here only; the menus and the quit
 * question stay slot 1's). A B already held when a controller is first
 * seen does not count. Executor thread, once a present. */
static void precompile_pad_stop(void)
{
    static WORD prev[XBOX_INPUT_HOST_PADS];
    static bool seen[XBOX_INPUT_HOST_PADS], stopped;
    XINPUT_STATE st;
    DWORD slot;

    if (stopped)
        return;
    for (slot = 0; slot < XBOX_INPUT_HOST_PADS; slot++) {
        WORD b;
        if (xbox_InputHostPadRead(slot, &st) != ERROR_SUCCESS) {
            seen[slot] = false;
            continue;
        }
        b = st.Gamepad.wButtons;
        if (seen[slot] && (b & XINPUT_GAMEPAD_B) && !(prev[slot] & XINPUT_GAMEPAD_B)) {
            stopped = true;
            fprintf(stderr, "[PRECOMPILE] B on controller %lu: stopped\n",
                    (unsigned long)slot + 1);
            precompile_stop();
            if (s_hwnd)
                PostMessageA(s_hwnd, WM_CLOSE, 0, 0);
            return;
        }
        seen[slot] = true;
        prev[slot] = b;
    }
}

/* --precompile-shaders (precompile.c): black over the game (the levels and
 * chapters it runs are not shown: no spoilers) and the pass's progress. */
static void precompile_screen(unsigned w, unsigned h)
{
    PrecompileStatus st;
    char line[320];

    precompile_status(&st);
    ImGui::GetBackgroundDrawList()->AddRectFilled(
        ImVec2(0.0f, 0.0f), ImVec2((float)w, (float)h), IM_COL32(0, 0, 0, 255));
    ImGui::SetNextWindowPos(ImVec2(w * 0.5f, h * 0.5f), ImGuiCond_Always,
                            ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(w * 0.7f, 0.0f), ImGuiCond_Always);
    ImGui::Begin("##precompile", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs
                 | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoSavedSettings
                 | ImGuiWindowFlags_NoBackground);
    ImGui::TextWrapped("%s", st.resumed ? T("Precompiling shaders (continuing "
                                            "where the last run stopped)")
                                        : T("Precompiling shaders"));
    ImGui::Spacing();
    ImGui::ProgressBar(st.progress, ImVec2(-1.0f, 0.0f));
    ImGui::Spacing();
    switch (st.stage) {
    case PRECOMPILE_BOOT:
        snprintf(line, sizeof line, "%s", st.resumed
                 ? T("Starting the game, then skipping to where it stopped...")
                 : T("Starting the game..."));
        break;
    case PRECOMPILE_LEVELS:
        snprintf(line, sizeof line, T("Levels: %d of %d"), st.levels,
                 st.levels_total);
        break;
    case PRECOMPILE_CHAPTERS:
        snprintf(line, sizeof line, T("Chapters: %d of %d (part %d of %d)%s"),
                 st.chapter, st.chapters, st.task, st.tasks,
                 st.skipping ? T(", skipping to where it stopped") : "");
        break;
    case PRECOMPILE_MPMAPS:
        snprintf(line, sizeof line, T("Multiplayer maps: %d of %d"), st.mpmap,
                 st.mpmaps);
        break;
    default:
        snprintf(line, sizeof line, "%s", T("Finishing the last shaders..."));
        break;
    }
    ImGui::TextUnformatted(line);
    snprintf(line, sizeof line, T("Shaders compiled: %u    Time: %u:%02u"),
             st.shaders, st.seconds / 60u, st.seconds % 60u);
    ImGui::TextUnformatted(line);
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
    ImGui::TextWrapped("%s", T("The game runs every level and chapter behind this "
                               "screen with the sound off, so their shaders are ready "
                               "before you play. The game closes by itself when it is "
                               "done. Esc or {B} on a controller stops it; what is "
                               "compiled so far is kept, and the next run continues "
                               "from there."));
    ImGui::PopStyleColor();
    ImGui::End();
}

static void warp_note(unsigned w, unsigned h);
static void pub_x_prompt(ID3D11Device *dev, unsigned w, unsigned h, float x, float y, float r,
                         float a);

/* The menu, the pause label and the FPS counter, whichever are on. Nonzero
 * holds the flip: the game stays paused at this frame (F4). */
static int overlay_draw(void *dev_, void *ctx_, void *rtv_, unsigned w,
                        unsigned h)
{
    ID3D11Device *dev = (ID3D11Device *)dev_;
    ID3D11DeviceContext *ctx = (ID3D11DeviceContext *)ctx_;
    ID3D11RenderTargetView *rtv = (ID3D11RenderTargetView *)rtv_;
    ID3D11RenderTargetView *old_rtv = NULL;
    ID3D11DepthStencilView *old_dsv = NULL;
    LARGE_INTEGER now, freq;
    bool close = false;
    float ring, cover;

    InterlockedExchange(&s_bb_w, (LONG)w);
    InterlockedExchange(&s_bb_h, (LONG)h);
    if (!s_gpu_seen)
        InterlockedExchange(&s_gpu_seen, 1);

    /* To-do 405: in a System Link / online game whose host's Debug does not let this copy, --debug reads as off
     * (settings_debug): the console or the Debug menu still up from before the game closes. */
    if ((s_want_open == MENU_CONSOLE || s_want_open == MENU_DEBUG) && !settings_debug()) {
        fprintf(stderr, "[RULES] the %s closed: debug tools are off in this online game (the host's Debug)\n",
                s_want_open == MENU_CONSOLE ? "console" : "Debug menu");
        InterlockedExchange(&s_want_open, MENU_NONE);
    }
    if (!s_want_open && s_open)
        close_menu();
    follow_pause();
    follow_focus();                     /* to-do 490 */
    follow_photo_picture();
    /* The keyboard and mouse are the game's with no menu up and the game
     * running. With a menu up the keys follow its focus as the pad does
     * (user 2026-10-28): a click outside it gives them back to the game;
     * the mouse stays free for the menu. */
    /* The console keeps the keys, though the pad is the game's, until a click
     * outside it: then the keys and the mouse are the game's, as with no menu. */
    const bool menu_keys = s_pad_menu || console_typing() || s_want_open == MENU_CHAT;
    /* Mouse in menus (to-do 40): the game's own menus take the mouse; first,
     * so its message reaches the window before the toolkit's keys-only one. */
    const bool mm_draw = menu_mouse_frame(w, h, s_want_open != 0 || s_paused
                                                || photo_active() || photo_frozen()
                                                || precompile_on()) != 0;
    xbox_KbmSetActive(!s_paused && (!s_want_open || !menu_keys));
    xbox_KbmSetKeysOnly((s_want_open != 0 && !console_free()) || menu_mouse_on());
    InterlockedExchange(&s_keys_to_game, s_want_open && s_open && !menu_keys);
    /* The photo first: the picture as it is, before any text of ours. */
    mp_options_overlay_tick();      /* to-do 375: F2's rows for the multiplayer Options pages */
    qo_overlay_tick();              /* to-do 376: Quick Options' settings (the pause's own rows) */
    photo_shot_tick(dev, ctx, rtv, w, h);
    /* A console shot (to-do 167) likewise. */
    if (s_dev_want && InterlockedExchange(&s_dev_want, 0))
        take_dev_shot(dev, ctx, rtv);
    /* Report Bug's picture likewise (F10 or F2's button asked for it). */
    if (s_report_shot_want && InterlockedExchange(&s_report_shot_want, 0))
        report_grab(dev, ctx, rtv);
    /* The photo panel goes with photo mode. */
    if (s_want_open == MENU_PHOTO && !photo_active())
        InterlockedCompareExchange(&s_want_open, MENU_NONE, MENU_PHOTO);
    if (!s_want_open && s_open)
        close_menu();
    /* A pre-compile pass: its screen only, nothing remembered. */
    const bool precompiling = precompile_on() != 0;
    if ((!s_want_open || console_free()) && !precompiling)
        pad_opens_menu();
    prompt_set_poll();                  /* the button pictures of the controller used last (to-do 292) */
    if (!precompiling)
        remember_game_window();
    ring = conker_SkipRing();
    cover = conker_SkipCover();
    {
        float load = conker_LoadCover();    /* loading_screen = off */
        if (load > cover)
            cover = load;
    }
    const bool warped = conker_Warped() != 0
                        && strcmp(settings_get("warp_note"), "0") != 0;
    /* The Pub Menu's Interact prompt (to-do 296): the key is the game's own (recomp_manual.c
     * pubp_*, drawn with the board's title in the room); the controller's X is ours, at
     * the place it projects (round 5). */
    float pubx_x = 0.0f, pubx_y = 0.0f, pubx_r = 0.0f, pubx_a = 0.0f;
    const bool pub_x = !photo_active() && !precompiling
                       && conker_PubPromptX(&pubx_x, &pubx_y, &pubx_r, &pubx_a) != 0;
    /* RECOMP_INPUT_DISPLAY=1 turns it on for script runs. */
    static const char *pad_env = getenv("RECOMP_INPUT_DISPLAY");
    const bool pad_shown = (strcmp(settings_get("input_display"), "0") != 0
                            || (pad_env && *pad_env == '1'))
                           && !photo_active() && !precompiling;
    /* RECOMP_SPEEDRUN_TIMER=1 turns it on for script runs. */
    static const char *sr_env = getenv("RECOMP_SPEEDRUN_TIMER");
    const bool sr_shown = (strcmp(settings_get("speedrun_timer"), "0") != 0
                           || (sr_env && *sr_env == '1'))
                          && !photo_active() && !precompiling;   /* (hidden under the cheat menu while
                          that was in its top right corner, to-do 355; at the top left since 2026-12-05) */
    /* The boss rush's timer (to-do 341; game_page_hud draws it). */
    char br_time[32];
    const bool br_timer = !precompiling && boss_rush_timer_text(br_time, sizeof br_time) != 0;
    /* to-do 66 (multiplayer branch): the lobby's room code line */
    const bool online_line = online_overlay_wanted() != 0;
    /* The Weapon Selector's wheel (to-do 192; weapon_wheel_draw). */
    int wheel_hot, wheel_pick;
    float wheel_fade;
    const bool wheel = !precompiling && !photo_active()
                       && weapon_wheel_view(&wheel_hot, &wheel_pick, &wheel_fade) != 0;
    /* To-do 416: G held in a match, our grenade picker (grenade_picker_draw). */
    MpGrenadePick gpick;
    const bool gpick_up = !precompiling && !photo_active() && mp_keys_gpick_view(&gpick) != 0;
    /* To-do 429: the microphone is open, its letter. */
    int voice_heard = 0;
    const int voice_ch = precompiling ? 0 : voice_mark(&voice_heard);
    /* To-do 465: Free for All's and Gun Game's score line. */
    const bool score_up = !precompiling && !photo_active() && score_line_up() != 0;
    const bool juke_strip = !precompiling && !photo_active() && jukebox_strip_up() != 0;    /* to-do 518 */
    const bool splotch = !precompiling && menu_mouse_splotch_up() != 0;     /* to-do 545 */
    /* To-do 510: the awards on the results screen, a killing spree's big message. */
    const bool awards_up = !precompiling && !photo_active() && match_awards_up() != 0;
    /* To-do 428: text chat's last lines. */
    const bool chat_lines = !precompiling && !photo_active() && s_want_open != MENU_CHAT && text_chat_up() != 0;
    /* To-do 430: a vote's line (and the map vote's panel). */
    const bool votes_shown = !precompiling && !photo_active() && votes_draw_up() != 0;
    VoicePerson talkers[4];
    const int ntalkers = precompiling ? 0 : voice_talkers(talkers);
    /* To-do 474: the console's spawns, its panel. */
    static SpawnTourView tour;
    const bool tour_up = !precompiling && !photo_active() && spawn_tour_view(&tour) != 0;
    /* To-do 492: the autosave icon. */
    const float save_a = precompiling || photo_active() ? 0.0f : save_icon_alpha();
    float air_left = 0.0f, air_anchor = 1.0f, air_shape = 0.0f;
    const bool air = !precompiling && !photo_active() && air_bar_now(&air_left, &air_anchor, &air_shape);
    if (!s_want_open && !s_paused && !s_fps && !photo_frozen() && ring <= 0.0f && save_a <= 0.0f && !air
        && cover <= 0.0f && !precompiling && !warped && !pad_shown && !sr_shown && !voice_ch && !ntalkers
        && !mm_draw && !pub_x && !br_timer && !online_line && !wheel && !gpick_up && !tour_up && !score_up && !juke_strip && !awards_up
        && !chat_lines && !votes_shown && !splotch && !wireframe_overlay_get() && !id_tool_get())
        return 0;
    if (!s_ready) {
        if (!init_imgui(dev, ctx, h)) {
            /* Leave F1, F2 and F4 dead rather than holding the game with
             * no menu. */
            xbox_SetGpuOverlay(NULL);
            xbox_SetWindowMessageHook(NULL);
            InterlockedExchange(&s_want_open, 0);
            InterlockedExchange(&s_want_pause, 0);
            InterlockedExchange(&s_want_fps, 0);
            follow_pause();
            return 0;
        }
        s_ready = true;
        QueryPerformanceCounter(&s_last_frame);
    }
    /* A new render resolution reached the back buffer: text and spacing
     * to the new height, the menu window back to its place. */
    if (h != s_style_h) {
        set_style(h);
        s_replace[MENU_SETTINGS] = s_replace[MENU_CONTROLS]
            = s_replace[MENU_PHOTO] = s_replace[MENU_DEBUG]
            = s_replace[MENU_CONSOLE] = true;
    }
    if (s_want_open && !s_open)
        open_menu();
    else if (s_open && s_want_open != s_menu)
        switch_menu();

    ImGuiIO &io = ImGui::GetIO();
    /* The console's edges can be dragged, not the other windows' (their
     * corner grip only, as before). */
    io.ConfigWindowsResizeFromEdges = s_open && s_menu == MENU_CONSOLE;
    /* ~ took the keys back from the game: what ImGui last saw is old. */
    if (InterlockedExchange(&s_console_refocus, 0) && s_open) {
        io.ClearInputKeys();
        io.ClearInputMouse();
    }
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    io.DeltaTime = (float)(now.QuadPart - s_last_frame.QuadPart)
                 / (float)freq.QuadPart;
    if (io.DeltaTime <= 0.0f || io.DeltaTime > 0.25f)
        io.DeltaTime = 1.0f / 60.0f;
    s_last_frame = now;
    io.DisplaySize = ImVec2((float)w, (float)h);

    if (s_open) {
        drain_events(&close);
        feed_pad(&close);
        /* Report Bug's window stays while its report is being written. */
        if (close && s_menu == MENU_REPORT && s_report_busy)
            close = false;
        if (close) {
            close_menu();
            if (!s_paused && !s_fps && !photo_frozen() && ring <= 0.0f
                && cover <= 0.0f && !warped && !mm_draw && !pub_x && !online_line && !wheel && !text_chat_up())
                return 0;
            close = false;
        }
    }

    ui_text_frame();
    focus_log_begin();
    ImGui_ImplDX11_NewFrame();
    ImGui::NewFrame();
    s_popup_open = false;
    s_fps_bottom = 0.0f;
    if (s_fps >= 2 && settings_debug())
        mem_tick(dev);
    if (s_fps)
        fps_label(h);
    if (warped)
        warp_note(w, h);
    if (pub_x && !s_want_open)
        pub_x_prompt(dev, w, h, pubx_x, pubx_y, pubx_r, pubx_a);
    if (pad_shown)
        input_display(w, h);
    if (sr_shown)
        speedrun_label(w, h);
    if (tour_up)
        spawn_tour_panel(w, h, &tour);
    /* After a skip of ours: black until what follows draws (recomp_manual.c
     * conker_SkipCover); under any menu. */
    if (cover > 0.0f)
        ImGui::GetBackgroundDrawList()->AddRectFilled(
            ImVec2(0.0f, 0.0f), ImVec2((float)w, (float)h),
            IM_COL32(0, 0, 0, (int)(cover * 255.0f)));
    /* The quick match's start (to-do 240): one line on its cover. */
    if (cover > 0.0f && conker_QuickMatchStarting()) {
        const char *qm = T("Starting a quick match...");
        const ImVec2 ts = ImGui::CalcTextSize(qm);
        ImGui::GetBackgroundDrawList()->AddText(
            ImVec2((w - ts.x) * 0.5f, h * 0.5f - ts.y * 0.5f),
            IM_COL32(255, 255, 255, (int)(cover * 255.0f)), qm);
    }
    if (ring > 0.0f)
        skip_ring(w, h, ring);
    if (air)
        air_bar(w, h, air_left, air_anchor, air_shape);
    if (save_a > 0.0f)
        save_icon(w, h, save_a, ring > 0.0f);
    if (splotch)
        menu_mouse_splotch_draw(w, h);
    if (mm_draw)
        menu_mouse_draw(w, h);
    if (precompiling) {
        precompile_pad_stop();
        precompile_screen(w, h);
    }
    if (!(s_open && s_menu == MENU_GAME))
        game_page_hud(dev, w, h);       /* to-do 341: the boss rush's timer */
    if (wheel && !(s_open && s_menu == MENU_GAME))
        weapon_wheel_draw(dev, w, h);   /* to-do 192: the Weapon Selector's wheel */
    if (score_up && !(s_open && s_menu == MENU_GAME))
        score_line_draw(dev, w, h);     /* to-do 465 */
    if (juke_strip && !(s_open && s_menu == MENU_GAME))
        jukebox_strip_draw(dev, w, h);  /* to-do 518 */
    if (chat_lines && !(s_open && s_menu == MENU_GAME))
        text_chat_draw(dev, w, h);      /* to-do 428 */
    if (awards_up && !(s_open && s_menu == MENU_GAME))
        match_awards_draw(dev, w, h);   /* to-do 510 */
    if (votes_shown && !(s_open && s_menu == MENU_GAME))
        votes_draw(dev, w, h);          /* to-do 430 */
    if (voice_ch)
        voice_letter(w, h, voice_ch, voice_heard);
    if (ntalkers)
        voice_talkers_draw(w, h, talkers, ntalkers);
    if (gpick_up && !(s_open && s_menu == MENU_GAME))
        grenade_picker_draw(dev, w, h); /* to-do 416: G's grenade picker */
    if (s_open && s_menu == MENU_PHOTO)
        build_photo(w, h, &close);
    else if (s_open && s_menu == MENU_REPORT)
        build_report(w, h, &close);
    else if (s_open && s_menu == MENU_DEBUG)
        build_debug(w, h, &close);
    else if (s_open && s_menu == MENU_CONSOLE)
        build_console(w, h);
    else if (s_open && s_menu == MENU_CHAT) {
        s_item_active = false;          /* Esc is the box's (an older menu's field may have left it on) */
        if (!text_chat_box(dev, w, h))  /* to-do 428: sent, or no longer in the game */
            close = true;
    }
    else if (s_open && s_menu == MENU_QUIT) {
        /* The question alone; its No (or Esc / B) closes it all. From the main menu the
         * game draws it (to-do 298). */
        if (s_quit_game)
            ask_quit_game(w, h);
        else
            ask_quit();
        if (!s_ask_quit)
            close = true;
    } else if (s_open && s_menu == MENU_GAME) {
        /* A game-style page (to-dos 320-322): B and Esc are the page's. */
        s_popup_open = true;
        if (!game_page_frame(dev, w, h))
            close = true;
    } else if (s_open)
        s_menu == MENU_CONTROLS ? build_controls(w, h, &close)
                                : build_menu(w, h, &close);
    else if ((s_paused || photo_frozen()) && !photo_freecam())
        pause_label(h, photo_active() != 0);
    if (!s_open || s_menu == MENU_CHAT)
        online_overlay_frame(dev, w, h);    /* to-do 66: the lobby's room code line (multiplayer branch) */
    /* A click outside the menu takes its focus (ImGui's own rule), and the
     * pad goes with it. The quit question and Report Bug's window keep the
     * pad: they want an answer (the quit modal is not "focused" on its
     * first frame), and the game is frozen under the report. */
    if (s_open)
        pad_to_menu(s_menu != MENU_CONSOLE && s_menu != MENU_CHAT
                    && (s_menu == MENU_QUIT || s_menu == MENU_REPORT
                        || s_menu == MENU_GAME
                        || ImGui::IsWindowFocused(ImGuiFocusedFlags_AnyWindow)));
    if (id_tool_get() && (!photo_active() || photo_freecam()))
        id_tool_draw((float)w, (float)h);
    if (wireframe_overlay_get() && !photo_active())
        wireframe_overlay_draw((float)w, (float)h);
    ImGui::Render();
    focus_log_end();

    /* The back end does not touch the render targets; we put back ours.
     * With HDR output (to-do 239) the toolkit gives a target of its own,
     * SDR, laid over the HDR picture at the paper white; rtv then holds
     * the SDR picture (for photos, above). */
    ID3D11RenderTargetView *ui_rtv = (ID3D11RenderTargetView *)xbox_GpuOverlayTarget();
    if (!ui_rtv)
        ui_rtv = rtv;
    ctx->OMGetRenderTargets(1, &old_rtv, &old_dsv);
    ctx->OMSetRenderTargets(1, &ui_rtv, NULL);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    ctx->OMSetRenderTargets(1, &old_rtv, old_dsv);
    if (old_rtv)
        old_rtv->Release();
    if (old_dsv)
        old_dsv->Release();

    /* A close from the menu's button: this frame still shows the menu; the
     * next present does not. */
    if (close)
        close_menu();
    return s_paused ? 1 : 0;
}

/* Right click on the main menu's boards (menu_mouse.cpp): the quit question,
 * as Esc and B there. */
extern "C" void overlay_open_quit(void)
{
    if (InterlockedCompareExchange(&s_want_open, MENU_QUIT, MENU_NONE) == MENU_NONE)
        fprintf(stderr, "[OVERLAY] the main menu (a right click or the Exit board): quit "
                "question\n");
}

/* Start (the game's, after the controller binds) in the Pub Menu's walk (to-do
 * 296, user 2026-11-28): the quit question straight away. From pad_filter, which
 * holds that Start back from the game; B there stays his. Game thread. */
extern "C" void overlay_pub_quit(void)
{
    if (!s_want_pause && !photo_active()
        && InterlockedCompareExchange(&s_want_open, MENU_QUIT, MENU_NONE) == MENU_NONE)
        fprintf(stderr, "[OVERLAY] Start in the Pub Menu: quit question\n");
}

/* No menu of ours is up, the game isn't held and photo mode is off: the cheat
 * unlock code may listen (cheats.c). Any thread. */
extern "C" int overlay_cheat_keys_free(void)
{
    return !s_want_open && !s_want_pause && !photo_active();
}

/* Noclip and freecam read the pad and keys themselves: not while a menu holds them. */
/* Timescale 0 (recomp_manual.c): the pause key's freeze. */
extern "C" void overlay_timescale_pause(int on)
{
    want_pause(on != 0);
}

extern "C" int overlay_fly_input_free(void)
{
    return !s_pad_menu && !menu_typing() && (!photo_active() || photo_freecam_game());
}

/* After a warp (SPEC 10.3): nothing saves until the main menu. Bottom right, out
 * of the way (user 2026-11-08), and the Debug menu can turn it off (warp_note);
 * no photo gets it, photos are taken before anything of ours draws. */
static void warp_note(unsigned w, unsigned h)
{
    const float m = h * 0.015f;

    ImGui::SetNextWindowPos(ImVec2((float)w - m, (float)h - m), ImGuiCond_Always,
                            ImVec2(1.0f, 1.0f));
    ImGui::SetNextWindowBgAlpha(0.45f);
    ImGui::Begin("##warped", NULL,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs
                 | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove
                 | ImGuiWindowFlags_NoFocusOnAppearing
                 | ImGuiWindowFlags_NoSavedSettings
                 | ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::TextUnformatted("Warped: nothing is saved until the main menu");
    ImGui::End();
}

/* The Pub Menu's controller prompt (to-do 296 round 5, the user 2026-11-29: "the art from
 * the game, as the cheats prompt in the pause screen"): the game's X button picture, the
 * sharp X_BUTT PNG the "Sharper Text and Buttons" step made in <save>\assets\sharp, read
 * once with WIC. The game can't draw it there itself (its X_BUTT texture isn't loaded on
 * the main menu). Halved on the CPU down to 16 pixels (ImGui's sampler has no mips): each
 * draw takes the smallest level at least as wide as the X on the screen. A soft warm halo
 * in the button's shape (its alpha blurred) pulses with the size, and it fades with the
 * title (the user's pick over a plain, steady X, 2026-11-29); recomp_manual.c drifts its
 * place as the title's letters drift. No PNG: a blue circle with an X. */
#define PUBX_LEVELS 4
static ID3D11Device *s_pubx_dev;
static ID3D11ShaderResourceView *s_pubx_tex[PUBX_LEVELS], *s_pubx_halo[PUBX_LEVELS];
static UINT s_pubx_w[PUBX_LEVELS], s_pubx_hw[PUBX_LEVELS];
static int s_pubx_state;                /* 0 not read yet, 1 read, -1 none (the circle) */

struct PubxRead {
    wchar_t path[MAX_PATH];
    BYTE *rgba;
    UINT w, h;
    HRESULT hr;
};

#ifndef _WIN32
/* Native Linux (N3.10): SDL_LoadPNG instead of WIC (winui_posix.cpp). */
static DWORD WINAPI pubx_read(void *arg)
{
    PubxRead *j = (PubxRead *)arg;
    char p[MAX_PATH * 4];
    j->rgba = conker_wpath_utf8(j->path, p, sizeof p) ? conker_png_read_rgba(p, &j->w, &j->h)
                                                     : NULL;
    j->hr = j->rgba ? S_OK : E_FAIL;
    if (j->rgba && (j->w < 8 || j->h < 8 || j->w > 1024 || j->h > 1024)) {
        free(j->rgba);
        j->rgba = NULL;
        j->hr = E_FAIL;
    }
    return 0;
}
#else
static DWORD WINAPI pubx_read(void *arg)
{
    PubxRead *j = (PubxRead *)arg;
    HRESULT com = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    IWICImagingFactory *fac = NULL;
    IWICBitmapDecoder *dec = NULL;
    IWICBitmapFrameDecode *fr = NULL;
    IWICFormatConverter *cv = NULL;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&fac));

    if (SUCCEEDED(hr))
        hr = fac->CreateDecoderFromFilename(j->path, NULL, GENERIC_READ,
                                            WICDecodeMetadataCacheOnDemand, &dec);
    if (SUCCEEDED(hr))
        hr = dec->GetFrame(0, &fr);
    if (SUCCEEDED(hr))
        hr = fac->CreateFormatConverter(&cv);
    if (SUCCEEDED(hr))
        hr = cv->Initialize(fr, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, NULL,
                            0.0, WICBitmapPaletteTypeCustom);
    if (SUCCEEDED(hr))
        hr = cv->GetSize(&j->w, &j->h);
    if (SUCCEEDED(hr) && (j->w < 8 || j->h < 8 || j->w > 1024 || j->h > 1024))
        hr = E_FAIL;
    if (SUCCEEDED(hr)) {
        j->rgba = (BYTE *)malloc((size_t)j->w * j->h * 4);
        hr = j->rgba ? cv->CopyPixels(NULL, j->w * 4, j->w * j->h * 4, j->rgba) : E_OUTOFMEMORY;
    }
    release(cv);
    release(fr);
    release(dec);
    release(fac);
    if (SUCCEEDED(com))
        CoUninitialize();
    j->hr = hr;
    return 0;
}
#endif

static ID3D11ShaderResourceView *pubx_srv(ID3D11Device *dev, const BYTE *rgba, UINT w, UINT h)
{
    D3D11_TEXTURE2D_DESC d = {};
    D3D11_SUBRESOURCE_DATA s = {};
    ID3D11Texture2D *t = NULL;
    ID3D11ShaderResourceView *v = NULL;

    d.Width = w;
    d.Height = h;
    d.MipLevels = 1;
    d.ArraySize = 1;
    d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.Usage = D3D11_USAGE_IMMUTABLE;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    s.pSysMem = rgba;
    s.SysMemPitch = w * 4;
    if (SUCCEEDED(dev->CreateTexture2D(&d, &s, &t))) {
        dev->CreateShaderResourceView(t, NULL, &v);
        t->Release();
    }
    return v;
}

/* RGBA (w x h) halved in place into (w/2 x h/2): colour weighted by alpha. */
static void pubx_halve(BYTE *p, UINT w, UINT h)
{
    const UINT w2 = w / 2, h2 = h / 2;
    for (UINT y = 0; y < h2; y++)
        for (UINT x = 0; x < w2; x++) {
            unsigned sa = 0, sc[3] = { 0, 0, 0 };
            for (UINT k = 0; k < 4; k++) {
                const BYTE *q = p + ((size_t)(2 * y + k / 2) * w + 2 * x + k % 2) * 4;
                sa += q[3];
                for (int c = 0; c < 3; c++)
                    sc[c] += (unsigned)q[c] * q[3];
            }
            BYTE *o = p + ((size_t)y * w2 + x) * 4;
            for (int c = 0; c < 3; c++)
                o[c] = (BYTE)(sa ? (sc[c] + sa / 2) / sa : 0);
            o[3] = (BYTE)((sa + 2) / 4);
        }
}

/* One pass of a box blur (radius r) over a w x h plane, along x (dx 1) or y. */
static void pubx_box(float *v, float *tmp, int w, int h, int r, bool along_x)
{
    const int n = along_x ? w : h, lines = along_x ? h : w;
    for (int l = 0; l < lines; l++) {
        for (int i = 0; i < n; i++) {
            float s = 0.0f;
            for (int k = -r; k <= r; k++) {
                const int j = i + k;
                if (j >= 0 && j < n)
                    s += along_x ? v[l * w + j] : v[j * w + l];
            }
            tmp[i] = s / (float)(2 * r + 1);
        }
        for (int i = 0; i < n; i++)
            (along_x ? v[l * w + i] : v[i * w + l]) = tmp[i];
    }
}

static void pubx_free(void)
{
    for (int i = 0; i < PUBX_LEVELS; i++) {
        release(s_pubx_tex[i]);
        release(s_pubx_halo[i]);
    }
    s_pubx_dev = NULL;
    s_pubx_state = 0;
}

static void pubx_load(ID3D11Device *dev)
{
    char dir[MAX_PATH * 2], pat[MAX_PATH * 2];
    WIN32_FIND_DATAA fd;
    HANDLE f;
    PubxRead j = {};
    int made = 0;

    s_pubx_dev = dev;
    s_pubx_state = -1;
    /* the X of the button set that shows (the controller used last, or the player's pick: prompt_set.c), else
     * the sharper set's */
    if (prompt_set_file("7769E76DF4A39526_X_BUTT", pat, sizeof pat)) {
        for (char *q = pat; *q; q++)
            if (*q == '/')
                *q = '\\';
        snprintf(fd.cFileName, sizeof fd.cFileName, "%s", "X_BUTT.png");
    } else {
        snprintf(dir, sizeof dir, "%s\\assets\\sharp", settings_save_dir());
        snprintf(pat, sizeof pat, "%s\\*_X_BUTT.png", dir);
        f = FindFirstFileA(pat, &fd);
        if (f == INVALID_HANDLE_VALUE) {
            fprintf(stderr, "[PUBMENU] prompt: no sharp X_BUTT picture in %s (the circle instead)\n",
                    dir);
            return;
        }
        FindClose(f);
        snprintf(pat, sizeof pat, "%s\\%s", dir, fd.cFileName);
    }
    if (!MultiByteToWideChar(CP_ACP, 0, pat, -1, j.path, MAX_PATH))
        return;
    HANDLE th = CreateThread(NULL, 0, pubx_read, &j, 0, NULL);
    if (!th)
        return;
    WaitForSingleObject(th, 5000);
    CloseHandle(th);
    if (FAILED(j.hr) || !j.rgba) {
        fprintf(stderr, "[PUBMENU] prompt: %s could not be read (0x%08lX)\n", fd.cFileName,
                (unsigned long)j.hr);
        free(j.rgba);
        return;
    }
    {
        /* The halo: the button's alpha in a canvas a quarter wider on each side, blurred
         * (three box passes ~ a Gaussian), white. */
        const int w = (int)j.w, h = (int)j.h, pad = w / 4, cw = w + 2 * pad, ch = h + 2 * pad;
        const int br = pad / 3 > 1 ? pad / 3 : 1;
        float *a = (float *)calloc((size_t)cw * ch, sizeof(float));
        float *tmp = (float *)malloc(sizeof(float) * (size_t)(cw > ch ? cw : ch));
        BYTE *halo = (BYTE *)malloc((size_t)cw * ch * 4);
        if (a && tmp && halo) {
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++)
                    a[(y + pad) * cw + x + pad] = j.rgba[((size_t)y * w + x) * 4 + 3] / 255.0f;
            for (int p = 0; p < 3; p++) {
                pubx_box(a, tmp, cw, ch, br, true);
                pubx_box(a, tmp, cw, ch, br, false);
            }
            for (int i = 0; i < cw * ch; i++) {
                const float v = a[i] * 2.0f;
                halo[i * 4 + 0] = halo[i * 4 + 1] = halo[i * 4 + 2] = 255;
                halo[i * 4 + 3] = (BYTE)(v >= 1.0f ? 255 : (int)(v * 255.0f + 0.5f));
            }
            UINT lw = (UINT)w, lh = (UINT)h, hw = (UINT)cw, hh = (UINT)ch;
            for (int i = 0; i < PUBX_LEVELS && lw >= 16 && hw >= 16; i++) {
                if (i) {
                    pubx_halve(j.rgba, lw, lh);
                    pubx_halve(halo, hw, hh);
                    lw /= 2; lh /= 2; hw /= 2; hh /= 2;
                }
                s_pubx_tex[i] = pubx_srv(dev, j.rgba, lw, lh);
                s_pubx_halo[i] = pubx_srv(dev, halo, hw, hh);
                s_pubx_w[i] = lw;
                s_pubx_hw[i] = hw;
                made += s_pubx_tex[i] && s_pubx_halo[i];
            }
        }
        free(a);
        free(tmp);
        free(halo);
    }
    free(j.rgba);
    if (made && s_pubx_tex[0]) {
        s_pubx_state = 1;
        fprintf(stderr, "[PUBMENU] prompt: the X from %s (%ux%u, %d sizes)\n", fd.cFileName,
                j.w, j.h, made);
    }
}

static void pub_x_prompt(ID3D11Device *dev, unsigned w, unsigned h, float x, float y, float r,
                         float a)
{
    ImDrawList *dl = ImGui::GetBackgroundDrawList();
    const float half = (float)h * 0.5f;
    float cx = (float)w * 0.5f + x * half, cy = half - y * half, rad = r * half;
    float pulse;

    {
        static int gen = -1;            /* another button set shows (prompt_set.c): its X read again */
        const int now = prompt_set_generation();
        if (dev != s_pubx_dev || now != gen)
            pubx_free();
        gen = now;
    }
    if (!s_pubx_state)
        pubx_load(dev);
    if (rad < 2.0f || cx < -rad || cy < -rad || cx > (float)w + rad || cy > (float)h + rad)
        return;
    a = a < 0.0f ? 0.0f : a > 1.0f ? 1.0f : a;
    /* in and out about every 1.4 s, the size with it */
    pulse = 0.5f + 0.5f * sinf((float)ImGui::GetTime() * 6.2831853f / 1.4f);
    rad *= 1.0f + 0.06f * (pulse - 0.5f);
    if (s_pubx_state > 0) {
        int lv = 0;
        for (int i = 0; i < PUBX_LEVELS && s_pubx_tex[i]; i++)
            if ((float)s_pubx_w[i] >= rad * 2.0f)
                lv = i;
        if (s_pubx_halo[lv]) {
            const float hr = rad * (float)s_pubx_hw[lv] / (float)s_pubx_w[lv] * 1.25f;
            const int ha = (int)(255.0f * a * (0.45f + 0.5f * pulse));
            dl->AddImage((ImTextureID)(intptr_t)s_pubx_halo[lv], ImVec2(cx - hr, cy - hr),
                         ImVec2(cx + hr, cy + hr), ImVec2(0, 0), ImVec2(1, 1),
                         IM_COL32(255, 226, 160, ha));
        }
        dl->AddImage((ImTextureID)(intptr_t)s_pubx_tex[lv], ImVec2(cx - rad, cy - rad),
                     ImVec2(cx + rad, cy + rad), ImVec2(0, 0), ImVec2(1, 1),
                     IM_COL32(255, 255, 255, (int)(255.0f * a)));
        return;
    }
    {                                   /* no picture: round 4's circle */
        ImFont *f = ImGui::GetFont();
        const float rr = rad * 0.9f, fs = rr * 1.35f;
        const ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, 0.0f, "X");
        const int al = (int)(255.0f * a);
        dl->AddCircleFilled(ImVec2(cx, cy), rr * 1.35f,
                            IM_COL32(255, 226, 160, (int)(al * (0.15f + 0.25f * pulse))), 32);
        dl->AddCircleFilled(ImVec2(cx, cy + rr * 0.08f), rr * 1.04f, IM_COL32(0, 0, 0, al * 120 / 255),
                            32);
        dl->AddCircleFilled(ImVec2(cx, cy), rr, IM_COL32(52, 115, 214, al * 240 / 255), 32);
        dl->AddCircle(ImVec2(cx, cy), rr, IM_COL32(255, 255, 255, al * 110 / 255), 32, rr * 0.08f);
        dl->AddText(f, fs, ImVec2(cx - ts.x * 0.5f, cy - ts.y * 0.5f), IM_COL32(255, 255, 255, al),
                    "X");
    }
}

/* Key binds and autoexec.txt (to-do 157, --debug), on the executor (console_run's
 * thread). autoexec.txt in the save folder runs once, 2 s after the main menu is
 * first up; # or ; starts a comment line. */
extern "C" void overlay_binds_changed(void)
{
    InterlockedExchange(&s_binds_dirty, 1);
}

static void binds_frame(void)
{
    static ULONGLONG menu_at;
    static bool autoexec_done;
    LONG hit;

    if (InterlockedExchange(&s_binds_dirty, 0)) {
        LONG n = 0;
        for (int i = 0; i < settings_bind_count() && n < MAX_BIND_VK; i++) {
            int vk = controls_parse_key(settings_bind_key(i));
            if (vk > 0)
                InterlockedExchange(&s_bind_vk[n++], vk);
        }
        InterlockedExchange(&s_bind_n, n);
    }
    hit = InterlockedExchange(&s_bind_hit, 0);
    if (hit > 0) {
        int vk = (int)s_bind_vk[hit - 1];
        for (int i = 0; i < settings_bind_count(); i++)
            if (controls_parse_key(settings_bind_key(i)) == vk) {
                console_run(settings_bind_command(i));
                break;
            }
    }
    if (!autoexec_done && conker_Level() == 0x1D) {
        if (!menu_at)
            menu_at = GetTickCount64();
        else if (GetTickCount64() - menu_at >= 2000) {
            char path[MAX_PATH], line[256];
            FILE *f;
            autoexec_done = true;
            snprintf(path, sizeof path, "%s\\autoexec.txt", settings_save_dir());
            if (!fopen_s(&f, path, "r") && f) {
                fprintf(stderr, "[CONSOLE] running %s\n", path);
                while (fgets(line, sizeof line, f)) {
                    char *e = line + strlen(line);
                    while (e > line && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' '))
                        *--e = '\0';
                    if (line[0] && line[0] != '#' && line[0] != ';')
                        console_run(line);
                }
                fclose(f);
            }
        }
    }
}

/* Frames shown a second for the console's state (to-do 169): counted always
 * (F1's counter only while it shows), held presents left out, a second at a
 * time; 0 when none came in the last two seconds. */
static volatile LONG s_state_fps10;     /* fps x 10 */
static volatile LONG64 s_state_fps_at;  /* GetTickCount64 of that */

static void state_fps_tick(bool fresh)
{
    static ULONGLONG t0;
    static unsigned n;
    ULONGLONG now = GetTickCount64();

    if (!fresh)
        return;
    if (!t0 || now - t0 > 3000) {
        t0 = now;
        n = 0;
        return;
    }
    n++;
    if (now - t0 >= 1000) {
        InterlockedExchange(&s_state_fps10, (LONG)(n * 10000.0 / (double)(now - t0) + 0.5));
        InterlockedExchange64(&s_state_fps_at, (LONG64)now);
        t0 = now;
        n = 0;
    }
}

extern "C" double overlay_fps_now(void)
{
    if (GetTickCount64() - (ULONGLONG)s_state_fps_at > 2000)
        return 0.0;
    return s_state_fps10 / 10.0;
}

/* The back end's overlay hook: once per present, held ones too, executor
 * thread. Only this hook holds the flip, so a call after one that held is
 * the same frame again, not a present of the game's. */
static int overlay_frame(void *dev, void *ctx, void *rtv, unsigned w,
                         unsigned h)
{
    InterlockedExchange64(&s_last_present, (LONG64)GetTickCount64());
    cheats_poll();
    weapon_select_poll();       /* to-do 192: a wheel pick into settings.ini */
    if (settings_debug()) {
        binds_frame();
        if (s_mark_hit && InterlockedExchange(&s_mark_hit, 0))
            console_run("mark");
    }
    /* To-do 405: in an online game whose host's Debug leaves this copy out, --debug reads as off, but the console's
     * frame still runs for a --debug copy so its command pipe answers (each command refused, with a reply): a client
     * waiting on the pipe would otherwise hang. */
    if (settings_debug_launch())
        console_frame();
    follow_fps();
    fps_tick(!s_held);
    state_fps_tick(!s_held);
    s_held = overlay_draw(dev, ctx, rtv, w, h) != 0;
    return s_held ? 1 : 0;
}

void overlay_init(void)
{
    InitializeCriticalSection(&s_lock);
    s_last_present = (LONG64)GetTickCount64();
    s_want_fps = settings_get("fps_counter")[0] - '0';
    xbox_SetWindowMessageHook(window_hook);
    xbox_SetGpuOverlay(overlay_frame);
}

/* --dump-settings (SPEC 9.2): the F2 and F3 menus as the launcher shows
 * them, as JSON to f: every settings.ini option ("options"), F2's entries
 * in order ("menu"), F3's ("controls": every tab in turn, "tab" entries
 * between them) and every key name with the label F3 shows ("keys"). The
 * menus are built once in an ImGui context of its own with no window or
 * renderer, at the defaults (settings_use_defaults) and without --debug, so
 * debug-only entries are left out. */
extern "C" void overlay_dump_settings(FILE *f)
{
    bool close = false;
    bool first = true;

    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = NULL;
    io.DisplaySize = ImVec2(1920.0f, 1080.0f);
    io.DeltaTime = 1.0f / 60.0f;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    ImGui::NewFrame();

    fputs("{\n", f);
    settings_dump_options(f);
    fputs(",\n", f);
    settings_dump_presets(f);
    fputs(",\n  \"menu\": [\n", f);
    /* The launcher stays English (to-do 229, user 2026-11-17). */
    ui_text_english(1);
    s_dump = f;
    s_dump_first = true;
    build_menu(1920, 1080, &close);
    fputs("\n  ],\n  \"controls\": [\n", f);
    s_dump_first = true;
    build_controls(1920, 1080, &close);
    s_dump = NULL;
    fputs("\n  ],\n  \"keys\": [\n", f);
    /* Inputs as controls.h: virtual-key codes, the wheel 256 and 257. */
    for (int input = 0; input <= 257; input++) {
        const char *name = controls_key_name(input);
        if (!name[0])
            continue;
        fprintf(f, "%s    { \"name\": ", first ? "" : ",\n");
        first = false;
        settings_json_string(f, name);
        fputs(", \"label\": ", f);
        settings_json_string(f, controls_key_label(input));
        fputs(" }", f);
    }
    fputs("\n  ]\n}\n", f);
    fflush(f);

    ImGui::EndFrame();
    ImGui::DestroyContext();
}

/* options.h: F2's rows for the game-style pages (to-dos 320-322). Every F2 tab
 * is built in a scratch ImGui context of its own (made once, no window or
 * renderer, as the dump's), with --debug hidden on this thread only, while
 * the row helpers record into s_rows. Overlay thread: the caller may be
 * inside the overlay's own ImGui frame, whose context is put back after. */
extern "C" int options_rows(const OptRow **rows)
{
    static ImGuiContext *scratch;
    ImGuiContext *prev = ImGui::GetCurrentContext();
    bool close = false;

    if (!scratch) {
        scratch = ImGui::CreateContext();
        ImGui::SetCurrentContext(scratch);
        ImGuiIO &io = ImGui::GetIO();
        io.IniFilename = NULL;
        io.LogFilename = NULL;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    }
    ImGui::SetCurrentContext(scratch);
    ImGuiIO &io = ImGui::GetIO();
    io.DisplaySize = ImVec2(1920.0f, 1080.0f);
    io.DeltaTime = 1.0f / 60.0f;
    ImGui::NewFrame();
    ImGui::Begin("##options_rows", NULL, ImGuiWindowFlags_NoSavedSettings);

    s_rows.clear();
    s_row_strs.clear();
    s_row_lists.clear();
    s_collecting = true;
    settings_hide_debug(1);
    for (const MenuTab &t : s_menu_tabs) {
        s_collect_tab = t.name;
        s_collect_section = NULL;
        collect_item(OPT_TAB, t.name, NULL);
        t.body(1920, 1080, &close);
    }
    settings_hide_debug(0);
    s_collecting = false;
    s_collect_tab = s_collect_section = NULL;

    ImGui::End();
    ImGui::EndFrame();
    ImGui::SetCurrentContext(prev);
    *rows = s_rows.data();
    return (int)s_rows.size();
}

extern "C" const OptRow *options_find(const char *key)
{
    for (const OptRow &r : s_rows)
        if (r.key && key && !strcmp(r.key, key))
            return &r;
    return NULL;
}

/* --dump-rows (a check of options_rows against --dump-settings' "menu"; see
 * docs/test-recipes/menus.md): one line per row, tab-separated. */
extern "C" void overlay_dump_rows(FILE *f)
{
    static const char *const kinds[] = { "tab", "section", "checkbox", "choice", "slider",
                                         "group", "note", "line", "presets", "colour" };
    const OptRow *rows;
    int n = options_rows(&rows);
    for (int i = 0; i < n; i++) {
        const OptRow &r = rows[i];
        fprintf(f, "%s\t%s\t%s\t%s\t%s\tgreyed=%d\tnext=%d\tneeds=%s\tparent=%s%s%s",
                kinds[r.kind], r.tab ? r.tab : "", r.section ? r.section : "", r.label,
                r.key ? r.key : "", r.greyed, r.next_start, r.needs ? r.needs : "",
                r.parent ? r.parent : "", r.parent_value ? "=" : "",
                r.parent_value ? r.parent_value : "");
        if (r.kind == OPT_CHOICE || r.kind == OPT_PRESETS)
            for (int v = 0; v < r.count; v++)
                fprintf(f, "\t%s:%s", r.values ? r.values[v] : "", r.names[v]);
        if (r.kind == OPT_SLIDER)
            fprintf(f, "\t%g..%g\t%s\t%s", r.lo, r.hi, r.neutral, r.fmt);
        fputc('\n', f);
    }
    fflush(f);
}

/* --list-pads (SPEC 9.2): the eight controllers the Slots tab can pick,
 * by its values ("1"-"4" Windows' (XInput) controllers, "ps1"-"ps4"
 * PlayStation ones), named as F3 names them, and whether each is
 * connected now. The first look starts SDL's thread, which finds the
 * PlayStation pads a moment later; the second, after the toolkit's
 * one-second rescan, sees them. */
extern "C" void overlay_list_pads(FILE *f)
{
    char name[160];

    controls_pad_connected(0);
    Sleep(1500);
    fputs("{\n  \"pads\": [\n", f);
    for (int pad = 0; pad < CONTROLS_HOST_PADS; pad++) {
        pad_label(pad, name, sizeof(name));
        fprintf(f, "%s    { \"value\": \"%s%d\", \"name\": ", pad ? ",\n" : "",
                pad < CONTROLS_XINPUT_PADS ? "" : "ps",
                pad % CONTROLS_XINPUT_PADS + 1);
        settings_json_string(f, name);
        fprintf(f, ", \"connected\": %s }",
                controls_pad_connected(pad) ? "true" : "false");
    }
    fputs("\n  ]\n}\n", f);
    fflush(f);
}
