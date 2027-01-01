/*
 * The first-time setup (to-do 320; docs/menus-1.0.0.md sections 1, 4 and 7,
 * docs/research/menus-1.0.0/c-live-settings.md). See first_setup.h.
 *
 * Who sees it: a start whose settings.ini says first_setup = new (a new
 * file) or again (the launcher's Set Up Wizard box, or a file written before
 * the line existed: settings_load), behind settings_preview (on since
 * 0.9.0); never while precompiling shaders. RECOMP_FIRST_SETUP=0
 * never (the test kits), 1 at every start. "Welcome back" above the question
 * when first_setup was again or saves\ held a save at the start.
 *
 * The hold (report c section 2): the boot's first call starts the intro movie
 * (sub_001F6D10, boot state 1); with the setup it is not started, and the
 * boot's update (sub_001F6C50, each frame) does only its input and background
 * update (0x0004E020(1), frame_background_update 0x002A37B0: loads, the sound
 * manager's update) until the setup ends, never its press skip (A / B / Start
 * would go straight to the menu). The page opens at once (it needs nothing of
 * the front end); the front end goes on loading underneath (0x0005F5F0(3) ->
 * 0x0005FD30 = bytes left, logged when 0: the later backdrop starts there). At
 * a first start that load includes the hard-disk copies and can take a while,
 * which the movie covers at other starts. A held frame skips the generated
 * body, so the wrapper pops the call's return address itself (its ret): without
 * that the boot's caller ran 4 bytes off each held frame, which crashed the game
 * later, at the Pub Crawl walk's load. When the setup ends the boot goes on as
 * a normal start by the settings now (the user, 2026-12-02: "act like normal
 * game start based on user settings when finished"), on the next frame (never
 * both a held tick and the boot's own update in one frame): the wrapper starts
 * the intro movie unless Skip Intro, then the movie's end (or its press skip)
 * leads to the walk-in, Pub Crawl's walk or the menu as at any start; with Skip
 * Intro that frame goes on into those paths. Skip Intro, Skip Walk In and Pub Crawl are read once at a
 * start (static latches in recomp_manual.c): the setup sets them through
 * conker_SetSkipIntroNow & co while the boot is held, before anything of the
 * walk-in has started. Menu Layout's reader (menu_layout.c menu_layout_on)
 * reads settings_get each time, so a value set in the setup is in place when
 * the main menu's page is first built, after the boot (report c).
 *
 * Uncensored Audio without a restart (user 2026-12-02, decision 2): the four
 * cutscene voice banks the decensor patch replaces are opened once in
 * main_init, before the setup shows, and stay open. While the boot is held
 * the switch changes (decensor_set) and each of the four is unregistered
 * (XACT 0x00402A70 on its handle +0x1C, as the game's own free 0x00035860
 * does) and marked wanted again (+0x20, manager [+0xC] + 1): the sound
 * manager's next update registers it again (0x00017C30 -> 0x00035760), which
 * opens the file anew through the patch's redirect, and the bank is primed
 * (+0x15) a moment later. The hold is released only once all four are primed
 * again (or after BANK_WAIT_MS, logged). Wave bank object (debug_tools.c):
 * +4 path, +0x14 loaded for good, +0x15 primed, +0x18 count, +0x1C handle,
 * +0x20 wanted, +0x21 to free, +0x22 no priming, +0x2C hard-disk copy.
 *
 * Frying pan and milk glass (decision 3): both are carved before the game
 * runs (main.c caff_cache_start, whose cache_feature_on always asks for
 * them), so Updated never waits for them; only a failed carve leaves one
 * out, and then (last resort) Updated sets Both / Milk Fix off, logged.
 *
 * Berri's dance backdrop (report b section 2; docs/menus-1.0.0.md sections
 * 1, 7): at the hold's first frame (the pub level is in; to-do 330: not after
 * the front end's whole load, ~40 s of hard-disk copies for a new player, which
 * goes on underneath; a setup ended before it has loaded waits for it under the
 * black cover), scene 3 of level 0x1D
 * (New Game's opening: her workout in her room) is started in place
 * (cutscene_start 0x0004EC10, as the cutscene viewer does), held black by the
 * front end's screen fade [0x006BCFE8] until our camera is on (from tick
 * BD_CAM_TICK: before that a camera of ours gave a black picture in the
 * research, report b 2.2), then faded in. Our camera: a fixed pose near the
 * user's picture, written every frame at the top of the level's visibility
 * pass (0x00064B00, after the scene's camera; the draw 0x002A3FD0 with the
 * passes again when that pass did not run), its yaw turned with the picture's
 * shape so Berri's spot lands at BD_FRAC of the width (4:3 ... 21:9). Her
 * moves: at the clock step (0x000501F0) her dance runs into one of the scene's
 * other moves (the bend and the hand stand, the stretch and the toe touch) or
 * skips it by the game's own seek ([0x0076F0A8]) to a tick of the dance with
 * the same pose, at random (MV_*; the user, 2026-12-02). Left out while it runs: the scene's speech (its
 * events and ad_mpeg_Start), its subtitles, the game's skip, the cutscene
 * blur, Cutscenes in 4:3 and the F2 cutscene volume (the music follows the
 * Music volume only, the user's answer 7). Music: tune 121 AD_SEQ_berrikid
 * (OldPlaySequence 0x0001FC70), which loops by itself.
 *
 * The end (report b sections 3 and 5; "Bug off", or the last answer): hd_sfx
 * 0619_fx02's first 12,354 samples reversed (the user's WAV, 1.12 s), read
 * from the player's game files, made 48 kHz (windowed sinc), stretched to
 * 1.5 s with its pitch kept (WSOLA; the user picked it, 2026-12-02) and
 * played on the toolkit's mixer at the Other channel's volume (Master on top,
 * as every sound), while setup_backdrop.cpp's black vignette closes from the
 * edges, timed by the sound's play position (black at END_BLACK_S). At full
 * black the game thread ends the scene (no next part, its "seen" bit and
 * last-scene bytes put back), loads the pub's lighting set "Frontend" again
 * (the scene's start loaded "Frontend_Berriroom"), stops tune 121, puts up
 * the skip's black cover (conker_SetupCover) and lets the boot go; the page
 * closes two overlay frames later, so no frame of the scene shows. Opened
 * from the console (no hold): the vignette closes and opens again.
 *
 * Test switches: RECOMP_SETUP_CAM=<file> ("cam x y z pitch frac fov" and
 * "loop start end" lines, read twice a second: tuning), RECOMP_BACKDROP_LOG=1
 * ([BACKDROP] per loop and camera lines).
 *
 * The pages behind "Yeah, alright" (Gameplay Experience, Custom, Gameplay Look,
 * the last page) are setup_pages.c's; it ends the setup through setup_end as
 * "Bug off" does. [SETUP] and [BACKDROP] lines in the log.
 */
#include <math.h>
#include <windows.h>
#include <xinput.h>
#include <share.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "first_setup.h"
#include "settings.h"
#include "options.h"
#include "game_page.h"
#include "ui_text.h"
#include "decensor.h"
#include "addons.h"
#include "precompile.h"
#include "setup_pages.h"
#include "controls.h"

/* Guest code (generated). */
extern void sub_0004E020(void);     /* the pads' read: [esp+4] = 1 */
extern void sub_002A37B0(void);     /* frame_background_update */
extern void sub_0005F5F0(void);     /* [esp+4] = 3: the front end's loader */
extern void sub_0005FD30(void);     /* [esp+4] = it: bytes still to load */
extern void sub_00402A70(void);     /* unregisters a wave bank: eax = &handle */
extern void sub_0004EC10(void);     /* cutscene_start(level, scene, slot, 0, 0) */
extern void sub_000507A0(void);     /* cutscene_end: esi = slot */
extern void sub_0012B260(void);     /* lighting set unload */
extern void sub_0012B1D0(void);     /* lighting_setup_load: esi = name */
extern void sub_0001FC70(void);     /* OldPlaySequence: eax = tune; mgr, old, method */
extern void sub_0001FEB0(void);     /* OldStopSequence: eax = method; mgr, tune */
extern void sub_003FB030(void);     /* a camera's projection build: ecx = camera */
extern void sub_00064A10(void);     /* the level's visibility (eax = viewport) */
extern void sub_00081190(void);     /* characters' visibility */
extern void sub_00068D10(void);     /* scenery's visibility ([esp+4] = 0) */

/* recomp_manual.c: the skip's black cover from now until what follows draws. */
void conker_SetupCover(double min_ms, double out_ms);

/* recomp_manual.c: the start-only switches, set while the boot is held. */
void conker_SetSkipIntroNow(int on);
void conker_SetSkipWalkInNow(int on);
void conker_SetPubCrawlNow(int on);

/* main.c */
const char *conker_GameDir(void);

/* The toolkit's software mixer (xboxrecomp/src/apu/apu.h; speaker_test.c). */
typedef struct {
    volatile int     active;
    volatile int     looping;
    const int16_t   *pcm_data;
    uint32_t         pcm_bytes;
    uint32_t         num_channels;
    uint32_t         sample_rate;
    uint64_t         play_offset;
    float            volume;
} FsMixerVoice;
int  apu_mixer_alloc_voice(void);
void *apu_mixer_get_voice(int slot);
int  apu_mixer_set_position(int slot, uint32_t byte_offset);
void apu_mixer_play(int slot, int looping);
void apu_mixer_stop(int slot);
void apu_mixer_get_state(int slot, uint32_t *byte_offset, int *active, int *looping);

#define SNDMGR        0x00847024u
#define WAVEBANKS     76
#define BANK_WAIT_MS  15000u            /* the four voice banks primed again by then */
#define PAGE_WAIT_MS  30000u            /* the page never drawn by then: let the boot go */

static int va_ok(uint32_t va)
{
    return va >= 0x00010000u && va < 0x84000000u;
}

/* ── State ───────────────────────────────────────────────────────────────── */

enum { PAGE_QUESTION = 0, PAGE_NEXT = 1 };

static int s_wanted;                    /* first_setup_init: the setup runs at this start */
static int s_returning;                 /* "Welcome back" */
static char s_why[96];                  /* why (not) at this start, for the log / state */
static volatile LONG s_hold;            /* the boot is held (game thread) */
static volatile LONG s_active;          /* the setup is up: page shown (or being reopened) */
static volatile LONG s_release;         /* the setup ended: the game thread lets the boot go */
static volatile LONG s_page;            /* PAGE_* (overlay thread) */
static volatile LONG s_fresh;           /* the question starts again (overlay thread) */
static volatile LONGLONG s_drawn_ms;    /* the page's builder ran last (GetTickCount64) */
static volatile LONG s_audio_want = -1; /* Uncensored Audio to switch to while held, -1 none */
static volatile LONG s_ending;          /* the end sound and the vignette (overlay thread) */
static volatile LONG s_exit_ask;        /* the vignette is black: the game thread's turn */
static volatile LONG s_exit_done;       /* scene ended, cover up, the boot let go */
static volatile LONG s_page_hidden;     /* RECOMP_SETUP_CAM "page 0": the backdrop alone (tuning) */

/* ── Who sees it ─────────────────────────────────────────────────────────── */

static int saves_exist(const char *save_dir)
{
    char pattern[MAX_PATH];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    int n = 0;

    if (sprintf_s(pattern, sizeof pattern, "%s\\saves\\*", save_dir) < 0)
        return 0;
    h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && strcmp(fd.cFileName, ".")
            && strcmp(fd.cFileName, ".."))
            n++;
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    return n;
}

void first_setup_init(const char *save_dir)
{
    const char *e = getenv("RECOMP_FIRST_SETUP");
    const char *v = settings_get("first_setup");
    const int saves = saves_exist(save_dir);

    s_returning = (v && !_stricmp(v, "again")) || saves > 0;
    if (precompile_on())
        strcpy_s(s_why, sizeof s_why, "not while precompiling shaders");
    else if (e && *e == '0')
        strcpy_s(s_why, sizeof s_why, "RECOMP_FIRST_SETUP=0");
    else if (e && *e == '1')
        s_wanted = 1, strcpy_s(s_why, sizeof s_why, "RECOMP_FIRST_SETUP=1");
    else if (!settings_preview())
        strcpy_s(s_why, sizeof s_why, "settings_preview off");
    else if (v && !_stricmp(v, "done"))
        strcpy_s(s_why, sizeof s_why, "first_setup = done");
    else
        s_wanted = 1, sprintf_s(s_why, sizeof s_why, "first_setup = %s", v ? v : "?");
    fprintf(stderr, "[SETUP] first-time setup %s at this start (%s); %s player (first_setup %s, "
            "%d save folder(s))\n", s_wanted ? "runs" : "does not run", s_why,
            s_returning ? "a returning" : "a new", v ? v : "?", saves);
}

int first_setup_holding(void)
{
    return s_hold != 0;
}

int first_setup_returning(void)
{
    return s_returning;
}

/* ── The frog ("Bug off"; report b section 4) ───────────────────────────── */

/* hd_sfx\0638_frog: wave 637 of dvddata\Audio\hd_sfx.xwb, 16-bit PCM mono
 * 8,000 Hz, 4,250 bytes. hd_sfx is not registered on the menu (and at a first
 * start is still being copied to the hard disk), so it is read from the game
 * folder, as the speaker test reads the cash register, made 48 kHz (the mixer
 * takes the nearest sample) and played on the toolkit's mixer at the Other
 * channel's volume (the menu sounds' channel). It plays each time the cursor
 * lands on "Bug off" (the user, 2026-12-02: "Lower it, and make it so it plays
 * when the option is highlighted, not on the A-button press"), at the level of
 * the page's move sound (a capture at 0.5: the frog peaked at -6 dBFS, the move
 * sound at -23). */
#define FROG_FILE   "dvddata\\Audio\\hd_sfx.xwb"
#define FROG_WAVE   637u
#define FROG_RATE   8000u
#define FROG_BYTES  4250u
#define FROG_OUT    48000u
#define FROG_GAIN   0.075f              /* the wave peaks near full scale: -17 dB from 0.5 */

static int16_t *s_frog;
static uint32_t s_frog_frames;
static int s_frog_slot = -1, s_frog_state;   /* 0 not read, 1 ready, -1 failed */

static uint32_t rd32(const uint8_t *p)
{
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}

/* One wave of hd_sfx.xwb (16-bit PCM mono, checked against its rate and
 * length: another version of the game has other waves there), malloc'd; NULL
 * and a log line when it can't be read. */
static int16_t *hd_wave(uint32_t wave, uint32_t rate, uint32_t bytes, const char *what)
{
    char path[MAX_PATH];
    uint8_t hdr[0x60], ent[0x18];
    uint32_t seg0, count, esz, fmt, off, len;
    int16_t *pcm = NULL;
    FILE *f = NULL;
    const char *why = NULL;

    sprintf_s(path, sizeof path, "%s\\%s", conker_GameDir(), FROG_FILE);
    if (fopen_s(&f, path, "rb") || !f)
        why = "file missing";
    else if (fread(hdr, 1, sizeof hdr, f) != sizeof hdr || memcmp(hdr, "WBND", 4) || rd32(hdr + 4) != 3)
        why = "not a version 3 wave bank";
    else if ((seg0 = rd32(hdr + 8)) + 0x1C > sizeof hdr)
        why = "header";
    else {
        count = rd32(hdr + seg0 + 4);
        esz = rd32(hdr + seg0 + 0x18);
        if (wave >= count || esz < 0x10 || esz > sizeof ent
            || fseek(f, (long)(rd32(hdr + 16) + wave * esz), SEEK_SET)
            || fread(ent, 1, esz, f) != esz)
            why = "wave table";
        else {
            fmt = rd32(ent + 4);
            off = rd32(hdr + 32) + rd32(ent + 8);
            len = rd32(ent + 0xC);
            if ((fmt & 3) || ((fmt >> 2) & 7) != 1 || !(fmt >> 31)
                || ((fmt >> 5) & 0x3FFFFFFu) != rate || len != bytes)
                why = "not the expected wave (another version of the game?)";
            else if (!(pcm = malloc(len)) || fseek(f, (long)off, SEEK_SET)
                     || fread(pcm, 1, len, f) != len)
                why = "read";
        }
    }
    if (f)
        fclose(f);
    if (why) {
        free(pcm);
        fprintf(stderr, "[SETUP] %s wave %u: %s; no %s sound\n", path, wave, why, what);
        return NULL;
    }
    return pcm;
}

static int frog_load(void)
{
    const char *why = NULL;
    uint32_t i;
    int16_t *pcm;

    if (s_frog_state)
        return s_frog_state > 0;
    pcm = hd_wave(FROG_WAVE, FROG_RATE, FROG_BYTES, "frog");
    if (!pcm) {
        s_frog_state = -1;              /* (hd_wave said why) */
        return 0;
    }
    {
        /* linear interpolation up to 48 kHz */
        const uint32_t in = FROG_BYTES / 2, out = in * (FROG_OUT / FROG_RATE);
        s_frog = malloc(out * sizeof(int16_t));
        if (!s_frog)
            why = "memory";
        for (i = 0; s_frog && i < out; i++) {
            const float x = (float)i * (float)FROG_RATE / (float)FROG_OUT;
            const uint32_t a = (uint32_t)x, b = a + 1 < in ? a + 1 : a;
            const float t = x - (float)a;
            s_frog[i] = (int16_t)((float)pcm[a] + ((float)pcm[b] - (float)pcm[a]) * t);
        }
        s_frog_frames = out;
    }
    free(pcm);
    s_frog_state = why ? -1 : 1;
    if (why)
        fprintf(stderr, "[SETUP] the frog: %s; no frog sound\n", why);
    return !why;
}

/* The Other channel's volume (0..100 -> the F2 sliders' curve, 50 = -12 dB). */
static float other_gain(void)
{
    const char *mm = settings_get("master_mute"), *om = settings_get("other_mute");
    const char *ov = settings_get("other_volume");
    float v = ov ? (float)atof(ov) / 100.0f : 1.0f;
    if ((mm && *mm == '1') || (om && *om == '1'))
        return 0.0f;
    v = v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
    return v * v;
}

static void frog_play(void)
{
    FsMixerVoice *v;
    if (!frog_load())
        return;
    if (s_frog_slot < 0) {
        s_frog_slot = apu_mixer_alloc_voice();
        if (s_frog_slot < 0 || !(v = (FsMixerVoice *)apu_mixer_get_voice(s_frog_slot))) {
            fprintf(stderr, "[SETUP] no mixer voice for the frog\n");
            s_frog_slot = -1;
            return;
        }
        v->num_channels = 1;
        v->sample_rate = FROG_OUT;
        v->pcm_bytes = s_frog_frames * 2u;
        v->pcm_data = s_frog;
    }
    v = (FsMixerVoice *)apu_mixer_get_voice(s_frog_slot);
    if (!v)
        return;
    v->volume = FROG_GAIN * other_gain();
    apu_mixer_stop(s_frog_slot);
    apu_mixer_set_position(s_frog_slot, 0);
    apu_mixer_play(s_frog_slot, 0);
    fprintf(stderr, "[SETUP] the frog (hd_sfx 0638, volume %.2f)\n", v->volume);
}

/* ── The end sound (report b section 3, the user's answer 6) ────────────── */

/* hd_sfx\0619_fx02 = wave 618: 16-bit mono 11,025 Hz, 40,256 bytes. The user's
 * WAV is its first END_KEEP samples reversed (1.1205 s). Made 48 kHz with a
 * windowed sinc (the mixer takes the nearest sample: at 11 kHz that adds the
 * aliasing the user's WAV has none of). The wave peaks near full scale, hotter
 * than the game's own mix (the user: "If it is louder and stands out too much
 * lower its volume"): at 0.5 a capture had it peak at -6 dBFS against the intro
 * movie's -14 that follows it and the menu's move sound's -23 (defaults);
 * 0.2 (-8 dB) put it at the movie's level; the user then: "A little bit
 * quieter, and could we also change the tempo so it is about 1.5 seconds
 * long?" -> 3 dB less, and stretched to END_SECONDS with the pitch kept (of two
 * candidates, a slowed tape and this, the user picked this). The stretch:
 * WSOLA, Hann frames of WS_WIN with half overlap on the output, each taken
 * from where the input's clock says, moved by up to WS_TOL to continue the
 * last one best (cross-correlation). */
#define END_WAVE    618u
#define END_RATE    11025u
#define END_BYTES   40256u
#define END_KEEP    12354u
#define END_GAIN    0.1416f             /* 0.2 - 3 dB */
#define END_SECONDS 1.5
#define END_BLACK_S 1.34f               /* black by here: the old 1.0 of 1.12 s, stretched (the drop) */
#define SINC_TAPS   16
#define WS_WIN      1920u               /* 40 ms at 48 kHz */
#define WS_TOL      480                 /* 10 ms either way */

static int16_t *s_end;
static uint32_t s_end_frames;
static int s_end_slot = -1, s_end_state;    /* 0 not read, 1 ready, -1 failed */
static volatile LONG s_end_playing;
static LARGE_INTEGER s_end_t0;              /* the ending's start (no sound: its clock) */

/* x (n samples) stretched by alpha (> 1: longer), its pitch kept (WSOLA, see
 * above); *out_n samples, malloc'd; NULL when out of memory. */
static float *wsola(const float *x, uint32_t n, double alpha, uint32_t *out_n)
{
    const uint32_t hop = WS_WIN / 2u, m = (uint32_t)((double)n * alpha);
    const uint32_t pad = WS_WIN + (uint32_t)WS_TOL, len = n + 2u * pad + 3u * WS_WIN;
    const double hop_in = (double)hop / alpha;
    float *p = calloc(len, sizeof(float)), *y = calloc(m + 2u * WS_WIN, sizeof(float));
    float *ws = calloc(m + 2u * WS_WIN, sizeof(float)), *hann = malloc(WS_WIN * sizeof(float));
    uint32_t i, k, frames = m / hop + 2u;
    int64_t prev = -1;

    if (!p || !y || !ws || !hann) {
        free(p); free(y); free(ws); free(hann);
        return NULL;
    }
    memcpy(p + pad, x, n * sizeof(float));
    for (i = 0; i < WS_WIN; i++)
        hann[i] = 0.5f - 0.5f * cosf(6.2831853f * (float)i / (float)WS_WIN);
    for (k = 0; k < frames; k++) {
        const int64_t want = (int64_t)pad + (int64_t)floor((double)k * hop_in + 0.5);
        int64_t at = want;
        if (want + WS_TOL + (int64_t)WS_WIN > (int64_t)len)
            break;
        if (prev >= 0) {
            const float *nat = p + prev + hop;
            double best = -1e300;
            for (int d = -WS_TOL; d <= WS_TOL; d += 2) {
                const float *c = p + want + d;
                double v = 0.0;
                for (i = 0; i < WS_WIN; i++)
                    v += (double)c[i] * nat[i];
                if (v > best) {
                    best = v;
                    at = want + d;
                }
            }
        }
        for (i = 0; i < WS_WIN && k * hop + i < m + 2u * WS_WIN; i++) {
            y[k * hop + i] += p[at + i] * hann[i];
            ws[k * hop + i] += hann[i];
        }
        prev = at;
    }
    for (i = 0; i < m; i++)
        y[i] = ws[i] > 1e-3f ? y[i] / ws[i] : 0.0f;
    free(p);
    free(ws);
    free(hann);
    *out_n = m;
    return y;
}

/* The end sound, made once (the boot's hold makes it before any answer:
 * first_setup_boot_movie; ~0.1 s). */
static int end_load(void)
{
    int16_t *pcm;
    float *rev, *up, *st;
    uint32_t i, n48, out;
    const double step = (double)END_RATE / (double)FROG_OUT, fc = 0.94;  /* of the input's Nyquist */
    LARGE_INTEGER t0, t1, f;

    if (s_end_state)
        return s_end_state > 0;
    s_end_state = -1;
    QueryPerformanceCounter(&t0);
    pcm = hd_wave(END_WAVE, END_RATE, END_BYTES, "end");
    if (!pcm)
        return 0;
    rev = malloc(END_KEEP * sizeof(float));
    n48 = (uint32_t)((uint64_t)END_KEEP * FROG_OUT / END_RATE);
    up = malloc(n48 * sizeof(float));
    if (!rev || !up) {
        free(pcm);
        free(rev);
        free(up);
        fprintf(stderr, "[SETUP] the end sound: memory\n");
        return 0;
    }
    for (i = 0; i < END_KEEP; i++)
        rev[i] = (float)pcm[END_KEEP - 1u - i];
    free(pcm);
    for (i = 0; i < n48; i++) {
        const double x = (double)i * step;
        const int k0 = (int)floor(x);
        double acc = 0.0;
        for (int k = k0 - SINC_TAPS + 1; k <= k0 + SINC_TAPS; k++) {
            const double d = x - (double)k, a = 3.14159265358979 * fc * d;
            double s, w;
            if (k < 0 || k >= (int)END_KEEP || fabs(d) >= SINC_TAPS)
                continue;
            s = fabs(a) < 1e-9 ? fc : fc * sin(a) / a;
            w = 0.42 + 0.5 * cos(3.14159265358979 * d / SINC_TAPS)
                + 0.08 * cos(2.0 * 3.14159265358979 * d / SINC_TAPS);
            acc += rev[k] * s * w;
        }
        up[i] = (float)acc;
    }
    free(rev);
    st = wsola(up, n48, END_SECONDS * FROG_OUT / (double)n48, &out);
    free(up);
    s_end = st ? malloc(out * sizeof(int16_t)) : NULL;
    if (!s_end) {
        free(st);
        fprintf(stderr, "[SETUP] the end sound: memory\n");
        return 0;
    }
    for (i = 0; i < out; i++) {
        const float v = st[i];
        s_end[i] = (int16_t)(v > 32767.0f ? 32767 : v < -32768.0f ? -32768 : (int)lrintf(v));
    }
    free(st);
    s_end_frames = out;
    s_end_state = 1;
    QueryPerformanceCounter(&t1);
    QueryPerformanceFrequency(&f);
    fprintf(stderr, "[SETUP] the end sound made: %.3f s at 48 kHz, stretched from %.3f s (%.0f ms)\n",
            (double)out / FROG_OUT, (double)n48 / FROG_OUT,
            (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)f.QuadPart);
    return 1;
}

static double end_clock(void)
{
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&f);
    return (double)(t.QuadPart - s_end_t0.QuadPart) / (double)f.QuadPart;
}

/* The ending starts: the sound, and its clock for when there is none. */
static void end_play(void)
{
    FsMixerVoice *v;

    QueryPerformanceCounter(&s_end_t0);
    InterlockedExchange(&s_end_playing, 0);
    if (!end_load())
        return;
    if (s_end_slot < 0) {
        s_end_slot = apu_mixer_alloc_voice();
        if (s_end_slot < 0 || !(v = (FsMixerVoice *)apu_mixer_get_voice(s_end_slot))) {
            fprintf(stderr, "[SETUP] no mixer voice for the end sound\n");
            s_end_slot = -1;
            return;
        }
        v->num_channels = 1;
        v->sample_rate = FROG_OUT;
        v->pcm_bytes = s_end_frames * 2u;
        v->pcm_data = s_end;
    }
    v = (FsMixerVoice *)apu_mixer_get_voice(s_end_slot);
    if (!v)
        return;
    v->volume = END_GAIN * other_gain();
    apu_mixer_stop(s_end_slot);
    apu_mixer_set_position(s_end_slot, 0);
    apu_mixer_play(s_end_slot, 0);
    InterlockedExchange(&s_end_playing, 1);
    fprintf(stderr, "[SETUP] the end sound (hd_sfx 0619 reversed, %.3f s, volume %.2f)\n",
            (double)s_end_frames / FROG_OUT, v->volume);
}

/* Seconds into the ending: the sound's play position while it plays (so a
 * stall can't part the picture from it), else the clock. */
static float end_time(void)
{
    const double clock = end_clock();
    uint32_t at = 0;
    int active = 0;

    if (s_end_playing && s_end_slot >= 0) {
        apu_mixer_get_state(s_end_slot, &at, &active, NULL);
        if (active)
            return (float)((double)at / 2.0 / FROG_OUT);
    }
    return (float)clock;                /* no sound, or it has ended */
}

/* ── The presets (section 4 of docs/menus-1.0.0.md) ─────────────────────── */

static const struct {
    const char *key, *updated, *original;
} k_preset[] = {
    { "menu_layout",         "updated", "original" },
    { "unlocked_camera",     "1",       "0" },
    { "camera_switch",       "1",       "0" },
    { "skippable_cutscenes", "1",       "0" },
    { "hold_to_skip",        "1",       "0" },
    { "skip_intro",          "1",       "0" },
    { "skip_walk_in",        "0",       "0" },
    { "idle_demo",           "0",       "1" },
    { "loading_screen",      "0",       "1" },
    { "pub_crawl",           "1",       "0" },
    { "quick_swing",         "off",     "off" },
    { "forgiving_combo",     "1",       "0" },
    { "air_swing",           "1",       "0" },
    { "fast_draw",           "0",       "0" },
    { "weapon",              "pan",     "both" },
    { "update_cutscenes",    "1",       "0" },
    { "free_swing",          "1",       "0" },
    { "milk_fix",            "1",       "0" },
    { "no_key_goblings",     "1",       "0" },
    { "no_sling_crosshair",  "1",       "0" },
    { "air_meter",           "1",       "0" },     /* the user 2026-12-25 */
    /* The user, 2026-12-02: "Updated should get modern, original should get
     * classic" (F3's control scheme; not in Custom's list, which holds F2's rows:
     * Custom keeps the player's scheme). */
    { "story_scheme",        "modern",  "classic" },
    /* To-do 369: the controller's scheme apart from the keys': the same answer. */
    { "story_pad_scheme",    "modern",  "classic" },
};
#define PRESET_KEYS ((int)(sizeof k_preset / sizeof k_preset[0]))

/* On whatever the answer; not in Custom (the user, section 1). */
static const char *const k_always[] = {
    "main_menu_speed", "submenu_speed", "fast_loads", "uncensored_audio", "uncensored_text",
};

/* Custom: the presets' rows (Menu Layout included), from the current values. */
static const FirstSetupRow k_custom[] = {
    { "menu_layout", NULL }, { "unlocked_camera", NULL }, { "camera_switch", NULL },
    { "skippable_cutscenes", NULL }, { "hold_to_skip", NULL }, { "skip_intro", NULL },
    { "skip_walk_in", NULL }, { "idle_demo", NULL }, { "loading_screen", NULL },
    { "pub_crawl", NULL }, { "quick_swing", NULL }, { "forgiving_combo", NULL },
    { "air_swing", NULL }, { "fast_draw", NULL }, { "weapon", NULL },
    { "update_cutscenes", NULL }, { "free_swing", NULL }, { "milk_fix", NULL },
    { "no_key_goblings", NULL }, { "no_sling_crosshair", NULL },
    { "air_meter", NULL },
};

/* Gameplay Look: one list, from the current values (F3, F4, F6). Water
 * Detail and Ripples greyed with Original water, as in F2; Underwater
 * Shimmer on also turns Poo Tint (poo_fix) on; Cutscene blur never offers
 * Original (F3). The Quality preset first (its row has no key of its own: GP_OPT_PRESET_KEY;
 * it changes rows below it too), Screen shake and the Colour-blind filter: the user 2026-12-25. */
static const FirstSetupRow k_look[] = {
    { GP_OPT_PRESET_KEY, NULL },
    { "fog", NULL }, { "screen_haze", NULL }, { "vignette", NULL }, { "motion_blur", NULL },
    { "screen_shake", NULL },
    { "water", NULL }, { "water_detail", NULL }, { "water_ripples", NULL },
    { "screen_drops", NULL }, { "underwater_fog", NULL }, { "underwater_overlay", NULL },
    { "cutscene_blur", "off updated cinematic" }, { "stretch_fmv", NULL }, { "crt", NULL },
    { "colour_blind", NULL },
};

int first_setup_custom_rows(const FirstSetupRow **rows)
{
    *rows = k_custom;
    return (int)(sizeof k_custom / sizeof k_custom[0]);
}

int first_setup_look_rows(const FirstSetupRow **rows)
{
    *rows = k_look;
    return (int)(sizeof k_look / sizeof k_look[0]);
}

/* A start-only key set while the boot is held: in effect for the rest of this
 * start (report c section 1). Overlay thread. */
static void live_start_key(const char *key, const char *value)
{
    const int on = strcmp(value, "0") != 0;
    if (!s_hold || settings_env_override(key))
        return;
    if (!strcmp(key, "skip_intro"))
        conker_SetSkipIntroNow(on);
    else if (!strcmp(key, "skip_walk_in"))
        conker_SetSkipWalkInNow(on);
    else if (!strcmp(key, "pub_crawl"))
        conker_SetPubCrawlNow(on);
    else if (!strcmp(key, "menu_layout"))
        ;                               /* menu_layout_on reads settings_get: live already */
    else if (!strcmp(key, "uncensored_audio")) {
        if (!decensor_available(0) || decensor_on(0) == on)
            return;
        InterlockedExchange(&s_audio_want, on);
        fprintf(stderr, "[SETUP] Uncensored Audio %s: the voice banks open again while the boot "
                "is held\n", on ? "on" : "off");
    } else
        return;
    settings_mark_started(key);         /* F2: no "applies when started again" note */
}

static int set_key(const char *key, const char *value)
{
    const int ok = options_set(key, value);
    if (!ok)
        fprintf(stderr, "[SETUP] %s = %s not saved\n", key, value);
    else if (!strcmp(key, "story_scheme") || !strcmp(key, "story_pad_scheme"))
        controls_apply();               /* as F3's Scheme does after its save */
    live_start_key(key, value);
    return ok;
}

int first_setup_apply(int preset)
{
    const int pan = addons_pan_available(), milk = addons_milk_available();
    int ok = 1, i;

    for (i = 0; i < PRESET_KEYS; i++) {
        const char *key = k_preset[i].key;
        const char *v = preset == FIRST_SETUP_UPDATED ? k_preset[i].updated : k_preset[i].original;
        /* Last resort (decision 3): only a failed carve gets here. */
        if (!pan && (!strcmp(key, "weapon") || !strcmp(key, "update_cutscenes"))
            && strcmp(v, "both") && strcmp(v, "0")) {
            v = !strcmp(key, "weapon") ? "both" : "0";
            fprintf(stderr, "[SETUP] no frying pan in the asset cache (the carve failed): %s = %s\n",
                    key, v);
        }
        if (!milk && !strcmp(key, "milk_fix") && strcmp(v, "0")) {
            v = "0";
            fprintf(stderr, "[SETUP] no milk glass in the asset cache (the carve failed): "
                    "milk_fix = 0\n");
        }
        ok &= set_key(key, v);
    }
    ok &= first_setup_apply_always();
    fprintf(stderr, "[SETUP] preset %s applied%s%s\n",
            preset == FIRST_SETUP_UPDATED ? "Updated" : "Original",
            s_hold ? " (the start-only ones for this start too)" : "", ok ? "" : ", not all saved");
    return ok;
}

int first_setup_apply_always(void)
{
    int ok = 1, i;
    for (i = 0; i < (int)(sizeof k_always / sizeof k_always[0]); i++)
        ok &= set_key(k_always[i], "1");
    return ok;
}

/* Custom's list (setup_pages.c) saves through gp_options (options_set); this is
 * set_key's other half. */
void first_setup_live_key(const char *key, const char *value)
{
    if (key && value)
        live_start_key(key, value);
}

/* ── The voice banks again (Uncensored Audio; game thread, boot held) ────── */

static const char *const k_voice_banks[] = { "cut_general", "cut_spooky", "cut_ugabuga", "cut_windy" };
#define VOICE_BANKS 4
static uint32_t s_bank[VOICE_BANKS];
static int s_bank_wait;                 /* waiting for the banks to be primed */
static ULONGLONG s_bank_t0;

static uint32_t snd_manager(void)
{
    uint32_t m = MEM32(SNDMGR);
    return va_ok(m) && va_ok(MEM32(m)) && va_ok(MEM32(m + 4u)) ? m : 0;
}

static uint32_t bank_named(uint32_t m, const char *name)
{
    for (int i = 0; i < WAVEBANKS; i++) {
        uint32_t b = MEM32(MEM32(m + 4u) + (uint32_t)i * 4u), p;
        const char *s, *slash;
        size_t n = strlen(name);
        if (!va_ok(b) || !va_ok(p = MEM32(b + 4u)))
            continue;
        s = (const char *)XBOX_PTR(p);
        slash = strrchr(s, '\\');
        if (slash)
            s = slash + 1;
        if (!_strnicmp(s, name, n) && s[n] == '.')
            return b;
    }
    return 0;
}

static void banks_switch(int on)
{
    const uint32_t m = snd_manager();
    int i, n = 0;

    decensor_set(0, on);
    if (!m) {
        fprintf(stderr, "[SETUP] no sound manager: Uncensored Audio from the next start\n");
        return;
    }
    for (i = 0; i < VOICE_BANKS; i++) {
        const uint32_t b = s_bank[i] = bank_named(m, k_voice_banks[i]);
        if (!b) {
            fprintf(stderr, "[SETUP] %s: no such wave bank\n", k_voice_banks[i]);
            continue;
        }
        fprintf(stderr, "[SETUP] %s: for good %u, primed %u, count %u, handle %08X, wanted %u, "
                "no priming %u, hd copy %u\n", k_voice_banks[i], MEM8(b + 0x14u), MEM8(b + 0x15u),
                MEM32(b + 0x18u), MEM32(b + 0x1Cu), MEM8(b + 0x20u), MEM8(b + 0x22u),
                MEM32(b + 0x2Cu));
        if (MEM8(b + 0x22u)) {
            fprintf(stderr, "[SETUP] %s is not primed by the sound manager: left as it is\n",
                    k_voice_banks[i]);
            s_bank[i] = 0;
            continue;
        }
        if (MEM32(b + 0x1Cu)) {
            const uint32_t r_eax = g_eax, r_ecx = g_ecx, r_edx = g_edx, r_esp = g_esp;
            g_esp -= 4;
            MEM32(g_esp) = 0;               /* return address */
            g_eax = b + 0x1Cu;
            sub_00402A70();
            g_eax = r_eax; g_ecx = r_ecx; g_edx = r_edx; g_esp = r_esp;
            if (MEM32(b + 0x1Cu)) {
                fprintf(stderr, "[SETUP] %s: XACT kept it (a sound plays on it?): left as it is\n",
                        k_voice_banks[i]);
                s_bank[i] = 0;
                continue;
            }
        }
        MEM8(b + 0x15u) = 0;
        MEM8(b + 0x21u) = 0;
        if (!MEM8(b + 0x20u)) {
            MEM8(b + 0x20u) = 1;
            MEM32(m + 0xCu) += 1u;
        }
        n++;
    }
    fprintf(stderr, "[SETUP] %d voice bank(s) unregistered, to be opened again (audio %s)\n", n,
            on ? "uncensored" : "as the original");
    s_bank_wait = n > 0;
    s_bank_t0 = GetTickCount64();
}

/* 1 while the voice banks are still being opened again. */
static int banks_busy(void)
{
    LONG want = InterlockedExchange(&s_audio_want, -1);
    if (want >= 0)
        banks_switch((int)want);
    if (!s_bank_wait)
        return 0;
    for (int i = 0; i < VOICE_BANKS; i++)
        if (s_bank[i] && !MEM8(s_bank[i] + 0x15u)) {
            if (GetTickCount64() - s_bank_t0 < BANK_WAIT_MS)
                return 1;
            fprintf(stderr, "[SETUP] %s not primed after %u s (handle %08X, wanted %u): going on\n",
                    k_voice_banks[i], BANK_WAIT_MS / 1000u, MEM32(s_bank[i] + 0x1Cu),
                    MEM8(s_bank[i] + 0x20u));
            s_bank_wait = 0;
            return 0;
        }
    fprintf(stderr, "[SETUP] the voice banks are open again and primed (%llu ms)\n",
            (unsigned long long)(GetTickCount64() - s_bank_t0));
    s_bank_wait = 0;
    return 0;
}

/* ── Berri's dance backdrop (game thread; report b section 2) ───────────── */

#define BD_LEVEL       0x1Du
#define BD_SCENE       3u
#define BD_TUNE        121              /* AD_SEQ_berrikid (m_frontend_lp 0005) */
#define BD_CAM_TICK    100              /* our camera from here (report b 2.2) */
#define BD_FADE_FRAMES 6                /* frames of our camera before the fade-in */
#define BD_FADE_MS     500.0
#define LEVEL_NOW      0x007FA1F8u
#define CUT_PLAYING    0x0076F0E0u      /* + slot: 1 plays */
#define CUT_SCENE      0x0076F0DCu      /* + slot */
#define CUT_NOW        0x0076F0F8u      /* + slot * 4: the scene clock (60 ticks a s) */
#define CUT_SEEK       0x0076F0A8u      /* -1, or the tick the next batch jumps to */
#define CUT_PENDING    0x0076F0B6u      /* a scene waits for a load */
#define CUT_NEXT_SCENE 0x0076F0B8u      /* the next part, + 1 (0 none) */
#define CUT_SEEN       0x00765608u      /* + level * 8: the scenes seen (saved) */
#define CUT_LAST_LV    0x007655FBu      /* the last scene started (cutscene_start) */
#define CUT_LAST_SC    0x007655FAu
#define FE_FADE        0x006BCFE8u      /* the front end's black over everything */
#define CUT_BYTE       0x00762E40u      /* viewport 0's camera cut */
#define PAUSE_WANT     0x007FA274u      /* the game's wanted pause */
#define PAUSE_NOW      0x007FA275u      /* the pause in effect (no world update) */
/* Berri in scene 3 (character 19): her root stays here, the dance moves her
 * about it; the camera aims by it at mid height. */
#define BERRI_X        (-295.0f)
#define BERRI_Y        (2304.0f + 50.0f)
#define BERRI_Z        410.0f
#define DEG            (3.14159265f / 180.0f)

/* The camera gimmick (the user, 2026-12-02: "Make it so that the right stick move
 * the camera slightly up/down/left/right (letting go resets it back to its original
 * angle), the bumpers rotate the camera around berri, keeping her centered, and
 * clicking the right stick resets the position. This doesn't need to be noted
 * anywhere for the player"). Slot 1's pad, read on the game thread as photo mode
 * reads it (the setup's pages use neither the right stick nor the bumpers);
 * RECOMP_MENU_PAD=<file> for tests ("buttons lt rt lx ly rx ry", the overlay's
 * format). The orbit turns the camera's place round her vertical axis and its yaw
 * by the same angle, so she keeps her spot in the picture; the nudge eases towards
 * the stick and back to 0 when it is let go; the stick's click eases the orbit back.
 * Tuning: RECOMP_SETUP_CAM "orbit <deg>". [BACKDROP] camera lines on a click / limit. */
int  xbox_InputHostPadOfPort(DWORD port);
DWORD xbox_InputHostPadRead(DWORD slot, XINPUT_STATE *st);
#define CAM_NUDGE_YAW    7.0f           /* degrees at the stick's edge, left / right */
#define CAM_NUDGE_PITCH  5.0f           /* up / down */
#define CAM_NUDGE_EASE   6.0f           /* per second, towards the stick (and back) */
#define CAM_ORBIT_SPEED  50.0f          /* degrees a second with a bumper held */
#define CAM_ORBIT_EASE   8.0f           /* per second: the orbit's speed eases in and out */
#define CAM_ORBIT_MAX    180.0f         /* degrees either way */
#define CAM_RESET_EASE   4.0f           /* per second: the click's way back */
static float s_orbit, s_orbit_v;        /* degrees round her (+ = the camera to its right); speed */
static float s_nudge_yaw, s_nudge_pitch;
static int s_orbit_back;                /* the click: easing back to 0 */
static float s_orbit_tuned = 1e9f;      /* RECOMP_SETUP_CAM "orbit" last read */
static LARGE_INTEGER s_cam_t;
/* The same with the mouse (to-do 351, the user 2026-12-03: "rotate berri with the mouse
 * in the same way as the right stick. Hold down left mouse while hovering over her to
 * nudge the camera, hold down right mouse to rotate the camera"; their answers: anywhere
 * right of the page, "dragging left and right turns for Right mouse button held"; then
 * "when you are doing the left click mouse nudge and right click rotate the mouse cursor
 * 1: doesn't move 2: disappears"). A press right of the setup's column (setup_column_right)
 * starts a drag, taken by the overlay's window hook before the page sees it (so a right
 * press is never the page's Back): the pointer hidden and held where it was pressed, each
 * move's way given here (first_setup_cam_*). The left drag is the stick's nudge (the way
 * moved since the press, MS_NUDGE_FULL page units = the stick's edge; let go: back as the
 * stick's), the right one turns the camera round her as the bumpers do (MS_TURN_DEG a page
 * unit across; a drag right turns her right, as if she were held: the camera goes to its
 * left; it stays). The window thread gives the drags, the overlay thread says where the
 * column ends (mouse_cam), the game thread takes them (cam_controls). */
#define MS_NUDGE_FULL  150.0f           /* page units (~10 % of a 16:9 picture's width) */
#define MS_TURN_DEG    0.125f           /* degrees a page unit (~180 across a 16:9 picture) */
static volatile LONG s_ms_nudge_x, s_ms_nudge_y;   /* the left drag as a stick, x 10000 */
static volatile LONG s_ms_turn;                    /* right drags' turn not taken yet, millidegrees */
/* The right drag's fling (the user 2026-12-03: "a similar fling to the main menus mouse flick when moving left and
 * right so you can release the mouse button and the camera keeps moving depending on how fast you were moving when
 * you let go"): menu_mouse.cpp's numbers. Its speed at the let go is the turn over the drag's last tenth of a second
 * (none if the pointer had stopped 0.08 s before); then it turns on, slowing by e every 1 / MS_FLING_FRICTION s; any
 * new press of the camera's catches it, as do the bumpers and the stick's click. */
#define MS_FLING_MIN      25.0f         /* degrees / s at the let go: slower = no fling */
#define MS_FLING_MAX      900.0f
#define MS_FLING_FRICTION 4.0f
#define MS_FLING_STOP     6.0f          /* degrees / s: it has stopped */
static double s_tk_t[8];                /* the right drag's last turns: when (s) ... (window thread) */
static float s_tk_deg[8], s_tk_sum;     /* ... and where (degrees turned since the press) */
static int s_tk_n;
static volatile LONG s_ms_fling;        /* a fling's start speed for the game thread, millidegrees / s; 0 none */
static volatile LONG s_ms_catch;        /* a press of the camera's: the fling stops */
static float s_fling_v;                 /* the fling turning now, degrees / s (game thread) */
#define MS_NO_DRAGS    0x7FFFFFFF       /* s_ms_left_px: no drags now (a LONG's top on both platforms) */
static volatile LONG s_ms_left_px = MS_NO_DRAGS;   /* the column's right edge (back-buffer px) */
static volatile LONG s_ms_unit_mpx = 1000;         /* back-buffer px a page unit, x 1000 */

enum { BD_OFF = 0, BD_RUNNING, BD_FAILED };
static volatile LONG s_bd;              /* BD_* */
static int s_bd_started;                /* scene 3 was started (the exit's clean-up) */
static int s_bd_cam_frames;             /* frames drawn from our camera */
static int s_bd_view_early;             /* this frame's view was put at the visibility pass */
static int s_bd_loops;
static int s_bd_unpaused;               /* the boot's pause lifted (frames) */
static double s_bd_fade_t0;
static uint8_t s_bd_seen[8], s_bd_last_lv, s_bd_last_sc;
static int s_bd_log = -1;
/* The pose (report b 2.2's, tuned to the user's picture side by side: 54 units
 * left and 32 closer, 4.5 degrees less downward): position, pitch, where Berri's
 * spot lands across the picture (0..1; the yaw follows from it and the
 * picture's shape), vertical field of view (the game's 50). */
static float s_cam_pos[3] = { -514.0f, 2525.0f, 686.0f };
static float s_cam_pitch = -9.5f, s_cam_frac = 0.705f, s_cam_fov = 50.0f;
static float s_cam_yaw_fixed, s_cam_aspect_fixed;   /* tuning only (RECOMP_SETUP_CAM): 0 = none */
static int s_bd_trace;                  /* RECOMP_SETUP_CAM "trace 1": ticks of dumped frames */
/* The loop: back to s_loop_start (an animation tick of hers) at s_loop_end, the
 * long dance (the user's answer). Frame dumps (2026-12-02, _work\menus\backdrop):
 * her dance is anim 3 (150, 560 and 680: each start snaps from its last pose,
 * hands out, to its first, one knee bent), anim 4 at 400, anim 5 from 799. No
 * tick between 680 and 799 has the pose of 150, but anim 3's last ticks before
 * 799 hold the same pose as before the scene's own restart at 680 (anim 3 is
 * 120 ticks there), so a seek from there to 150 is that same restart. 795, not
 * 799: the seek lands after this frame's events, and at 30 fps the window
 * could reach anim 5's start. 150 -> 795 = 10.75 s. (From 790, the research's,
 * she was still mid-turn: a jump.) Since 2026-12-02 only the tuning file's
 * "loop" line uses it (s_loop_fixed); her moves come at random (below). */
static int s_loop_start = 150, s_loop_end = 795, s_loop_fixed;

/* Her moves at random (the user, 2026-12-02: "Can we make it so that it cycles
 * between these animations randomly while she is dancing?"). Scene 3's workout
 * by tick (frame dumps and the scene's own events, _work\menus\berri; watched
 * with our camera on her after the user's "rewatch the cutscene", 2026-12-02):
 * the dance (anim 3) 150-400 and 560-799; arms out and bending forward (anim 4)
 * 400-560; arms up (anim 5) 799-852; the lean forward (anim 6) 852-1128; then
 * the long workout (her room's part while the phone rings and the answering
 * machine plays): side to side bends (anim 7) 1128-1518, arms wide (0x18) and
 * toe touches with arms out (0x0A) 1518-2056, breathing hands on hips (anim 0)
 * 2056-2280, kicks (0x17, 0x0C x3, 0x19) 2280-2899, breathing 2899-3333, the hand
 * stand (0x0D, 0x0E, 0x0F) 3333-3799, and the dance again (anim 3) at 3799. A move
 * starts only where its animation starts (a seek elsewhere keeps the animation
 * playing), so each is reached through its own lead-in, the dance running into
 * it as in the scene, and skipped by a seek to a tick of the dance with the same
 * pose (from the dumps, her crop's mean difference against her motion per frame,
 * 2-8): 320 ~ 680 ~ 1128 (1.1), 683 ~ 150 (1.5), 252 ~ 150; the long workout
 * ends in the dance's start (3799 ~ 150).
 * Every move comes round in turn (to-do 348, the user's 0.9.0 report 2026-12-03:
 * "She just did her dance, and forward lean, no other moves"): a round holds the
 * three moves in a random order (a new round never starts with the move just
 * done), and the dance between them is the scene's own lead-ins. Before, each move
 * was a dice roll at its lead-in, and in the user's first 1.5 minutes the long
 * workout's rolls all said no; "one more dance bar" (252 -> 150) is gone too: it
 * looked like her first animation restarting. Decisions: */
#define MV_BEND     320     /* the bend (go on), the long workout (-> 1128, the same pose) or dance on (-> 680) */
#define MV_STRETCH  683     /* the stretch and the lean (go on), or dance on (-> 150) */
#define MV_BACK     1124    /* the lean done: on into the long workout, or back to the dance (-> 680) */
#define MV_LONG     1128    /* the long workout's start (anim 7, the side bends; the pose of 320 / 680) */
#define MV_END      3800    /* the long workout ends in the dance (anim 3 at 3799): back to 150 */
enum { MV_NONE, MV_DID_BEND, MV_DID_STRETCH, MV_DID_LONG };
#define MV_ALL ((1u << MV_DID_BEND) | (1u << MV_DID_STRETCH) | (1u << MV_DID_LONG))
static const char *const s_mv_name[] = {
    "-", "the bend", "the stretch and the lean",
    "the long workout: side bends, toe touches, kicks, the hand stand",
};
static int s_mv_last, s_mv_next;        /* the last move done; the one the dance leads to next */
static unsigned s_mv_left;              /* this round's moves not done yet (1 << MV_DID_*) */
static int s_clock_prev = -1;           /* the tick at the last clock step */
static uint32_t s_mv_rng;
static int mv_pick(void);

static int bd_log(void)
{
    if (s_bd_log < 0) {
        const char *e = getenv("RECOMP_BACKDROP_LOG");
        s_bd_log = e && *e == '1';
    }
    return s_bd_log;
}

/* A guest call: eax, ecx, esi and up to 5 stack arguments (args[0] at
 * [esp+4]); the registers and the stack as they were after it. */
static void gcall(void (*fn)(void), uint32_t eax, uint32_t ecx, uint32_t esi,
                  int n, const uint32_t *args)
{
    const uint32_t r_eax = g_eax, r_ecx = g_ecx, r_edx = g_edx, r_ebx = g_ebx;
    const uint32_t r_esi = g_esi, r_edi = g_edi, r_esp = g_esp;

    for (int i = n - 1; i >= 0; i--) {
        g_esp -= 4;
        MEM32(g_esp) = args[i];
    }
    g_esp -= 4;
    MEM32(g_esp) = 0;                   /* return address, popped by the callee */
    g_eax = eax;
    g_ecx = ecx;
    g_esi = esi;
    fn();
    g_eax = r_eax; g_ecx = r_ecx; g_edx = r_edx; g_ebx = r_ebx;
    g_esi = r_esi; g_edi = r_edi; g_esp = r_esp;
}

static int guest_str_is(uint32_t va, const char *s)
{
    for (; *s; s++, va++)
        if (MEM8(va) != (uint8_t)*s)
            return 0;
    return MEM8(va) == 0;
}

/* Tune 121 through the music manager as a scene's "start tune" event does
 * (immediate, nothing replaced: nothing plays in the boot hold); stopped
 * immediately (debug_tools.c has the manager's details). */
static void bd_tune(int play)
{
    const uint32_t snd = MEM32(SNDMGR), mus = va_ok(snd) ? MEM32(snd + 0x3Cu) : 0;
    uint32_t args[3];

    if (!va_ok(mus)) {
        fprintf(stderr, "[BACKDROP] no music manager: tune %d not %s\n", BD_TUNE,
                play ? "started" : "stopped");
        return;
    }
    args[0] = mus;
    if (play) {
        args[1] = 0;                    /* old: none */
        args[2] = 0;                    /* immediate */
        gcall(sub_0001FC70, BD_TUNE, g_ecx, g_esi, 3, args);
    } else {
        args[1] = BD_TUNE;
        gcall(sub_0001FEB0, 0, g_ecx, g_esi, 2, args);
    }
    fprintf(stderr, "[BACKDROP] tune %d (AD_SEQ_berrikid) %s\n", BD_TUNE, play ? "started" : "stopped");
}

/* The test switch RECOMP_SETUP_CAM=<file>: "cam x y z pitch frac fov" and
 * "loop start end" lines, read twice a second (tuning). */
static void bd_tune_file(void)
{
    static const char *path;
    static int looked;
    static ULONGLONG next;
    char line[160];
    FILE *f;

    if (!looked) {
        looked = 1;
        path = getenv("RECOMP_SETUP_CAM");
        if (path && !*path)
            path = NULL;
    }
    if (!path || GetTickCount64() < next)
        return;
    next = GetTickCount64() + 500u;
    if (fopen_s(&f, path, "r") || !f)
        return;
    while (fgets(line, sizeof line, f)) {
        float c[6];
        int a, b;
        if (sscanf_s(line, "cam %f %f %f %f %f %f", &c[0], &c[1], &c[2], &c[3], &c[4], &c[5]) == 6
            && (c[0] != s_cam_pos[0] || c[1] != s_cam_pos[1] || c[2] != s_cam_pos[2]
                || c[3] != s_cam_pitch || c[4] != s_cam_frac || c[5] != s_cam_fov)) {
            memcpy(s_cam_pos, c, sizeof s_cam_pos);
            s_cam_pitch = c[3];
            s_cam_frac = c[4];
            s_cam_fov = c[5];
            fprintf(stderr, "[BACKDROP] camera %.0f %.0f %.0f pitch %.1f, Berri at %.2f, fov %.1f "
                    "(RECOMP_SETUP_CAM)\n", c[0], c[1], c[2], c[3], c[4], c[5]);
        } else if (sscanf_s(line, "loop %d %d", &a, &b) == 2 && a >= 0 && b > a + 30
                   && (!s_loop_fixed || a != s_loop_start || b != s_loop_end)) {
            s_loop_start = a;
            s_loop_end = b;
            s_loop_fixed = 1;           /* a fixed loop, no random moves (tuning) */
            fprintf(stderr, "[BACKDROP] loop %d -> %d (RECOMP_SETUP_CAM)\n", b, a);
        } else if (sscanf_s(line, "orbit %f", &c[0]) == 1 && c[0] != s_orbit_tuned) {
            s_orbit_tuned = c[0];           /* the camera gimmick's orbit, set (tuning) */
            s_orbit = c[0];
            s_orbit_v = 0.0f;
            fprintf(stderr, "[BACKDROP] orbit %.1f (RECOMP_SETUP_CAM)\n", c[0]);
        } else if (sscanf_s(line, "yaw %f", &c[0]) == 1 && c[0] != s_cam_yaw_fixed) {
            s_cam_yaw_fixed = c[0];
            fprintf(stderr, "[BACKDROP] yaw %.1f (0: by where Berri lands; RECOMP_SETUP_CAM)\n", c[0]);
        } else if (sscanf_s(line, "aspect %f", &c[0]) == 1 && c[0] != s_cam_aspect_fixed) {
            s_cam_aspect_fixed = c[0];
            fprintf(stderr, "[BACKDROP] aspect %.3f (0: the camera's; RECOMP_SETUP_CAM)\n", c[0]);
        } else if (sscanf_s(line, "trace %d", &a) == 1 && a != s_bd_trace) {
            s_bd_trace = a;
        } else if (sscanf_s(line, "page %d", &a) == 1 && (a == 0) != (s_page_hidden != 0)) {
            InterlockedExchange(&s_page_hidden, a == 0);
            fprintf(stderr, "[BACKDROP] the page %s (RECOMP_SETUP_CAM)\n", a ? "shown" : "hidden");
        }
    }
    fclose(f);
}

int first_setup_backdrop_on(void)
{
    return s_bd == BD_RUNNING;
}

/* Scene 3 in place, once the front end has loaded under the hold. */
/* Her hand stand in place (to-do 329, the user 2026-12-02: "After she does her handstand, she lands offset to
 * her right (our left), and ends up popping back into her original position. Can we make it so she returns to her
 * original position more smoothly when landing?"): the scene moves her character during the hand stand toward
 * her track's third position key (-432 2304 473; ticks ~3401-3445 32 % of the way, ~3701-3717 to 72 %), where
 * the real opening has already cut to the bar; our seek back to the dance (MV_END) then put her back at once. Her
 * keys (slot 0's tracks [0x0076EF2C], 8 bytes each: +0 u16 type, +2 id; Berri = type 2, id 0x0F; position keys
 * [0x0076E890 + track * 4], count [0x0076F030 + track * 2], 8 bytes each: s16 x y z) all set to the first one, her
 * spot, so she does it in place and lands where she began; put back at the end (the New Game opening plays the
 * same scene data). */
#define BD_BERRI_ID 0x0Fu
static uint32_t s_pin_keys;             /* her keys while pinned (0 none) */
static int s_pin_n;
static int16_t s_pin_x[8], s_pin_z[8];  /* their x / z as loaded */

static void bd_pin_berri(int pin)
{
    if (!pin) {
        if (s_pin_keys && va_ok(s_pin_keys))
            for (int i = 0; i < s_pin_n; i++) {
                MEM16(s_pin_keys + (uint32_t)i * 8u) = (uint16_t)s_pin_x[i];
                MEM16(s_pin_keys + (uint32_t)i * 8u + 4u) = (uint16_t)s_pin_z[i];
            }
        s_pin_keys = 0;
        return;
    }
    {
        const uint32_t tracks = MEM32(0x0076EF2Cu);
        const int n = MEM8(0x0076EF28u);
        s_pin_keys = 0;
        for (int t = 0; va_ok(tracks) && t < n && t < 30; t++) {
            const uint32_t keys = MEM32(0x0076E890u + (uint32_t)t * 4u);
            const int k = MEM16(0x0076F030u + (uint32_t)t * 2u);
            if (MEM16(tracks + (uint32_t)t * 8u) != 2u || MEM8(tracks + (uint32_t)t * 8u + 2u) != BD_BERRI_ID
                || !va_ok(keys) || k < 2 || k > 8)
                continue;
            for (int i = 0; i < k; i++) {
                s_pin_x[i] = (int16_t)MEM16(keys + (uint32_t)i * 8u);
                s_pin_z[i] = (int16_t)MEM16(keys + (uint32_t)i * 8u + 4u);
                MEM16(keys + (uint32_t)i * 8u) = (uint16_t)s_pin_x[0];
                MEM16(keys + (uint32_t)i * 8u + 4u) = (uint16_t)s_pin_z[0];
            }
            s_pin_keys = keys;
            s_pin_n = k;
            fprintf(stderr, "[BACKDROP] her %d position keys at her spot (%d %d; the last was %d %d): the hand "
                    "stand in place\n", k, s_pin_x[0], s_pin_z[0], s_pin_x[k - 1], s_pin_z[k - 1]);
            return;
        }
        fprintf(stderr, "[BACKDROP] her position keys not found: the hand stand travels\n");
    }
}

static void bd_start(void)
{
    static const uint32_t args[5] = { BD_LEVEL, BD_SCENE, 0, 0, 0 };

    if (MEM32(LEVEL_NOW) != BD_LEVEL || MEM8(CUT_PLAYING) || MEM8(CUT_PENDING)) {
        fprintf(stderr, "[BACKDROP] not started: level %02X, a scene %u / pending %u\n",
                MEM32(LEVEL_NOW), MEM8(CUT_PLAYING), MEM8(CUT_PENDING));
        InterlockedExchange(&s_bd, BD_FAILED);
        return;
    }
    memcpy(s_bd_seen, (const void *)&MEM8(CUT_SEEN + BD_LEVEL * 8u), sizeof s_bd_seen);
    s_bd_last_lv = MEM8(CUT_LAST_LV);
    s_bd_last_sc = MEM8(CUT_LAST_SC);
    MEM8(FE_FADE) = 0xFFu;              /* black until our camera is on */
    if (MEM8(PAUSE_NOW) || MEM8(PAUSE_WANT)) {  /* the world runs for the scene (bd_frame) */
        fprintf(stderr, "[BACKDROP] the boot's pause lifted while it runs (%u / %u)\n",
                MEM8(PAUSE_WANT), MEM8(PAUSE_NOW));
        MEM8(PAUSE_NOW) = 0;
        MEM8(PAUSE_WANT) = 0;
        s_bd_unpaused = 1;
    }
    s_bd_cam_frames = s_bd_loops = 0;
    s_bd_fade_t0 = 0.0;
    s_clock_prev = -1;                  /* her moves (MV_*) from the scene's start */
    s_mv_last = MV_NONE;
    s_mv_left = MV_ALL;
    s_mv_rng = (uint32_t)GetTickCount64() * 2654435761u;
    s_mv_next = mv_pick();
    fprintf(stderr, "[BACKDROP] move: first %s\n", s_mv_name[s_mv_next]);
    s_orbit = s_orbit_v = s_nudge_yaw = s_nudge_pitch = 0.0f;   /* the camera gimmick at rest */
    s_orbit_back = 0;
    InterlockedExchange(&s_ms_nudge_x, 0);     /* the mouse's too (to-do 351) */
    InterlockedExchange(&s_ms_nudge_y, 0);
    InterlockedExchange(&s_ms_turn, 0);
    InterlockedExchange(&s_ms_fling, 0);
    s_fling_v = 0.0f;
    s_cam_t.QuadPart = 0;
    InterlockedExchange(&s_bd, BD_RUNNING);     /* before: its opening events are ours to filter */
    gcall(sub_0004EC10, g_eax, g_ecx, g_esi, 5, args);
    s_bd_started = 1;
    bd_pin_berri(1);                    /* to-do 329: the hand stand in place */
    if (MEM8(CUT_PLAYING) != 1 || MEM8(CUT_SCENE) != BD_SCENE) {
        fprintf(stderr, "[BACKDROP] scene %u of level %02X did not start (playing %u, scene %u)\n",
                BD_SCENE, BD_LEVEL, MEM8(CUT_PLAYING), MEM8(CUT_SCENE));
        InterlockedExchange(&s_bd, BD_FAILED);
        if (s_bd_unpaused) {
            MEM8(PAUSE_NOW) = 1;
            MEM8(PAUSE_WANT) = 1;
            s_bd_unpaused = 0;
        }
        return;
    }
    bd_tune(1);
    if (s_loop_fixed)
        fprintf(stderr, "[BACKDROP] Berri's room: scene %u of level %02X started in the boot hold "
                "(front-end state %u), loop %d -> %d\n", BD_SCENE, BD_LEVEL, MEM32(0x00776574u),
                s_loop_end, s_loop_start);
    else
        fprintf(stderr, "[BACKDROP] Berri's room: scene %u of level %02X started in the boot hold "
                "(front-end state %u), her moves at random\n", BD_SCENE, BD_LEVEL,
                MEM32(0x00776574u));
}

/* Each held frame: the scene still ours, the world running, the fade-in once
 * our camera draws. The boot pauses the world (0x001F69C0 sets the pause and
 * the wanted pause [0x007FA275] / [0x007FA274]; its end 0x001F6B20 clears
 * them): both 0 while the backdrop runs (equal: game_frame's compare starts no
 * pause or resume), both 1 again at its end. */
static void bd_frame(void)
{
    if (s_bd != BD_RUNNING)
        return;
    if (MEM8(PAUSE_NOW) || MEM8(PAUSE_WANT)) {
        if (!s_bd_unpaused++)
            fprintf(stderr, "[BACKDROP] the boot's pause lifted while it runs (%u / %u)\n",
                    MEM8(PAUSE_WANT), MEM8(PAUSE_NOW));
        MEM8(PAUSE_NOW) = 0;
        MEM8(PAUSE_WANT) = 0;
    }
    bd_tune_file();
    if (MEM32(LEVEL_NOW) != BD_LEVEL || MEM8(CUT_PLAYING) != 1 || MEM8(CUT_SCENE) != BD_SCENE) {
        fprintf(stderr, "[BACKDROP] the scene stopped by itself (level %02X, playing %u, scene %u): "
                "black behind the page\n", MEM32(LEVEL_NOW), MEM8(CUT_PLAYING), MEM8(CUT_SCENE));
        InterlockedExchange(&s_bd, BD_FAILED);
        MEM8(FE_FADE) = 0xFFu;
        if (s_bd_unpaused) {            /* the boot's pause back */
            MEM8(PAUSE_NOW) = 1;
            MEM8(PAUSE_WANT) = 1;
            s_bd_unpaused = 0;
        }
        return;
    }
    if (s_bd_cam_frames < BD_FADE_FRAMES) {
        MEM8(FE_FADE) = 0xFFu;
        return;
    }
    {
        LARGE_INTEGER t, f;
        double ms, a;
        QueryPerformanceCounter(&t);
        QueryPerformanceFrequency(&f);
        ms = (double)t.QuadPart * 1000.0 / (double)f.QuadPart;
        if (s_bd_fade_t0 <= 0.0) {
            s_bd_fade_t0 = ms;
            fprintf(stderr, "[BACKDROP] our camera is on (tick %d): fading in\n", (int)MEM32(CUT_NOW));
        }
        a = 1.0 - (ms - s_bd_fade_t0) / BD_FADE_MS;
        MEM8(FE_FADE) = (uint8_t)(a <= 0.0 ? 0 : a >= 1.0 ? 255 : (int)(a * 255.0));
    }
}

/* At full black: the scene ended as if it had no next part (nothing marked
 * seen, the last-scene bytes as they were), the pub's lighting set back, the
 * tune stopped. What follows starts as at any start (its own scene, the
 * movie or the menu). */
static void bd_exit(int boot_held)
{
    static const uint32_t names[3] = { 0x005D51A4u, 0x005D51B8u, 0x005D51C4u };
    const LONG was = InterlockedExchange(&s_bd, BD_OFF);
    uint32_t name = 0;

    if (!s_bd_started)
        return;
    s_bd_started = 0;
    bd_pin_berri(0);                    /* her keys as loaded (the New Game opening's) */
    if (MEM32(LEVEL_NOW) == BD_LEVEL && MEM8(CUT_PLAYING) == 1 && MEM8(CUT_SCENE) == BD_SCENE) {
        MEM8(CUT_NEXT_SCENE) = 0;
        MEM32(CUT_SEEK) = 0xFFFFFFFFu;
        gcall(sub_000507A0, 0, 0, 0, 0, NULL);
        memcpy((void *)&MEM8(CUT_SEEN + BD_LEVEL * 8u), s_bd_seen, sizeof s_bd_seen);
        MEM8(CUT_LAST_LV) = s_bd_last_lv;
        MEM8(CUT_LAST_SC) = s_bd_last_sc;
        fprintf(stderr, "[BACKDROP] scene %u ended (%d loops; playing now %u)\n", BD_SCENE,
                s_bd_loops, MEM8(CUT_PLAYING));
    } else
        fprintf(stderr, "[BACKDROP] the scene was not playing at the end (%s)\n",
                was == BD_FAILED ? "it had stopped" : "?");
    for (int i = 0; i < 3; i++)
        if (guest_str_is(names[i], "Frontend"))
            name = names[i];
    if (name && MEM32(LEVEL_NOW) == BD_LEVEL) {
        gcall(sub_0012B260, g_eax, g_ecx, g_esi, 0, NULL);
        gcall(sub_0012B1D0, g_eax, g_ecx, name, 0, NULL);
        fprintf(stderr, "[BACKDROP] the pub's lighting set \"Frontend\" again\n");
    } else
        fprintf(stderr, "[BACKDROP] the pub's lighting set not found (level %02X): left\n",
                MEM32(LEVEL_NOW));
    bd_tune(0);
    /* The boot's pause back as it set it (its end clears it); not when the boot
     * moved on by itself (its end may have cleared it already). */
    if (s_bd_unpaused && boot_held) {
        MEM8(PAUSE_NOW) = 1;
        MEM8(PAUSE_WANT) = 1;
        fprintf(stderr, "[BACKDROP] the boot's pause back\n");
    }
    s_bd_unpaused = 0;
}

/* 0x000501F0's entry (the clock step, esi = slot): the loop, with the game's
 * own seek (the batch after this frame's dispatcher jumps there). */
static void mv_seek(int to, int now, const char *what)
{
    MEM32(CUT_SEEK) = (uint32_t)to;
    s_clock_prev = -1;                  /* (the jump is not time passing) */
    s_bd_loops++;
    fprintf(stderr, "[BACKDROP] move: %s (tick %d -> %d)\n", what, now, to);
}

static void mv_note(int now, const char *what)
{
    fprintf(stderr, "[BACKDROP] move: %s (tick %d)\n", what, now);
}

/* The move after this one: one of the round's moves not done yet, at random; a
 * new round (all three again) never starts with the move just done. */
static int mv_pick(void)
{
    unsigned pool;
    int pick[3], n = 0;

    if (!s_mv_left)
        s_mv_left = MV_ALL;
    pool = s_mv_left;
    if (s_mv_last != MV_NONE && (pool & ~(1u << s_mv_last)))
        pool &= ~(1u << s_mv_last);
    for (int i = MV_DID_BEND; i <= MV_DID_LONG; i++)
        if (pool & (1u << i))
            pick[n++] = i;
    s_mv_rng = s_mv_rng * 1103515245u + 12345u;
    return pick[(s_mv_rng >> 16) % (unsigned)n];
}

/* Move `me` starts now (seek_to < 0: the scene runs into it) and the next one
 * is picked. */
static void mv_start(int me, int now, int seek_to)
{
    char what[160];

    s_mv_last = me;
    s_mv_left &= ~(1u << me);
    s_mv_next = mv_pick();
    snprintf(what, sizeof what, "%s%s (then %s)", seek_to < 0 && me == MV_DID_LONG ? "on into " : "",
             s_mv_name[me], s_mv_name[s_mv_next]);
    if (seek_to >= 0)
        mv_seek(seek_to, now, what);
    else
        mv_note(now, what);
}

/* Her moves in turn (see MV_*): at the clock step, the ticks passed since the
 * last step; nothing while a seek is pending or right after one lands. */
static void bd_moves(int now)
{
    const int prev = s_clock_prev;
#define PASSED(t) (prev < (t) && now >= (t))

    /* A seek pending or just landed, either way (320 -> 1128 jumps forward): the
     * next step only starts the count, so no point counts as passed by the jump. */
    if ((int32_t)MEM32(CUT_SEEK) != -1) {
        s_clock_prev = -1;
        return;
    }
    s_clock_prev = now;
    if (prev < 0 || now < prev)
        return;
    /* In tick order, every point passed this step (a slow frame can pass two);
     * a seek ends the step. */
    if (PASSED(MV_BEND)) {
        if (s_mv_next == MV_DID_LONG) {
            mv_start(MV_DID_LONG, now, MV_LONG);
            return;
        }
        if (s_mv_next != MV_DID_BEND) {
            mv_seek(680, now, "dance on (to the stretch)");
            return;
        }
        mv_start(MV_DID_BEND, now, -1);
    }
    if (PASSED(MV_STRETCH)) {
        if (s_mv_next != MV_DID_STRETCH) {
            mv_seek(150, now, "dance on");
            return;
        }
        mv_start(MV_DID_STRETCH, now, -1);
    }
    if (PASSED(MV_BACK)) {
        if (s_mv_next != MV_DID_LONG) {
            mv_seek(680, now, "back to the dance");
            return;
        }
        mv_start(MV_DID_LONG, now, -1);
    }
    if (PASSED(MV_END) || now >= MV_END + 30)   /* (never on to the scene's bar part) */
        mv_seek(150, now, "the hand stand done: back to the dance");
#undef PASSED
}

void first_setup_backdrop_clock(uint32_t slot)
{
    int now;

    if (s_bd != BD_RUNNING || slot != 0 || MEM8(CUT_SCENE) != BD_SCENE
        || MEM32(LEVEL_NOW) != BD_LEVEL)
        return;
    now = (int)MEM32(CUT_NOW);
    if (bd_log() && now >= 3300 && now <= MV_END + 30) {   /* her record through the hand stand (to-do 329) */
        const uint32_t c = MEM32(0x0084A5F8u) + 19u * 0x6D0u;
        fprintf(stderr, "[BACKDROP] berri tick %d pos %.1f %.1f %.1f / %.1f %.1f %.1f facing %.1f %d\n", now,
                (double)MEMF(c + 0x78u), (double)MEMF(c + 0x7Cu), (double)MEMF(c + 0x80u),
                (double)MEMF(c + 0x30u), (double)MEMF(c + 0x34u), (double)MEMF(c + 0x38u),
                (double)MEMF(c + 0x114u), (int)(int16_t)MEM16(c + 0x170u));
    }
    if (s_loop_fixed) {
        if (now < s_loop_end || (int32_t)MEM32(CUT_SEEK) != -1)
            return;
        MEM32(CUT_SEEK) = (uint32_t)s_loop_start;
        if (++s_bd_loops <= 2 || bd_log())
            fprintf(stderr, "[BACKDROP] loop %d: tick %d -> %d\n", s_bd_loops, now, s_loop_start);
        return;
    }
    bd_moves(now);
}

/* 0x0005E240 (an event of the scene about to run): its subtitles and speech
 * left out (the music is ours; the scene never waits for a voice). */
int first_setup_backdrop_drop(uint32_t slot, uint32_t rec)
{
    uint8_t cat;

    if (s_bd != BD_RUNNING || slot != 0 || !va_ok(rec))
        return 0;
    cat = MEM8(rec);
    /* To-do 549 (the user 2026-12-27: no music on the main menu after the setup): the scene's "Audio Effect 7" sets the game's
     * audio variable 15, the front end's music volume, to 0. Nothing set it back, so the menu's tune began at -76 dB. */
    if (cat == 0x05 && MEM16(rec + 2u) == 0x4Au && MEM8(rec + 5u) == 7u)
        return 1;
    return cat == 0x07 || cat == 0x0E || cat == 0x0F || cat == 0x10 || cat == 0x12
        || cat == 0x0B || cat == 0x13;
}

/* Where Berri's spot lands across the picture for camera yaw `yaw` (NDC x). */
static float bd_ndc_x(float yaw, float aspect)
{
    const float ax = BERRI_X - s_cam_pos[0], ay = BERRI_Y - s_cam_pos[1], az = BERRI_Z - s_cam_pos[2];
    const float p = s_cam_pitch * DEG, th = tanf(s_cam_fov * 0.5f * DEG) * aspect;
    const float dr = -ax * cosf(yaw) + az * sinf(yaw);
    const float df = ax * sinf(yaw) * cosf(p) + ay * sinf(p) + az * cosf(yaw) * cosf(p);
    return df > 1.0f ? dr / df / th : 1e9f;
}

/* Where her spot lands across a picture of this camera aspect: s_cam_frac at
 * 16:9 (the camera's aspect there is BD_ASPECT_16_9: the game's is the
 * picture's x 10/11), and at any other shape the same room between her and
 * the right edge as at 16:9 (in the view's tangent units), so her dance stays
 * in view and on the right: 4:3 ~0.61, 21:9 0.73 (capped); the page gets the rest. */
#define BD_ASPECT_16_9 (16.0f / 9.0f * 10.0f / 11.0f)

static float bd_frac(float aspect)
{
    float f = 1.0f - (1.0f - s_cam_frac) * BD_ASPECT_16_9 / aspect;
    /* at most 0.73: at 21:9 (0.78) her arm reached past the right edge at moments
     * (the user's pick, 2026-12-02: her further left on wide pictures) */
    return f < 0.55f ? 0.55f : f > 0.73f ? 0.73f : f;
}

/* Where her spot lands across a picture of this shape (width / height): the
 * setup's pages keep left of her (setup_pages.c setup_column). */
float first_setup_berri_at(float picture_aspect)
{
    return bd_frac(picture_aspect * 10.0f / 11.0f);
}

/* The yaw that puts her at bd_frac of the width (more yaw: she moves right). */
static float bd_yaw(float aspect)
{
    const float bearing = atan2f(BERRI_X - s_cam_pos[0], BERRI_Z - s_cam_pos[2]);
    const float want = 2.0f * bd_frac(aspect) - 1.0f;
    float lo = bearing - 10.0f * DEG, hi = bearing + 75.0f * DEG, mid = bearing;

    for (int i = 0; i < 40; i++) {
        mid = 0.5f * (lo + hi);
        if (bd_ndc_x(mid, aspect) < want)
            lo = mid;
        else
            hi = mid;
    }
    return mid;
}

/* A stick's axis beyond XInput's dead zone, -1..1. */
static float cam_axis(int v)
{
    const float dz = (float)XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE, a = (float)(v < 0 ? -v : v);
    const float f = a <= dz ? 0.0f : (a - dz) / (32767.0f - dz);
    return (v < 0 ? -1.0f : 1.0f) * (f > 1.0f ? 1.0f : f);
}

/* Slot 1's pad: the right stick and the buttons; 0 = none. */
static int cam_pad(float *rx, float *ry, unsigned *buttons)
{
    static const char *test;
    static int looked;
    XINPUT_STATE st;
    int slot;

    *rx = *ry = 0.0f;
    *buttons = 0;
    if (!looked) {
        test = getenv("RECOMP_MENU_PAD");
        looked = 1;
    }
    if (test) {
        FILE *f = _fsopen(test, "r", _SH_DENYNO);
        unsigned b = 0, lt = 0, rt = 0;
        int s[4] = { 0, 0, 0, 0 };
        if (f) {
            if (fscanf_s(f, "%x %u %u %d %d %d %d", &b, &lt, &rt, &s[0], &s[1], &s[2], &s[3]) < 1)
                b = 0;
            fclose(f);
        }
        *buttons = b;
        *rx = cam_axis(s[2]);
        *ry = cam_axis(s[3]);
        return 1;
    }
    slot = xbox_InputHostPadOfPort(0);
    if (slot < 0 || xbox_InputHostPadRead((DWORD)slot, &st) != ERROR_SUCCESS)
        return 0;
    *buttons = st.Gamepad.wButtons;
    *rx = cam_axis(st.Gamepad.sThumbRX);
    *ry = cam_axis(st.Gamepad.sThumbRY);
    return 1;
}

/* Once a frame (game thread): the stick's nudge, the bumpers' orbit, the click's
 * way back. Only while the setup's page is up (not in the end's vignette). */
static void cam_controls(void)
{
    static unsigned last_b;
    LARGE_INTEGER now, fq;
    float dt, rx = 0.0f, ry = 0.0f, k, want;
    unsigned b = 0;

    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&fq);
    dt = s_cam_t.QuadPart ? (float)((double)(now.QuadPart - s_cam_t.QuadPart) / (double)fq.QuadPart)
                          : 0.0f;
    s_cam_t = now;
    if (dt > 0.1f)
        dt = 0.1f;
    if (!s_active || s_ending || !cam_pad(&rx, &ry, &b)) {
        rx = ry = 0.0f;
        b = 0;
    }
    /* the mouse's drags (to-do 351): the left one as the stick, the right one's turn */
    if (s_active && !s_ending) {
        const float t = (float)InterlockedExchange(&s_ms_turn, 0) / 1000.0f;
        rx += (float)s_ms_nudge_x / 10000.0f;
        ry += (float)s_ms_nudge_y / 10000.0f;
        rx = rx < -1.0f ? -1.0f : rx > 1.0f ? 1.0f : rx;
        ry = ry < -1.0f ? -1.0f : ry > 1.0f ? 1.0f : ry;
        if (t != 0.0f) {
            s_orbit += t;
            s_orbit_back = 0;
        }
        /* the right drag's fling: caught by a press, started by a let go while moving */
        if (InterlockedExchange(&s_ms_catch, 0))
            s_fling_v = 0.0f;
        {
            const LONG f = InterlockedExchange(&s_ms_fling, 0);
            if (f) {
                s_fling_v = (float)f / 1000.0f;
                s_orbit_back = 0;
            }
        }
    } else {
        InterlockedExchange(&s_ms_turn, 0);
        InterlockedExchange(&s_ms_fling, 0);
        s_fling_v = 0.0f;
    }
    if ((b & XINPUT_GAMEPAD_RIGHT_THUMB) && !(last_b & XINPUT_GAMEPAD_RIGHT_THUMB)
        && (s_orbit != 0.0f || s_orbit_v != 0.0f || s_fling_v != 0.0f)) {
        s_orbit_back = 1;
        s_fling_v = 0.0f;
        fprintf(stderr, "[BACKDROP] camera: the stick's click, back from %.0f degrees\n", s_orbit);
    }
    last_b = b;
    k = 1.0f - expf(-CAM_NUDGE_EASE * dt);
    s_nudge_yaw += (-rx * CAM_NUDGE_YAW - s_nudge_yaw) * k;      /* right: look right */
    s_nudge_pitch += (ry * CAM_NUDGE_PITCH - s_nudge_pitch) * k; /* up: look up */
    want = ((b & XINPUT_GAMEPAD_RIGHT_SHOULDER) ? CAM_ORBIT_SPEED : 0.0f)
         - ((b & XINPUT_GAMEPAD_LEFT_SHOULDER) ? CAM_ORBIT_SPEED : 0.0f);
    if (want != 0.0f) {
        s_orbit_back = 0;
        s_fling_v = 0.0f;               /* the bumpers take over from a fling */
    }
    s_orbit_v += (want - s_orbit_v) * (1.0f - expf(-CAM_ORBIT_EASE * dt));
    if (fabsf(s_orbit_v) < 0.01f && want == 0.0f)
        s_orbit_v = 0.0f;
    s_orbit += s_orbit_v * dt;
    if (s_fling_v != 0.0f) {            /* turning on after the let go, slower and slower */
        s_orbit += s_fling_v * dt;
        s_fling_v *= expf(-MS_FLING_FRICTION * dt);
        if (fabsf(s_fling_v) < MS_FLING_STOP)
            s_fling_v = 0.0f;
    }
    if (s_orbit_back) {
        s_orbit_v = 0.0f;
        s_orbit -= s_orbit * (1.0f - expf(-CAM_RESET_EASE * dt));
        if (fabsf(s_orbit) < 0.05f) {
            s_orbit = 0.0f;
            s_orbit_back = 0;
        }
    }
    if (CAM_ORBIT_MAX < 180.0f && fabsf(s_orbit) > CAM_ORBIT_MAX) {
        s_orbit = s_orbit < 0.0f ? -CAM_ORBIT_MAX : CAM_ORBIT_MAX;
        s_orbit_v = 0.0f;
    } else if (s_orbit > 180.0f) {
        s_orbit -= 360.0f;
    } else if (s_orbit < -180.0f) {
        s_orbit += 360.0f;
    }
}

static void put_matrix(uint32_t va, const float *m)
{
    memcpy((void *)XBOX_PTR(va), m, 64);
}

/* Our view into viewport 0's render camera as camera_publish_matrices writes
 * it (photo_mode.c photo_render_begin, roll 0), its projection and planes;
 * passes: the game's visibility passes again from it (the draw's fallback). */
static void bd_put_view(int passes)
{
    const uint32_t rec = MEM32(0x0084A13Cu), cam = va_ok(rec) ? MEM32(rec + 0x144u) : 0;
    float w[16], v[16], t[16], f[3], r[3], u[3], pos[3], aspect, yaw, pitch;
    const float orbit = s_orbit * DEG;
    const float dx = s_cam_pos[0] - BERRI_X, dz = s_cam_pos[2] - BERRI_Z;
    int i, j;

    if (!va_ok(cam))
        return;
    if (s_cam_aspect_fixed > 0.5f)
        MEMF(cam + 0x108u) = s_cam_aspect_fixed;
    aspect = MEMF(cam + 0x108u);
    if (!(aspect > 0.5f && aspect < 5.0f))
        aspect = 16.0f / 9.0f;
    yaw = s_cam_yaw_fixed != 0.0f ? s_cam_yaw_fixed * DEG : bd_yaw(aspect);
    /* the camera gimmick: round her by the orbit (place and yaw alike: she keeps
     * her spot), then the stick's nudge */
    pos[0] = BERRI_X + dx * cosf(orbit) + dz * sinf(orbit);
    pos[1] = s_cam_pos[1];
    pos[2] = BERRI_Z - dx * sinf(orbit) + dz * cosf(orbit);
    yaw += orbit + s_nudge_yaw * DEG;
    pitch = (s_cam_pitch + s_nudge_pitch) * DEG;
    f[0] = sinf(yaw) * cosf(pitch);
    f[1] = sinf(pitch);
    f[2] = cosf(yaw) * cosf(pitch);
    r[0] = -cosf(yaw);
    r[1] = 0.0f;
    r[2] = sinf(yaw);
    u[0] = r[1] * f[2] - r[2] * f[1];
    u[1] = r[2] * f[0] - r[0] * f[2];
    u[2] = r[0] * f[1] - r[1] * f[0];
    for (i = 0; i < 3; i++) {
        w[i] = r[i];
        w[4 + i] = u[i];
        w[8 + i] = -f[i];
        w[12 + i] = pos[i];
    }
    w[3] = w[7] = w[11] = 0.0f;
    w[15] = 1.0f;
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++)
            v[4 * i + j] = w[4 * j + i];
        v[4 * i + 3] = 0.0f;
    }
    for (j = 0; j < 3; j++)
        v[12 + j] = -(w[12] * w[4 * j] + w[13] * w[4 * j + 1] + w[14] * w[4 * j + 2]);
    v[15] = 1.0f;
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++)
            t[4 * i + j] = v[4 * j + i];
    put_matrix(cam + 0x10u, v);
    put_matrix(rec + 0x40u, v);
    put_matrix(rec + 0x100u, t);
    put_matrix(cam + 0x50u, w);
    put_matrix(rec + 0x80u, w);
    MEMF(cam + 0x104u) = s_cam_fov;
    gcall(sub_003FB030, g_eax, cam, g_esi, 0, NULL);
    memcpy((void *)XBOX_PTR(rec + 0x148u), (const void *)XBOX_PTR(cam + 0x114u), 0x2A * 4);
    if (passes) {
        static const uint32_t zero = 0;
        const uint8_t cut = MEM8(CUT_BYTE);
        MEM8(CUT_BYTE) = 1;
        if (MEM32(0x0076FE00u) != 0 && MEM32(0x0076F79Cu) == 0)
            gcall(sub_00064A10, 0, g_ecx, g_esi, 0, NULL);
        gcall(sub_00081190, g_eax, g_ecx, g_esi, 0, NULL);
        gcall(sub_00068D10, g_eax, g_ecx, g_esi, 1, &zero);
        MEM8(CUT_BYTE) = cut;
    }
    if (s_bd_cam_frames == 0 || (bd_log() && s_bd_cam_frames % 600 == 0))
        fprintf(stderr, "[BACKDROP] camera at %.0f %.0f %.0f yaw %.1f pitch %.1f fov %.0f, aspect %.3f, "
                "Berri at %.2f of the width (%s)\n", s_cam_pos[0], s_cam_pos[1], s_cam_pos[2],
                yaw / DEG, s_cam_pitch, s_cam_fov, aspect, bd_frac(aspect),
                passes ? "at the draw" : "at the visibility pass");
}

/* 0x00064B00's entry (early = 1: after the cameras' update, before the
 * game's visibility passes) and the draw's top 0x002A3FD0 (0: only when the
 * early one did not run this frame, then with the passes). */
void first_setup_backdrop_view(int early)
{
    if (s_bd != BD_RUNNING) {
        s_bd_view_early = 0;
        return;
    }
    if (!early && s_bd_view_early) {
        s_bd_view_early = 0;
        return;
    }
    if (MEM32(LEVEL_NOW) != BD_LEVEL || MEM8(CUT_PLAYING) != 1 || MEM8(CUT_SCENE) != BD_SCENE
        || (int)MEM32(CUT_NOW) < BD_CAM_TICK || MEM32(0x0084A144u) != 0)
        return;
    cam_controls();                     /* (once a frame: the draw's call only without the early one) */
    bd_put_view(!early);
    s_bd_view_early = early;
    s_bd_cam_frames++;
    /* RECOMP_SETUP_CAM "trace 1": each frame's tick while the frame-dump flag file
     * (RECOMP_FB_DUMP_FLIPS) is there, to name the dumps' ticks (the seam's choice). */
    if (s_bd_trace) {
        static const char *flag;
        static int looked;
        if (!looked) {
            looked = 1;
            flag = getenv("RECOMP_FB_DUMP_FLIPS");
        }
        if (flag && GetFileAttributesA(flag) != INVALID_FILE_ATTRIBUTES)
            fprintf(stderr, "[BACKDROP] frame %d tick %d\n", s_bd_cam_frames, (int)MEM32(CUT_NOW));
    }
}

/* ── The pages (overlay thread) ──────────────────────────────────────────── */

static GpChoice s_q;                    /* the first question: 0 Yeah, alright, 1 Bug off */
static int s_q_was_yes;                 /* the cursor last frame (the frog on landing on No) */

#define LINE_R 0.906f                   /* the 298 box's line colour (game_page.cpp LOOK_LINE) */
#define LINE_G 0.906f
#define LINE_B 0.737f

static void mark_done(void)
{
    const char *v = settings_get("first_setup");
    if (v && !_stricmp(v, "done"))
        return;
    if (!settings_set("first_setup", "done"))
        fprintf(stderr, "[SETUP] first_setup = done not saved\n");
}

/* The end: the reversed sound and the vignette (page_ending); the release at
 * full black, under the skip's cover (the game thread, first_setup_boot_frame). */
static void setup_end(const char *how)
{
    mark_done();
    fprintf(stderr, "[SETUP] done (%s)%s\n", how,
            s_hold ? ": the end sound and the vignette, then the boot goes on" : "");
    InterlockedExchange(&s_exit_ask, 0);
    InterlockedExchange(&s_exit_done, 0);
    end_play();
    InterlockedExchange(&s_ending, 1);
}

/* The vignette closing with the sound (black at END_BLACK_S); then, held, black
 * until the game thread has ended the scene and put the cover up (two more
 * frames: the cover is read at the top of the overlay's frame), the page
 * closes. From the console (no hold) it opens again over 0.3 s and closes. */
static int page_ending(unsigned w, unsigned h)
{
    static int done_frames;
    const float t = end_time();
    float x = t / END_BLACK_S, closed;

    if (x > 1.0f)
        x = 1.0f;
    closed = x * x;                     /* slow, then faster: with the sound's swell */
    if (!s_hold && !s_exit_done && !s_exit_ask) {
        if (x >= 1.0f) {
            float back = (t - END_BLACK_S) / 0.3f;
            if (back >= 1.0f) {
                fprintf(stderr, "[SETUP] the vignette opened again (no hold): the page closes\n");
                InterlockedExchange(&s_ending, 0);
                InterlockedExchange(&s_active, 0);
                return 0;
            }
            closed = 1.0f - back;
        }
        setup_vignette_draw(closed, w, h);
        return 1;
    }
    setup_vignette_draw(closed, w, h);
    if (x >= 1.0f && !s_exit_ask) {
        done_frames = 0;
        fprintf(stderr, "[SETUP] the vignette is black (%.2f s into the end sound)\n", t);
        InterlockedExchange(&s_exit_ask, 1);
    }
    if (s_exit_done && ++done_frames > 2) {
        InterlockedExchange(&s_ending, 0);
        InterlockedExchange(&s_active, 0);
        return 0;
    }
    return 1;
}

static void text_style(GpText *t, int font, float size, float alpha)
{
    memset(t, 0, sizeof *t);
    t->font = font;
    t->size = size;
    t->r = LINE_R;
    t->g = LINE_G;
    t->b = LINE_B;
    t->a = alpha;
    t->glow = 3;
    t->strength = 0.9f;
    t->halo = 1.0f;
    t->align = GP_ALIGN_CENTRE;
}

/* The question in a column on the left, Berri's dance clear on the right (the user,
 * 2026-12-02; setup_pages.c setup_column), as every setup page: gp_choice (the
 * look of gp_question, its answers one under the other where the column is narrow). */
static int page_question(unsigned w, unsigned h)
{
    const char *ans[2];
    GpText t;
    int a;

    if (s_fresh) {
        gp_choice_open(&s_q, 0);        /* the cursor on "Yeah, alright" first */
        s_q.quiet = 2;                  /* "Only the frog" on Bug off (the user, 2026-12-02) */
        s_fresh = 0;
        s_q_was_yes = 1;
    }
    setup_column(w, h, 0, s_q.alpha);
    ans[0] = gp_tr(N_("Yeah, alright"));
    ans[1] = gp_tr(N_("Bug off"));
    a = gp_choice(&s_q, gp_tr(N_("Take a second to configure\nyour game, won't ya?")), ans, 2);
    if (s_returning) {
        const char *wb = gp_tr(N_("Welcome back"));
        const float room = 1.8f * gp_half_width();
        float tw;
        text_style(&t, GP_FONT_TITLE, 60.0f, s_q.alpha);
        t.r = 0.866f; t.g = 0.735f; t.b = 0.452f;   /* the board titles' gold */
        tw = gp_text_width(wb, &t);
        if (tw > room)
            t.size *= room / tw;
        gp_text(0.0f, 215.0f + s_q.lift, wb, &t);
    }
    /* While "Bug off" has the cursor: where to run it again (the user, section 1). */
    if (s_q.cursor == 1 && s_q.answer == GP_CHOICE_NONE) {
        const float room = 1.9f * gp_half_width();
        text_style(&t, GP_FONT_TEXT, 26.0f, s_q.alpha * 0.9f);
        t.glow = 1;
        t.strength = 0.5f;
        gp_text_wrapped(0.0f, s_q.bottom - 90.0f, room < 1120.0f ? room : 1120.0f,
                        gp_tr(N_("You can run this setup again any time: tick Set Up Wizard in the "
                                 "launcher's Settings tab")), &t, 1.0f);  /* centred: x = the middle */
    }
    /* The frog each time the cursor lands on "Bug off" (pad, keys or the mouse; the
     * page's move sound not with it), never as the page opens on "Yeah, alright" nor on
     * the choice itself (the user, 2026-12-02). Chosen: done at once (section 7). */
    if (s_q.answer == GP_CHOICE_NONE && s_q.cursor == 1 && s_q_was_yes)
        frog_play();
    s_q_was_yes = s_q.cursor == 0;
    if (s_q.answer == 1)
        mark_done();
    if (a == 1) {
        setup_end("Bug off: settings untouched");
        return 1;                       /* the end's vignette on this page */
    }
    if (a == 0) {
        fprintf(stderr, "[SETUP] Yeah, alright: the next pages\n");
        setup_pages_start();
        InterlockedExchange(&s_page, PAGE_NEXT);
        return 1;
    }
    if (a == GP_CHOICE_BACK)
        s_fresh = 1;                    /* nothing behind it: the question again */
    return 1;
}

/* Gameplay Experience, Custom, Gameplay Look and the last page (setup_pages.c). */
static int page_next(unsigned w, unsigned h)
{
    switch (setup_pages_frame(w, h)) {
    case SETUP_PAGES_BACK:              /* B on Gameplay Experience: the question again */
        s_fresh = 1;
        InterlockedExchange(&s_page, PAGE_QUESTION);
        break;
    case SETUP_PAGES_DONE:
        setup_end(setup_pages_summary());
        break;                          /* the end's vignette from the next frame */
    default:
        break;
    }
    return 1;
}

/* To-do 351: where the mouse's camera drags may start this frame (see MS_*): right
 * of the page's column (the last frame's setup_column_right), in back-buffer pixels,
 * and the pixels of a page unit. Overlay thread, before the page is drawn. */
static void mouse_cam(unsigned w)
{
    const float half = gp_picture_half_width(), right = setup_column_right();
    const float unit = half > 0.0f ? 0.5f * (float)w / half : 1.0f;

    InterlockedExchange(&s_ms_unit_mpx, (LONG)(unit * 1000.0f));
    InterlockedExchange(&s_ms_left_px, s_ending || s_page_hidden || right > 1e8f ? MS_NO_DRAGS
                                       : (LONG)(0.5f * (float)w + right * unit));
}

static double ms_now(void)
{
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&f);
    return (double)t.QuadPart / (double)f.QuadPart;
}

/* The right drag's turn as it was let go (degrees / s): over its last tenth of a
 * second; 0 if the pointer had stopped before (menu_mouse.cpp drag_speed). */
static float ms_turn_speed(void)
{
    int last, first;
    double dt;

    if (s_tk_n < 2)
        return 0.0f;
    last = (s_tk_n - 1) % 8;
    first = last;
    if (ms_now() - s_tk_t[last] > 0.08)
        return 0.0f;
    for (int k = 1; k < 8 && k < s_tk_n; k++) {
        const int i = (s_tk_n - 1 - k) % 8;
        if (s_tk_t[last] - s_tk_t[i] > 0.1)
            break;
        first = i;
    }
    dt = s_tk_t[last] - s_tk_t[first];
    return dt > 0.012 ? (float)((s_tk_deg[last] - s_tk_deg[first]) / dt) : 0.0f;
}

static void ms_turn_note(void)
{
    s_tk_t[s_tk_n % 8] = ms_now();
    s_tk_deg[s_tk_n % 8] = s_tk_sum;
    s_tk_n++;
}

int first_setup_cam_takes(float x, float y, int kind)
{
    (void)y;
    if (!s_active || s_ending || s_bd != BD_RUNNING || x <= (float)s_ms_left_px)
        return 0;
    InterlockedExchange(&s_ms_catch, 1);        /* a fling still turning stops under the hand */
    if (kind == 2) {
        s_tk_n = 0;
        s_tk_sum = 0.0f;
        ms_turn_note();
    }
    fprintf(stderr, "[BACKDROP] camera: the mouse's %s at %.0f %.0f (the pointer held and hidden)\n",
            kind == 1 ? "left drag (nudge)" : "right drag (turn)", x, y);
    return 1;
}

int first_setup_cam_drag(int kind, float dx, float dy)
{
    const float unit = (float)s_ms_unit_mpx / 1000.0f;

    if (!s_active || s_ending || unit <= 0.0f)
        return 0;
    if (kind == 1) {
        float nx = dx / (unit * MS_NUDGE_FULL), ny = -dy / (unit * MS_NUDGE_FULL);  /* y down here */
        nx = nx < -1.0f ? -1.0f : nx > 1.0f ? 1.0f : nx;
        ny = ny < -1.0f ? -1.0f : ny > 1.0f ? 1.0f : ny;
        InterlockedExchange(&s_ms_nudge_x, (LONG)(nx * 10000.0f));
        InterlockedExchange(&s_ms_nudge_y, (LONG)(ny * 10000.0f));
    } else {
        const float turn = -(dx / unit) * MS_TURN_DEG;
        InterlockedExchangeAdd(&s_ms_turn, (LONG)(turn * 1000.0f));
        s_tk_sum += turn;
        ms_turn_note();
    }
    return 1;
}

void first_setup_cam_end(int kind)
{
    float v;

    if (kind == 1) {
        InterlockedExchange(&s_ms_nudge_x, 0);
        InterlockedExchange(&s_ms_nudge_y, 0);
        fprintf(stderr, "[BACKDROP] camera: the mouse's nudge let go\n");
        return;
    }
    v = ms_turn_speed();
    if (fabsf(v) >= MS_FLING_MIN && s_active && !s_ending) {
        v = v > MS_FLING_MAX ? MS_FLING_MAX : v < -MS_FLING_MAX ? -MS_FLING_MAX : v;
        InterlockedExchange(&s_ms_fling, (LONG)(v * 1000.0f));
        fprintf(stderr, "[BACKDROP] camera: the mouse's turn let go moving: fling %.0f deg/s\n", v);
    } else {
        fprintf(stderr, "[BACKDROP] camera: the mouse's turn let go (%.0f deg/s: no fling)\n", v);
    }
}

static int setup_page(void *user, unsigned w, unsigned h)
{
    (void)user;
    s_drawn_ms = (LONGLONG)GetTickCount64();
    if (!s_active) {
        InterlockedExchange(&s_ms_left_px, MS_NO_DRAGS);
        return 0;
    }
    mouse_cam(w);
    if (s_ending)
        return page_ending(w, h);
    if (s_page_hidden)
        return 1;
    return s_page == PAGE_NEXT ? page_next(w, h) : page_question(w, h);
}

static void setup_start(void)
{
    setup_pages_reset();
    s_fresh = 1;
    s_page = PAGE_QUESTION;
    s_drawn_ms = 0;
    InterlockedExchange(&s_ending, 0);
    InterlockedExchange(&s_exit_ask, 0);
    InterlockedExchange(&s_exit_done, 0);
    InterlockedExchange(&s_active, 1);
}

/* Game thread: the page up while the setup is (F2 or the console can take its
 * place for a while: it opens again once they close). 0 = never drawn in
 * PAGE_WAIT_MS (no overlay?): give up. */
static int keep_page_up(void)
{
    static ULONGLONG first_try, last_try;
    const ULONGLONG now = GetTickCount64();

    if (!first_try)
        first_try = now;
    if (s_drawn_ms && now - (ULONGLONG)s_drawn_ms < 500u)
        return 1;
    if (!s_drawn_ms && now - first_try > PAGE_WAIT_MS)
        return 0;
    if (now - last_try >= 250u && !game_page_up()) {
        last_try = now;
        if (game_page_open(setup_page, NULL, "first-time setup") && s_drawn_ms)
            fprintf(stderr, "[SETUP] the page opened again\n");
    }
    return 1;
}

/* ── The boot (game thread) ──────────────────────────────────────────────── */

int first_setup_boot_movie(void)
{
    static int asked;
    if (asked++ || !s_wanted)
        return 0;
    InterlockedExchange(&s_hold, 1);
    fprintf(stderr, "[SETUP] the boot is held in the intro movie's place\n");
    frog_load();                        /* the sounds made now, not at the answers */
    end_load();
    fflush(stderr);
    return 1;
}

/* The boot's update without its press skip: input, frame_background_update. */
static void hold_tick(void)
{
    const uint32_t r_eax = g_eax, r_ecx = g_ecx, r_edx = g_edx, r_ebx = g_ebx;
    const uint32_t r_esi = g_esi, r_edi = g_edi, r_esp = g_esp;

    g_esp -= 4; MEM32(g_esp) = 1;
    g_esp -= 4; MEM32(g_esp) = 0;       /* return address */
    sub_0004E020();
    g_esp = r_esp;
    g_esp -= 4; MEM32(g_esp) = 0;
    sub_002A37B0();
    g_eax = r_eax; g_ecx = r_ecx; g_edx = r_edx; g_ebx = r_ebx;
    g_esi = r_esi; g_edi = r_edi; g_esp = r_esp;
}

static uint32_t front_end_left(void)
{
    const uint32_t r_eax = g_eax, r_ecx = g_ecx, r_edx = g_edx, r_esp = g_esp;
    uint32_t left;

    g_esp -= 4; MEM32(g_esp) = 3;
    g_esp -= 4; MEM32(g_esp) = 0;
    sub_0005F5F0();
    g_esp -= 4; MEM32(g_esp) = g_eax;
    g_esp -= 4; MEM32(g_esp) = 0;
    sub_0005FD30();
    left = g_eax;
    g_eax = r_eax; g_ecx = r_ecx; g_edx = r_edx; g_esp = r_esp;
    return left;
}

static int s_fade_hold;                 /* the setup ended before the front end loaded: black until it has */

int first_setup_boot_frame(uint32_t rec)
{
    static int loaded, s_shown;
    static ULONGLONG held_at;

    if (!s_hold)
        return FIRST_SETUP_NONE;
    if (!held_at)
        held_at = GetTickCount64();
    if (MEM32(rec) != 1u) {             /* something else moved the boot on */
        fprintf(stderr, "[SETUP] the boot left state 1 (%u) while held: let go\n", MEM32(rec));
        bd_exit(0);
        InterlockedExchange(&s_hold, 0);
        InterlockedExchange(&s_active, 0);
        return FIRST_SETUP_NONE;
    }
    /* The release before this frame's tick: the boot's own update runs this frame
     * instead (never both in one frame). */
    if (s_release && !s_bank_wait && s_audio_want < 0 && !s_fade_hold) {
        InterlockedExchange(&s_release, 0);
        InterlockedExchange(&s_hold, 0);
        fprintf(stderr, "[SETUP] the boot goes on as a normal start (%llu s held): %s\n",
                (unsigned long long)((GetTickCount64() - held_at) / 1000u),
                !strcmp(settings_get("skip_intro"), "1") ? "Skip Intro" : "the intro movie");
        fflush(stderr);
        return FIRST_SETUP_RELEASED;
    }
    hold_tick();
    /* The page at once: it needs nothing of the front end (the kit reads the fonts
     * from the player's files; the menu sounds' bank is in since main_init). At a
     * first start the front end's load (the hard-disk copies with it) can take a
     * while, which the movie covers at other starts. */
    if (!s_shown) {
        s_shown = 1;
        fprintf(stderr, "[SETUP] the setup's page (the front end loads underneath)\n");
        setup_start();
    }
    /* Berri's dance as soon as the pub level is in (to-do 330, the user 2026-12-02: "Can we
     * also try to fix the black at the beginning where she is not on screen? I'd really
     * prefer it to start with her dancing"): level 0x1D, no level load running, which is
     * the hold's first frame (the boot loaded the pub before it), not after the whole front
     * end's load: that goes on underneath for ~40 s without the sound banks' hard-disk cache
     * (a new player), the question over black all that time. The pub's own lighting set
     * ("Frontend") is loaded before the hold and nothing loads one during the copy, so her
     * room's set stays; her tune plays at once (its bank is in) and is started again at the
     * load's end without a break (seen 2026-12-02: shots every 2 s and a WAV through the
     * load, which took 37-40 s, as without her). RECOMP_BACKDROP_EARLY=0: after the load. */
    {
        static int early = -1, tried;
        if (early < 0) {
            const char *e = getenv("RECOMP_BACKDROP_EARLY");
            early = !(e && *e == '0');
        }
        if (early && !tried && !loaded && s_active && !s_ending && MEM32(LEVEL_NOW) == BD_LEVEL
            && !MEM8(0x0076EC82u) && !MEM8(0x00771130u) && !MEM8(0x007819D6u)) {
            tried = 1;
            fprintf(stderr, "[SETUP] the pub level is in (%llu ms held): Berri's room now, the front end "
                    "still loading\n", (unsigned long long)(GetTickCount64() - held_at));
            bd_start();
        }
    }
    if (!loaded && !front_end_left()) {
        loaded = 1;
        fprintf(stderr, "[SETUP] the front end has loaded (%llu ms held)\n",
                (unsigned long long)(GetTickCount64() - held_at));
        /* Berri's dance (report b sections 2.1 and 2.6): from here, as it needs the
         * pub level and its scenes. Not once the end has begun. */
        if (s_active && !s_ending) {
            if (s_bd == BD_RUNNING)
                bd_tune(1);             /* (started early: the tune again, its bank in now) */
            else
                bd_start();
        }
    }
    bd_frame();
    /* The vignette is black: the scene ended, the cover up, then the release
     * (next frame, above). */
    if (s_exit_ask && !s_exit_done) {
        bd_exit(1);
        conker_SetupCover(300.0, 400.0);
        InterlockedExchange(&s_release, 1);
        InterlockedExchange(&s_exit_done, 1);
        fprintf(stderr, "[SETUP] black: the cover is up, the boot goes on next frame\n");
        /* Ended before the front end has loaded (Berri's room is up from the hold's start,
         * to-do 330): the boot stays held until the load is done, under the black cover
         * (re-armed each held frame; else her empty room stayed on screen, the world paused
         * again, until the menu ~20 s later; the front end's fade [0x006BCFE8] does not
         * draw here), then goes on (the release, above). */
        if (!loaded) {
            s_fade_hold = 1;
            fprintf(stderr, "[SETUP] the front end is still loading: black until it has\n");
        }
    }
    if (s_fade_hold) {
        if (!loaded) {
            conker_SetupCover(300.0, 400.0);
            return FIRST_SETUP_HELD;
        }
        s_fade_hold = 0;
        fprintf(stderr, "[SETUP] the front end has loaded: the boot goes on\n");
    }
    if (banks_busy() || s_release)      /* (the release: next frame, above) */
        return FIRST_SETUP_HELD;
    if (s_active && !keep_page_up()) {
        fprintf(stderr, "[SETUP] the page was never drawn in %u s: the boot goes on without it\n",
                PAGE_WAIT_MS / 1000u);
        bd_exit(1);
        InterlockedExchange(&s_active, 0);
        InterlockedExchange(&s_release, 1);     /* next frame */
    }
    return FIRST_SETUP_HELD;
}

/* ── The console ─────────────────────────────────────────────────────────── */

int first_setup_open_now(void)
{
    /* (one F2 or the console closed stays open in s_active: it can be opened again) */
    if (s_hold || (s_active && game_page_up()))
        return 0;
    setup_start();
    if (!game_page_open(setup_page, NULL, "first-time setup (console)")) {
        InterlockedExchange(&s_active, 0);
        return 0;
    }
    fprintf(stderr, "[SETUP] opened from the console (no hold: start-only keys from the next "
            "start)\n");
    return 1;
}

int first_setup_again(void)
{
    const int ok = settings_set("first_setup", "again");
    fprintf(stderr, "[SETUP] first_setup = again%s\n", ok ? ": at the next start" : " not saved");
    return ok;
}

const char *first_setup_state(void)
{
    static char line[320];
    sprintf_s(line, sizeof line, "first_setup = %s; at this start: %s (%s); %s player; %s; "
              "backdrop %s (tick %d, %d loops)",
              settings_get("first_setup"), s_wanted ? "ran / runs" : "not run", s_why,
              s_returning ? "returning" : "new",
              s_hold ? (s_active ? "the boot is held, the page is up" : "the boot is held")
                     : s_active ? "the page is up (from the console)" : "not up",
              s_bd == BD_RUNNING ? "on" : s_bd == BD_FAILED ? "failed" : "off",
              s_bd == BD_RUNNING ? (int)MEM32(CUT_NOW) : -1, s_bd_loops);
    return line;
}
