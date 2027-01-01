/* The Jukebox's table and what is open (to-do 518; docs/research/plans-after-1.2.0/518-jukebox.md).
 *
 * The user (2026-12-25): "Story music first", plain draft titles by Claude ("I change what I like").
 * The 95 tunes of the story's looping music banks (m_*, debug_tools.c's s_tune_banks) with a title,
 * the chapter and the part a save must have reached. The titles come from the game's internal names
 * (the comments); where each one plays was seen in old run logs for 23 of them, the rest
 * follows the name and the bank. A tune also opens when the game itself plays it (jukebox_heard_frame),
 * so a part set too late here never keeps back a tune the player has heard.
 *
 * What is open is for every save and kept for good, as the outfits' unlocks: <save dir>\jukebox.txt,
 * "part <n>" (the furthest part of any save, counted over all chapters) and "heard <tune> <name>".
 * RECOMP_JUKEBOX_ALL=1 opens every tune for the run (tests; nothing written). */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "jukebox.h"
#include "debug_tools.h"
#include "edit_save.h"
#include "menu_layout.h"
#include "settings.h"
#include "ui_text.h"
#include "game_page.h"
#include "juke_play.h"
#include "warp.h"

static const JukeboxTune s_tunes[] = {
    {  34, -1,  0, N_("The pub") },                                       /* pub */
    { 121, -1,  0, N_("Berri's dance") },                                 /* berrikid */
    { 171, -1,  0, N_("Multiplayer menus 1") },                           /* frontend_multi_phaseA */
    { 172, -1,  0, N_("Multiplayer menus 2") },                           /* frontend_multi_phaseB */
    { 173, -1,  0, N_("Multiplayer menus 3") },                           /* frontend_multi_phaseC */
    { 279, -1,  0, N_("After the match") },                               /* frontend_stats_tune */
    { 111,  0,  1, N_("The scarecrow") },                                 /* birdytoon */
    {   1,  1,  1, N_("The field") },                                     /* newwind */
    {   2,  1,  1, N_("Sad bees") },                                      /* sadbees */
    {   3,  1,  1, N_("Angry wasps 1") },                                 /* badbees1 */
    { 201,  1,  1, N_("Angry wasps 2") },                                 /* badbees2_loop */
    { 151,  1,  1, N_("Happy bees") },                                    /* happybees */
    {  53,  1,  2, N_("The poo") },                                       /* poo */
    {  98,  1,  4, N_("The bulls") },                                     /* bullshit1 */
    { 237,  1,  7, N_("The wasps' cavern") },                             /* music_windy_bee_cavern */
    {  10,  1,  8, N_("Relief 1") },                                      /* pissing */
    {  15,  2,  1, N_("Inside Bat's Tower") },                            /* dogtower */
    {  13,  2,  1, N_("The dogfish 1") },                                 /* dogfish1 */
    { 239,  2,  1, N_("The dogfish 2") },                                 /* windy_dfzone */
    { 270,  2,  1, N_("Angry wasps 3") },                                 /* badbees2_batstower */
    { 152,  2,  5, N_("Backing") },                                       /* backing */
    { 240,  2,  5, N_("The keep") },                                      /* windy_keepmon_loop */
    {  55,  2,  7, N_("Drunk") },                                         /* drunk1 */
    { 274,  2,  7, N_("Relief 2") },                                      /* windy_pissing_batstower */
    {  57,  2,  9, N_("The bullfish is loose") },                         /* bullFloose */
    {  58,  2,  9, N_("The bullfish 1") },                                /* bullFeat1 */
    {  59,  2,  9, N_("The bullfish 2") },                                /* bullFeat2 */
    { 150,  3,  1, N_("Outside the barn") },                              /* barnoutside */
    { 202,  3,  2, N_("Inside the barn") },                               /* inbarn4_loop */
    { 119,  3,  2, N_("The pitchfork") },                                 /* frankin2 */
    { 103,  3,  6, N_("The haybot 1") },                                  /* bighayfight */
    { 104,  3,  6, N_("The haybot 2") },                                  /* terminboss */
    { 245,  3,  6, N_("The flooded pit 1") },                             /* windy_wires_1 */
    { 246,  3,  6, N_("The flooded pit 1a") },                            /* windy_wires_1a */
    { 247,  3,  6, N_("The flooded pit 1b") },                            /* windy_wires_1b */
    { 248,  3,  6, N_("The flooded pit 2") },                             /* windy_wires_2 */
    { 249,  3,  6, N_("The flooded pit 2a") },                            /* windy_wires_2a */
    { 250,  3,  6, N_("The flooded pit 2b") },                            /* windy_wires_2b */
    { 251,  3,  6, N_("The flooded pit 3") },                             /* windy_wires_3 */
    { 252,  3,  6, N_("The flooded pit 3a") },                            /* windy_wires_3a */
    { 253,  3,  6, N_("The flooded pit 3b") },                            /* windy_wires_3b */
    { 182,  4,  2, N_("Great Mighty Poo: opening") },                     /* sloprano_pooarpegio */
    { 176,  4,  2, N_("Great Mighty Poo: verse 1, start") },              /* sloprano_verse01_intro */
    { 177,  4,  2, N_("Great Mighty Poo: verse 1") },                     /* sloprano_verse01_loop */
    { 185,  4,  2, N_("Great Mighty Poo: verse 1b") },                    /* sloprano_verse01_loop_B */
    { 178,  4,  2, N_("Great Mighty Poo: verse 2, start") },              /* sloprano_verse02_intro */
    { 179,  4,  2, N_("Great Mighty Poo: verse 2") },                     /* sloprano_verse02_loop */
    { 186,  4,  2, N_("Great Mighty Poo: verse 2b") },                    /* sloprano_verse02_loop_B */
    { 180,  4,  2, N_("Great Mighty Poo: verse 3, start") },              /* sloprano_verse03_intro */
    { 181,  4,  2, N_("Great Mighty Poo: verse 3") },                     /* sloprano_verse03_loop */
    { 187,  4,  2, N_("Great Mighty Poo: verse 3b") },                    /* sloprano_verse03_loop_B */
    {  73,  4,  2, N_("Great Mighty Poo: end 1") },                       /* pooend1 */
    {  74,  4,  2, N_("Great Mighty Poo: end 2") },                       /* pooend2 */
    { 183,  4,  3, N_("After the song 1") },                              /* sloprano_poocoda */
    { 184,  4,  3, N_("After the song 2") },                              /* sloprano_poocoda_loop */
    {  88,  5,  2, N_("The dinosaur") },                                  /* uggadino */
    {  61,  5,  5, N_("Rock Solid 1") },                                  /* rocksolid2 */
    { 205,  5,  5, N_("Rock Solid 2") },                                  /* ugabuga_rocksolid2_A */
    { 128,  5,  5, N_("The weasel boss") },                               /* weasboss */
    {  94,  5,  6, N_("The bomb run") },                                  /* bombrun */
    { 259,  5,  6, N_("The bomb run 1") },                                /* bomb_run_1 */
    { 261,  5,  6, N_("The bomb run 3") },                                /* bomb_run_3 */
    { 262,  5,  6, N_("The bomb run 4") },                                /* bomb_run_4 */
    { 263,  5,  6, N_("The bomb run 5") },                                /* bomb_run_5 */
    { 264,  5,  6, N_("The bomb run 6") },                                /* bomb_run_6 */
    {  65,  5,  7, N_("The lava chase") },                                /* lavachase */
    {  64,  5,  7, N_("The lava race") },                                 /* lavarace */
    {  27,  5,  8, N_("The arena") },                                     /* ugarena1 */
    {   9,  5,  6, N_("The brontosaurus") },                              /* bronto */
    { 255,  5,  6, N_("The brontosaurus, muffled") },                     /* bronto_lowpass */
    { 130,  5,  8, N_("Goodbye, raptor") },                               /* byebyerapt */
    {  90,  6,  2, N_("Conker the bat") },                                /* conkbat */
    {  91,  6,  2, N_("Inside the mansion") },                            /* insidehouse */
    {  93,  6,  3, N_("Zombies") },                                       /* zombatk */
    {  33,  7,  1, N_("The harbour") },                                   /* harbour */
    { 135,  7,  2, N_("The eel") },                                       /* harboureel */
    {  79,  7,  2, N_("The electricity") },                               /* leccy1 */
    {  44,  7,  4, N_("The bunker") },                                    /* bunker2 */
    {  45,  7,  4, N_("In the bunker 1") },                               /* bunkstab1 */
    {  48,  7,  4, N_("In the bunker 2") },                               /* bunkstab4 */
    {  49,  7,  4, N_("In the bunker 3") },                               /* bunkstab5 */
    { 102,  7, 11, N_("The last fight of the war") },                     /* warboss */
    { 101,  7, 12, N_("The submarines") },                                /* subshoot */
    { 136,  7, 12, N_("The way back") },                                  /* warreturn */
    { 265,  7, 12, N_("The way back 1") },                                /* warreturn_1 */
    { 266,  7, 12, N_("The way back 2") },                                /* warreturn_2 */
    { 267,  7, 12, N_("The way back 3") },                                /* warreturn_3 */
    { 268,  7, 12, N_("The way back 4") },                                /* warreturn_4 */
    { 227,  8,  2, N_("The bank lobby 1") },                              /* heist_inter_banklob_1 */
    { 228,  8,  2, N_("The bank lobby 2") },                              /* heist_inter_banklob_2 */
    { 229,  8,  2, N_("The bank lobby 3") },                              /* heist_inter_banklob_3 */
    { 230,  8,  2, N_("The bank lobby 4") },                              /* heist_inter_banklob_4 */
    { 231,  8,  2, N_("The bank lobby: the button") },                    /* heist_inter_banklob_button */
    { 232,  8,  2, N_("The bank lobby: the scene") },                     /* heist_inter_banklob_cutscene */
    { 142,  8,  4, N_("The ending") },                                    /* ending3 */
};
#define JUKE_N ((int)(sizeof s_tunes / sizeof s_tunes[0]))

static volatile LONG s_heard[JUKE_N];   /* 1 = heard in play */
static volatile LONG s_part;            /* the furthest part of any save (from 1, over all chapters) */
static volatile LONG s_read;            /* the file read (once) */
static volatile LONG s_lock;            /* the file */

int jukebox_count(void)
{
    return JUKE_N;
}

const JukeboxTune *jukebox_tune(int i)
{
    return i >= 0 && i < JUKE_N ? &s_tunes[i] : NULL;
}

const char *jukebox_title(int tune)
{
    for (int i = 0; i < JUKE_N; i++)
        if (s_tunes[i].tune == tune)
            return s_tunes[i].title;
    return NULL;
}

/* ---- playing (to-do 518) ---- */

static volatile LONG s_play_cat = -2;

const char *jukebox_refused(void)
{
    const char *level = conker_WarpLevelName(conker_Level());

    if (conker_LevelLoading())
        return gp_tr(N_("Not while a level loads."));
    if (conker_OnMainMenu())
        return NULL;
    /* the fight follows the song: another tune in its place could leave it waiting */
    if (level && !strcmp(level, "PooBoss"))
        return gp_tr(N_("Not here: the Great Mighty Poo does the singing."));
    if (conker_SceneBusy())
        return gp_tr(N_("Not during a cutscene."));
    return NULL;
}

int jukebox_play(int i, int cat)
{
    if (i < 0 || i >= JUKE_N || !jukebox_open(i) || !juke_play_start(s_tunes[i].tune))
        return 0;
    InterlockedExchange(&s_play_cat, cat);
    fprintf(stderr, "[JUKEBOX] play %d \"%s\"\n", s_tunes[i].tune, s_tunes[i].title);
    return 1;
}

int jukebox_step(int by, int cat)
{
    const int tune = juke_play_tune();
    int at = by > 0 ? -1 : 0;

    for (int i = 0; i < JUKE_N; i++)
        if (s_tunes[i].tune == tune)
            at = i;
    for (int n = 0; n < JUKE_N; n++) {
        at = (at + by + JUKE_N) % JUKE_N;
        if ((cat == -2 || s_tunes[at].chapter == cat) && jukebox_open(at))
            return jukebox_play(at, cat);
    }
    return 0;
}

float conker_MusicGain(void);           /* recomp_manual.c: Master x Music as F2 has them */

void jukebox_frame(void)
{
    static uint32_t level = 0xFFFFFFFFu;
    static int loop_read;
    const uint32_t now = (uint32_t)conker_Level();

    if (!loop_read) {
        loop_read = 1;
        juke_play_loop(!strcmp(settings_get("jukebox_loop"), "1"));
    }
    juke_play_frame(conker_MusicGain());
    if (juke_play_tune()) {
        const int scene = conker_SceneBusy() && !conker_OnMainMenu();
        if (now != level || conker_LevelLoading() || scene) {   /* "until the level changes"; a scene has its own music */
            fprintf(stderr, "[JUKEBOX] stopped: %s\n", scene ? "a scene" : "the level changes");
            juke_play_stop();
        } else if (juke_play_ended() && !jukebox_step(1, (int)s_play_cat)) {
            juke_play_stop();
        }
    }
    level = now;
}

static int all_open(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_JUKEBOX_ALL");
        on = e && *e && *e != '0';
    }
    return on;
}

static void lock(void)
{
    while (InterlockedCompareExchange(&s_lock, 1, 0))
        Sleep(0);
}

static void unlock(void)
{
    InterlockedExchange(&s_lock, 0);
}

static FILE *file_open(const char *mode)
{
    char path[600];
    snprintf(path, sizeof path, "%s\\jukebox.txt", settings_save_dir() ? settings_save_dir() : ".");
#ifdef _WIN32
    {
        WCHAR w[600], wm[8];
        if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, w, 600)
            || !MultiByteToWideChar(CP_UTF8, 0, mode, -1, wm, 8))
            return NULL;
        return _wfopen(w, wm);
    }
#else
    for (char *p = path; *p; p++)       /* fopen doesn't take '\\' */
        if (*p == '\\')
            *p = '/';
    return fopen(path, mode);
#endif
}

/* Under the lock: the file read, once a run. */
static void file_read(void)
{
    char line[160];
    FILE *f;
    int heard = 0;
    if (s_read)
        return;
    f = file_open("rb");
    if (f) {
        while (fgets(line, sizeof line, f)) {
            int n = 0;
            if (sscanf(line, "part %d", &n) == 1) {
                if (n > 0 && n <= 200)
                    InterlockedExchange(&s_part, n);
            } else if (sscanf(line, "heard %d", &n) == 1) {
                for (int i = 0; i < JUKE_N; i++)
                    if (s_tunes[i].tune == n) {
                        InterlockedExchange(&s_heard[i], 1);
                        heard++;
                    }
            }
        }
        fclose(f);
        fprintf(stderr, "[JUKEBOX] jukebox.txt: part %ld, %d heard\n", (long)s_part, heard);
    }
    InterlockedExchange(&s_read, 1);
}

/* Under the lock: the file written whole. */
static void file_write(void)
{
    FILE *f = file_open("wb");
    if (!f) {
        fprintf(stderr, "[JUKEBOX] jukebox.txt could not be written\n");
        return;
    }
    fputs("# The Jukebox's open tunes: shared by every save, kept for good. Written by the game.\n"
          "# part = the furthest part of the story any save has reached; heard = a tune heard in play.\n", f);
    fprintf(f, "part %ld\n", (long)s_part);
    for (int i = 0; i < JUKE_N; i++)
        if (s_heard[i]) {
            const char *name = conker_TuneName(s_tunes[i].tune);
            fprintf(f, "heard %d %s\n", s_tunes[i].tune, name ? name : "");
        }
    fclose(f);
}

static void read_once(void)
{
    if (s_read)
        return;
    lock();
    file_read();
    unlock();
}

/* The part's number over all chapters, from 1 (as SaveInfo.shown). */
static int global_part(int chapter, int part)
{
    int g = part;
    for (int c = 0; c < chapter; c++)
        g += edit_save_parts(c);
    return g;
}

int jukebox_open(int i)
{
    if (i < 0 || i >= JUKE_N)
        return 0;
    if (s_tunes[i].chapter < 0 || all_open())
        return 1;
    read_once();
    return s_heard[i] || s_part >= global_part(s_tunes[i].chapter, s_tunes[i].part);
}

void jukebox_from_saves(void)
{
    const int n = menu_layout_saves(1);
    int best = 0;
    for (int i = 0; i < n; i++) {
        SaveInfo s;
        if (menu_layout_save(i, &s) && s.ok && s.shown > best)
            best = s.shown;
    }
    lock();
    file_read();
    if (best > s_part) {
        InterlockedExchange(&s_part, best);
        file_write();
        fprintf(stderr, "[JUKEBOX] the furthest save: part %d\n", best);
    }
    unlock();
}

void jukebox_heard_frame(int viewer)
{
    static unsigned frames;
    int ids[8], n;

    if (viewer || frames++ % 30 || juke_play_hushes())      /* (the game's own is silent then) */
        return;
    n = conker_TunesHeard(ids, 8);
    for (int k = 0; k < n; k++)
        for (int i = 0; i < JUKE_N; i++) {
            if (s_tunes[i].tune != ids[k] || s_tunes[i].chapter < 0 || s_heard[i])
                continue;
            lock();
            file_read();
            if (!s_heard[i]) {
                InterlockedExchange(&s_heard[i], 1);
                file_write();
                fprintf(stderr, "[JUKEBOX] heard in play: tune %d \"%s\"\n", ids[k], s_tunes[i].title);
            }
            unlock();
        }
}
