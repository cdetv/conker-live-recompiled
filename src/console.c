/**
 * The debug console (--debug only; to-do 14, SPEC 10.3). See console.h.
 *
 * Every command is a row of s_commands: a later feature (warp, the cheats)
 * adds a row and a function. Commands run on the executor thread, inside
 * overlay.cpp's drawing of the console, so one that touches the game only
 * sets something the game thread reads (conker_SetDebugPage, ...).
 *
 * The log: what con_out detailed and full show is read back from the file the
 * game's stdout and stderr already go to (run.ps1's run log, or the log of its
 * own in <save dir>\logs; a second reader, so nothing changes in how the game
 * writes it, and a crash loses nothing). Output that is no file (a pipe, a
 * console window) has no log to show: the console says so. The game's own
 * lines arrive a frame later and only while the console is open; on opening
 * it reads back at most LOG_BACKLOG of what it missed.
 *
 * Commands and their replies also go to the log as [CONSOLE] lines (a Report
 * Bug zip shows what was done), which the reader then leaves out.
 */

#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <io.h>
#ifndef _WIN32
#include <sys/stat.h>   /* open_log: is stderr a plain file */
#include "game_window_posix.h"  /* roomcode / replycode: the clipboard (to-do 390) */
#endif

#include "cheats.h"
#include "console.h"
#include "warp.h"
#include "edit_save.h"
#include "photo_mode.h"
#include "photo_pose.h"
#include "follow_cam.h"
#include "first_person.h"       /* firstperson (to-do 244) */
#include "net_xnet.h"
#include "net_claims.h"
#include "settings.h"
#include "hud_colour.h"
#include "mp_options_menu.h"  /* mpo_set */
#include "controls.h"
#include "debug_tools.h"
#include "cmd_pipe.h"
#include "dev_logs.h"
#include "motion_blur.h"
#include "water.h"
#include "char_lighting.h"
#include "wet_look.h"
#include "lightmaps.h"
#include "audio_fx.h"
#include "speaker_test.h"
#include "room_reverb.h"
#include "tex_packs.h"
#include "game_page.h"
#include "menu_layout.h"
#include "boss_rush.h"          /* bossrush (to-do 243) */
#include "spawn_menu.h"              /* spawn (to-do 61) */
#include "first_setup.h"       /* the first-time setup (to-do 320): setup */
#include "menu_page.h"         /* the game's on-screen keyboard: type (to-do 66 tests) */
#include "online_menus.h"      /* the online Join's keypad: type (to-do 66 tests) */
#include "server_browser.h"    /* to-do 367: the Servers / Host Game pages' keyboards, servers */
#include "outfit.h"            /* outfit (to-do 59) */
#include "weapon_select.h"     /* weapon (to-do 192) */
#include "cheat_menu.h"        /* cheatmenu (to-do 355) */
#include "aim_assist.h"        /* aimassist (to-do 378) */
#include "id_tool.h"           /* id, idtool (to-do 173) */
#include "wireframe.h"         /* wireframe collide|triggers|on (to-do 58) */
#include "mp_detail.h"         /* mpdetail (to-do 314) */
#include "net_rules.h"         /* to-do 405: the console in an online game */
#include "match_awards.h"
#include "game_modes.h"        /* to-do 427: gamemode */
#include "mp_presets.h"        /* to-do 512: preset */
#include "spawn_tour.h"        /* to-do 474: spawns */
#include "name_filter.h"       /* namefilter (to-do 406) */
#include "voice_chat.h"        /* voice (to-do 429) */
#include "custom_maps.h"       /* to-do 444: mpstart 8 */
#include "text_chat.h"         /* chat (to-do 428) */
#include "votes.h"             /* vote (to-do 430) */
#include "context_pad.h"       /* pad3d (to-do 464) */
#include "pad3d.h"
#include "prompt_set.h"

int xbox_PadLiveLine(const char *line);
void xbox_KbmKey(unsigned input, int down);     /* the toolkit's keyboard-and-mouse pad (key) */
long overlay_dev_shot(const char *path, char *why, size_t why_size);
int overlay_dev_shot_result(long seq, char *msg, size_t size);
int overlay_photo_cmd(int argc, char **argv, char *out, size_t size);
double overlay_fps_now(void);
void conker_PlayCue(int cue);
void conker_ImpAnim(int anim);
void overlay_set_metrics(int level);
int overlay_metrics(void);
void conker_StartSoak(void);
int conker_SoakState(void);
void conker_SetDebugPage(int page);
int conker_DebugPage(void);
void overlay_binds_changed(void);

/* ---- the lines -------------------------------------------------------------- */

#define MAX_LINES 6000
#define DROP_LINES 1000         /* dropped at once when full */
#define MAX_TEXT 400            /* longer log lines are cut (a console, not a viewer) */

typedef struct {
    char *text;
    int kind;
} Line;

static Line s_lines[MAX_LINES];
static int s_nlines;
static int s_shown[MAX_LINES];  /* which lines con_out shows */
static int s_nshown;
static int s_shown_stale;       /* s_shown wants making again */

/* con_out: 0 simple, 1 detailed, 2 full; -1 before settings.ini is read. */
static const char *const s_out_names[] = { "simple", "detailed", "full" };
static int s_out = -1;

static int out_level(void)
{
    if (s_out < 0) {
        const char *v = settings_get("con_out");
        s_out = !strcmp(v, "detailed") ? 1 : !strcmp(v, "full") ? 2 : 0;
    }
    return s_out;
}

static int kind_shown(int kind)
{
    return kind <= CONSOLE_ERROR
        || (kind == CONSOLE_TAGGED && out_level() >= 1)
        || out_level() >= 2;
}

/* Which lines go first when the buffer is full (to-do 207): log lines con_out
 * hides, then log lines it shows, then what was typed and its answers. The
 * log alone (the audio log: ~1,800 lines a second) used to push a reply out
 * within seconds. */
static int drop_rank(int kind)
{
    if (kind >= CONSOLE_TAGGED)
        return kind_shown(kind) ? 1 : 0;
    return 2;
}

/* Frees DROP_LINES lines, the oldest of the lowest rank first; the order of
 * the rest stays. */
static void drop_lines(void)
{
    int left = DROP_LINES;

    for (int rank = 0; rank <= 2 && left; rank++) {
        int count = 0, keep = 0;

        /* The oldest `left` lines of this rank go. */
        for (int i = 0; i < s_nlines; i++) {
            if (drop_rank(s_lines[i].kind) == rank && count < left) {
                free(s_lines[i].text);
                s_lines[i].text = NULL;
                count++;
            }
        }
        for (int i = 0; i < s_nlines; i++)
            if (s_lines[i].text)
                s_lines[keep++] = s_lines[i];
        s_nlines = keep;
        left -= count;
    }
    s_shown_stale = 1;
}

static void add_line(int kind, const char *text, size_t len)
{
    Line *l;

    if (s_nlines == MAX_LINES)
        drop_lines();
    if (len > MAX_TEXT)
        len = MAX_TEXT;
    l = &s_lines[s_nlines];
    l->text = (char *)malloc(len + 1);
    if (!l->text)
        return;
    memcpy(l->text, text, len);
    l->text[len] = '\0';
    l->kind = kind;
    if (!s_shown_stale && kind_shown(kind))
        s_shown[s_nshown++] = s_nlines;
    s_nlines++;
}

static void make_shown(void)
{
    s_nshown = 0;
    for (int i = 0; i < s_nlines; i++)
        if (kind_shown(s_lines[i].kind))
            s_shown[s_nshown++] = i;
    s_shown_stale = 0;
}

int console_shown(void)
{
    if (s_shown_stale)
        make_shown();
    return s_nshown;
}

const char *console_shown_line(int i, int *kind)
{
    const Line *l;

    if (s_shown_stale)
        make_shown();
    if (i < 0 || i >= s_nshown)
        return "";
    l = &s_lines[s_shown[i]];
    *kind = l->kind;
    return l->text;
}

/* While the command pipe's line runs (to-do 174), everything the console
 * prints is also kept here: the pipe's reply. */
#define CAPTURE_MAX (256 * 1024)

static char *s_cap;
static size_t s_cap_n;
static int s_capturing, s_cap_errors;
static int s_errors;            /* every error so far: a script stops at a new one */

static void cap_add(const char *text)
{
    size_t len = strlen(text);

    if (!s_capturing)
        return;
    if (!s_cap)
        s_cap = (char *)malloc(CAPTURE_MAX);
    if (!s_cap || s_cap_n + len + 2 > CAPTURE_MAX)
        return;
    memcpy(s_cap + s_cap_n, text, len);
    s_cap_n += len;
    s_cap[s_cap_n++] = '\n';
    s_cap[s_cap_n] = '\0';
}

/* A reply or an error: on the console and in the log. */
static void say(int kind, const char *fmt, va_list ap)
{
    char text[MAX_TEXT + 1];
    int n = vsnprintf(text, sizeof(text), fmt, ap);

    if (n < 0)
        return;
    add_line(kind, text, strlen(text));
    fprintf(stderr, "[CONSOLE] %s\n", text);
    cap_add(text);
    if (kind == CONSOLE_ERROR) {
        s_errors++;
        if (s_capturing)
            s_cap_errors++;
    }
}

static void reply(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    say(CONSOLE_REPLY, fmt, ap);
    va_end(ap);
}

static void complain(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    say(CONSOLE_ERROR, fmt, ap);
    va_end(ap);
}

static void watch_load_guard(const char *why);  /* with cmd_watch */

/* The same for commands in files of their own (console_task.c). */
void console_reply(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    say(CONSOLE_REPLY, fmt, ap);
    va_end(ap);
}

void console_complain(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    say(CONSOLE_ERROR, fmt, ap);
    va_end(ap);
}

/* ---- the log ---------------------------------------------------------------- */

#define LOG_BACKLOG (256 * 1024)

static HANDLE s_log = INVALID_HANDLE_VALUE;
static int s_log_tried;
static LONGLONG s_log_pos;
static char s_log_part[MAX_TEXT + 1];   /* a line not yet ended */
static size_t s_log_part_n;
static int s_log_skip;                  /* in a line cut by the backlog limit */

static void open_log(void)
{
#ifndef _WIN32
    /* POSIX: stderr's file by its /proc link, when it is a plain file
     * (main.c's own log), opened again for reading. */
    char path[1024];
    ssize_t n;
    struct stat st;

    s_log_tried = 1;
    n = readlink("/proc/self/fd/2", path, sizeof path - 1);
    if (n <= 0)
        return;
    path[n] = '\0';
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode))
        return;
    s_log = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                        NULL, OPEN_EXISTING, 0, NULL);
}
#else
    wchar_t path[MAX_PATH * 2];
    HANDLE out;

    s_log_tried = 1;
    if (_fileno(stderr) < 0)
        return;
    out = (HANDLE)_get_osfhandle(_fileno(stderr));
    if (out == INVALID_HANDLE_VALUE || GetFileType(out) != FILE_TYPE_DISK)
        return;
    if (!GetFinalPathNameByHandleW(out, path, MAX_PATH * 2, 0))
        return;
    s_log = CreateFileW(path, GENERIC_READ,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        NULL, OPEN_EXISTING, 0, NULL);
}
#endif

static void log_line(const char *text, size_t len)
{
    while (len && text[len - 1] == '\r')
        len--;
    if (!len || !strncmp(text, "[CONSOLE]", 9))
        return;
    add_line(text[0] == '[' ? CONSOLE_TAGGED : CONSOLE_PLAIN, text, len);
}

void console_poll_log(void)
{
    static char buf[64 * 1024];
    LARGE_INTEGER size, at;
    DWORD got = 0;
    const char *p, *end;

    if (!s_log_tried)
        open_log();
    if (s_log == INVALID_HANDLE_VALUE)
        return;
    if (!GetFileSizeEx(s_log, &size) || size.QuadPart == s_log_pos)
        return;
    if (size.QuadPart - s_log_pos > LOG_BACKLOG) {
        s_log_pos = size.QuadPart - LOG_BACKLOG;
        s_log_part_n = 0;
        s_log_skip = 1;
    }
    at.QuadPart = s_log_pos;
    if (!SetFilePointerEx(s_log, at, NULL, FILE_BEGIN)
        || !ReadFile(s_log, buf, sizeof(buf), &got, NULL) || !got)
        return;
    s_log_pos += got;
    p = buf;
    end = buf + got;
    while (p < end) {
        const char *nl = (const char *)memchr(p, '\n', (size_t)(end - p));
        size_t len = (size_t)((nl ? nl : end) - p);

        if (s_log_skip) {
            if (nl)
                s_log_skip = 0;
        } else if (!nl) {
            /* The rest arrives later; what does not fit is cut. */
            size_t room = sizeof(s_log_part) - s_log_part_n;
            if (len > room)
                len = room;
            memcpy(s_log_part + s_log_part_n, p, len);
            s_log_part_n += len;
        } else if (s_log_part_n) {
            size_t room = sizeof(s_log_part) - s_log_part_n;
            if (len > room)
                len = room;
            memcpy(s_log_part + s_log_part_n, p, len);
            log_line(s_log_part, s_log_part_n + len);
            s_log_part_n = 0;
        } else {
            log_line(p, len);
        }
        if (!nl)
            break;
        p = nl + 1;
    }
}

/* ---- Rare's debug pages ----------------------------------------------------- */

const char *console_page_name(int page)
{
    /* What each page showed in the field (2026-11-08). No name: the game has
     * no such page (2, 14, 18, 20, 21: its table goes straight to the end) or
     * it prints nothing (6). The per-module times on 3, 4 and 5 stay 0: the
     * code that measured them is not in this build (nothing but a reset writes
     * [0x007FA008]). */
    static const char *const names[CONSOLE_DEBUG_PAGES] = {
        "Off",
        "Memory used",
        NULL,
        "Performance (fps, effect culling; module times are 0)",
        "Frame timers, asset loads, DVD reads",
        "Shadow timers",
        NULL,
        "Positions (player, camera, floor, water)",
        "Camera",
        "Camera and character attributes",
        "Camera flags",
        "Player stats (lives, energy, cash)",
        "Character",
        "Character animation",
        NULL,
        "Malloc stats",
        "Character draw passes",
        "Malloc stack, memory totals",
        NULL,
        "Memory total",
        NULL,
        NULL,
        "Xbox Live / System Link connections",
        "Physics allocations",
        "Radio owners",
        "Effects (active / total)",
    };
    return page >= 0 && page < CONSOLE_DEBUG_PAGES ? names[page] : NULL;
}

int console_page_step(int page, int dir)
{
    do
        page = (page + dir + CONSOLE_DEBUG_PAGES) % CONSOLE_DEBUG_PAGES;
    while (!console_page_name(page));
    return page;
}

/* ---- the commands ----------------------------------------------------------- */

#define MAX_ARGS 12     /* outfit glasses takes 8 numbers (to-do 59) */

typedef struct {
    const char *name;
    const char *args;
    const char *help;
    void (*run)(int argc, char **argv);
} Command;

static void cmd_help(int argc, char **argv);

static void cmd_clear(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    for (int i = 0; i < s_nlines; i++)
        free(s_lines[i].text);
    s_nlines = 0;
    s_nshown = 0;
    s_shown_stale = 0;
}

static void cmd_con_out(int argc, char **argv)
{
    if (argc < 2) {
        reply("con_out is %s", s_out_names[out_level()]);
        return;
    }
    for (int i = 0; i < 3; i++)
        if (!strcmp(argv[1], s_out_names[i])) {
            s_out = i;
            s_shown_stale = 1;
            settings_set("con_out", s_out_names[i]);
            if (!s_log_tried)
                open_log();
            if (i && s_log == INVALID_HANDLE_VALUE)
                complain("This run's log is not a file (a pipe or a console), "
                         "so only command replies can be shown");
            reply("con_out = %s", s_out_names[i]);
            return;
        }
    complain("con_out wants simple, detailed or full");
}

static void cmd_metrics(int argc, char **argv)
{
    static const char *const names[] = {
        "off", "fps", "fps, frame times and memory",
        "fps, frame times, memory and what limits"
    };

    if (argc >= 2 && argv[1][0] >= '0' && argv[1][0] <= '3' && !argv[1][1])
        overlay_set_metrics(argv[1][0] - '0');
    else if (argc >= 2) {
        complain("metrics wants 0, 1, 2 or 3");
        return;
    }
    reply("metrics = %d (%s)", overlay_metrics(), names[overlay_metrics()]);
}

static void cmd_debugpage(int argc, char **argv)
{
    int page = conker_DebugPage();

    if (argc >= 2) {
        char *end;
        long n;
        if (!strcmp(argv[1], "next"))
            n = console_page_step(page, 1);
        else if (!strcmp(argv[1], "prev"))
            n = console_page_step(page, -1);
        else if (!strcmp(argv[1], "off"))
            n = 0;
        else {
            n = strtol(argv[1], &end, 0);
            if (*end || !console_page_name((int)n)) {
                complain("debugpage wants a page number (no value: the list), "
                         "next, prev or off");
                return;
            }
        }
        page = (int)n;
        conker_SetDebugPage(page);
    } else {
        for (int i = 1; i < CONSOLE_DEBUG_PAGES; i++)
            if (console_page_name(i))
                reply("  %2d  %s", i, console_page_name(i));
    }
    reply("debugpage = %d (%s)", page, console_page_name(page));
}

static void cmd_soak(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    switch (conker_SoakState()) {
    case 2:
        complain("The soak test is running (close the game to stop it)");
        break;
    case 1:
        conker_StartSoak();
        reply("Soak test started: every map in turn, then the chapters, over "
              "and over");
        break;
    default:
        complain("The soak test starts only from the main menu");
        break;
    }
}

/* The cheats (SPEC 10.3): no value swaps it. */
static void cmd_cheat(int argc, char **argv)
{
    int id = cheat_of_command(argv[0]);

    if (argc >= 2) {
        if (!strcmp(argv[1], "on") || !strcmp(argv[1], "1"))
            cheat_set(id, 1);
        else if (!strcmp(argv[1], "off") || !strcmp(argv[1], "0"))
            cheat_set(id, 0);
        else {
            complain("%s wants on or off (no value: swaps it)", argv[0]);
            return;
        }
    } else {
        cheat_set(id, !cheat_is_set(id));
    }
    reply("%s (%s) is %s", cheat_name(id), argv[0],
          cheat_is_set(id) ? "on" : "off");
}

/* processing [standard|full|swap] (to-do 50): Standard or Full DSP at once
 * (the toolkit crossfades), kept in settings.ini like F2's Processing row;
 * switches even when RECOMP_APU_PROCESSING was set at start. */
static void cmd_processing(int argc, char **argv)
{
    int full;
    if (argc < 2) {
        reply("Processing: %s%s%s", audio_fx_processing() ? "full (Full DSP)" : "standard",
              audio_fx_env_decides() ? " (RECOMP_APU_PROCESSING was set at start)" : "",
              audio_fx_output_started() == AUDIO_OUT_SURROUND
                  ? "; 5.1 surround plays Full DSP anyway" : "");
        return;
    }
    if (!_stricmp(argv[1], "full") || !_stricmp(argv[1], "full_dsp"))
        full = 1;
    else if (!_stricmp(argv[1], "standard"))
        full = 0;
    else if (!_stricmp(argv[1], "swap"))
        full = !audio_fx_processing();
    else {
        complain("processing wants standard, full or swap");
        return;
    }
    audio_fx_set_processing(full);
    settings_set("processing", full ? "full_dsp" : "standard");
    reply("Processing: %s%s", full ? "full (Full DSP)" : "standard",
          audio_fx_output_started() == AUDIO_OUT_SURROUND
              ? " (5.1 surround plays Full DSP anyway)" : "");
}

/* output [stereo|headphones|surround|mono] (to-do 50 step 4, 230): where the
 * sound goes, kept in settings.ini like F2's Output row. Stereo, Headphones
 * and Mono at once (crossfaded); to or from 5.1 surround from the next start. */
static void cmd_output(int argc, char **argv)
{
    static const char *const names[] = {
        "stereo", "headphones (Full DSP without the speaker crosstalk)",
        "5.1 surround (Full DSP)", "mono (both sides the same)",
    };
    int out;
    if (argc < 2) {
        reply("Output: %s%s%s", names[audio_fx_output()],
              audio_fx_output_waits() ? "; this run plays " : "",
              audio_fx_output_waits() ? names[audio_fx_output_started()] : "");
        return;
    }
    if (!_stricmp(argv[1], "stereo"))
        out = AUDIO_OUT_STEREO;
    else if (!_stricmp(argv[1], "headphones"))
        out = AUDIO_OUT_HEADPHONES;
    else if (!_stricmp(argv[1], "surround") || !_stricmp(argv[1], "5.1"))
        out = AUDIO_OUT_SURROUND;
    else if (!_stricmp(argv[1], "mono"))
        out = AUDIO_OUT_MONO;
    else {
        complain("output wants stereo, headphones, surround or mono");
        return;
    }
    audio_fx_set_output(out);
    settings_set("output", audio_fx_output_key(out));
    reply("Output: %s%s", names[out],
          audio_fx_output_waits() ? " from the next start (5.1 is set when the game starts)" : "");
}

/* subwoofer [on|off|<dB>] (to-do 446): F2 Sound's "Subwoofer channel", the
 * game's LFE below 120 Hz on both sides of a two-channel output. on / off are
 * kept in settings.ini; a level in dB a side (-30 to 12; default +4, or
 * RECOMP_SUBWOOFER_DB at start) is for this run and turns it on. Switches even
 * when RECOMP_APU_SUBWOOFER was set at start. */
static void cmd_subwoofer(int argc, char **argv)
{
    const char *six = speaker_test_channels() == 6
        ? "; 5.1 on six speakers plays it on its own channel, so this adds nothing now" : "";
    char *end;
    double db;
    if (argc < 2) {
        if (audio_fx_subwoofer())
            reply("Subwoofer channel: on, %+.1f dB a side%s%s", audio_fx_subwoofer_db(),
                  audio_fx_subwoofer_env_decides() ? " (RECOMP_APU_SUBWOOFER was set at start)" : "",
                  six);
        else
            reply("Subwoofer channel: off%s", six);
        return;
    }
    if (!_stricmp(argv[1], "on") || !_stricmp(argv[1], "off")) {
        int on = !_stricmp(argv[1], "on");
        audio_fx_set_subwoofer(on);
        settings_set("subwoofer", on ? "1" : "0");
        reply("Subwoofer channel: %s%s", on ? "on" : "off", six);
        return;
    }
    db = strtod(argv[1], &end);
    if (end == argv[1] || *end || db < -30.0 || db > 12.0) {
        complain("subwoofer wants on, off or a level in dB from -30 to 12");
        return;
    }
    audio_fx_set_subwoofer_db((float)db);
    if (!audio_fx_subwoofer()) {
        audio_fx_set_subwoofer(1);
        settings_set("subwoofer", "1");
    }
    reply("Subwoofer channel: on, %+.1f dB a side (this run's level; RECOMP_SUBWOOFER_DB sets "
          "it at start)%s", audio_fx_subwoofer_db(), six);
}

/* speakertest [left|right|both|fl|c|fr|bl|br|sub|all|off] (to-do 231): the
 * game's cash register on that speaker (F2 Sound's "Speaker test" row). */
static void cmd_speakertest(int argc, char **argv)
{
    int s;
    if (argc < 2) {
        reply("Speaker test: %s playing; the output makes %d channels "
              "(speakers: %s)", speaker_test_name(speaker_test_playing()),
              speaker_test_channels(), speaker_test_channels() == 6
              ? "fl c fr br bl sub, all" : "left right both, all");
        return;
    }
    if (!_stricmp(argv[1], "off") || !_stricmp(argv[1], "stop")) {
        speaker_test_stop();
        reply("Speaker test stopped");
        return;
    }
    s = speaker_test_parse(argv[1]);
    if (s < 0) {
        complain("speakertest wants left, right, both, fl, c, fr, bl, br, sub, all or off");
        return;
    }
    if (!speaker_test_start(s)) {
        complain("no speaker test: the game's cash register wasn't found (see the log)");
        return;
    }
    reply("Speaker test: %s", speaker_test_name(s));
}

/* reverb [off|auto|<0-25>|<name>] (to-do 232): Enhanced room reverb. off /
 * auto turn it off / on (kept in settings.ini like F2's row; switches even
 * when RECOMP_ROOM_REVERB was set at start; both end a forced preset); a
 * preset's number or name plays it everywhere until auto or off (not
 * saved). No value: what plays and why. */
static const char *line_rest(void);

static void cmd_reverb(int argc, char **argv)
{
    const char *arg = line_rest(), *why;
    int p;

    if (argc < 2) {
        int now = room_reverb_now(&why);
        if (now >= 0)
            reply("Room reverb %s%s: preset %d %s (%s), strength %.0f %%",
                  room_reverb_on() ? "on" : "off",
                  room_reverb_forced() >= 0 ? ", forced" : "", now,
                  room_reverb_preset_name(now), why, room_reverb_strength());
        else
            reply("Room reverb %s: the game's own reverb plays (%s)",
                  room_reverb_on() ? "on" : "off", why);
        return;
    }
    if (!_stricmp(argv[1], "off") && argc == 2) {
        settings_set("room_reverb", "0");
        room_reverb_switch(0);
        reply("Room reverb off");
        return;
    }
    if (!_stricmp(argv[1], "auto") || !_stricmp(argv[1], "on")) {
        settings_set("room_reverb", "1");
        room_reverb_switch(1);
        reply("Room reverb on: the level's room, under water when Conker is");
        return;
    }
    p = room_reverb_preset_of(arg);
    if (p < 0) {
        complain("reverb wants off, auto, a preset 0-25 or its name (cave, stone room, "
                 "sewer pipe, underwater, none ...)");
        return;
    }
    room_reverb_force(p);
    reply("Room reverb: preset %d %s everywhere until reverb auto or off", p,
          room_reverb_preset_name(p));
}

static void cmd_cue(int argc, char **argv)
{
    char *end;
    long cue;

    if (argc < 2) {
        complain("cue wants a sound's number, 0x7A1 for example");
        return;
    }
    cue = strtol(argv[1], &end, 0);
    if (*end || cue <= 0 || cue >= 0xDDA) {
        complain("cue wants a number from 1 to 0xDD9");
        return;
    }
    conker_PlayCue((int)cue);
    reply("Playing sound 0x%lX", cue);
}

/* Case-insensitive: does `s` hold `part`? */
static int strstr_ci(const char *s, const char *part)
{
    size_t n = strlen(part);
    for (; *s; s++)
        if (!_strnicmp(s, part, n))
            return 1;
    return 0;
}

/* tune list [part of a name] | tune <number|name> | tune stop (to-do 159): the
 * jukebox's tunes, the music manager's sequences (AD_SEQ_*). */
static void cmd_tune(int argc, char **argv)
{
    const int n = conker_TuneCount();
    char *end;
    long t;

    if (argc >= 2 && !_stricmp(argv[1], "list")) {
        int shown = 0;
        for (int i = 1; i < n; i++) {
            const char *name = conker_TuneName(i);
            if (!name || (argc >= 3 && !strstr_ci(name, argv[2])))
                continue;
            reply("%4d  %s%s", i, name, conker_TuneWhere(i) ? "  (can't play here)" : "");
            shown++;
        }
        if (!shown)
            complain("No tune has \"%s\" in its name", argc >= 3 ? argv[2] : "");
        return;
    }
    if (argc == 2 && !_stricmp(argv[1], "stop")) {
        if (!conker_TunePlaying() && !conker_TuneLoading()) {
            complain("The jukebox isn't playing a tune");
            return;
        }
        conker_TuneStop();
        reply("Stopping tune %d; the music it replaced comes back",
              conker_TunePlaying() ? conker_TunePlaying() : conker_TuneLoading());
        return;
    }
    if (argc != 2) {
        complain("tune list [name] | tune <number|name> | tune stop");
        return;
    }
    t = strtol(argv[1], &end, 0);
    if (*end) {                         /* a name: whole, else the only one with it */
        int found = 0, hits = 0;
        for (int i = 1; i < n; i++) {
            const char *name = conker_TuneName(i);
            if (!name)
                continue;
            if (!_stricmp(name, argv[1]) || (!_strnicmp(name, "AD_SEQ_", 7)
                                             && !_stricmp(name + 7, argv[1]))) {
                found = i;
                hits = 1;
                break;
            }
            if (strstr_ci(name, argv[1])) {
                found = i;
                hits++;
            }
        }
        if (!hits) {
            complain("No tune has \"%s\" in its name", argv[1]);
            return;
        }
        if (hits > 1) {
            complain("%d tunes have \"%s\" in their name: tune list %s", hits, argv[1], argv[1]);
            return;
        }
        t = found;
    }
    if (t < 1 || t >= n || !conker_TuneName((int)t)) {
        complain("tune wants a number from tune list (1 to %d)", n - 1);
        return;
    }
    if (conker_TuneWhere((int)t)) {     /* to-do 193 */
        complain("Tune %ld %s can't play here. %s", t, conker_TuneName((int)t),
                 conker_TuneWhere((int)t));
        return;
    }
    conker_TunePlay((int)t);
    reply("Playing tune %ld %s", t, conker_TuneName((int)t));
}

static void cmd_imp(int argc, char **argv)
{
    if (argc < 2) {
        complain("imp wants an animation's number");
        return;
    }
    conker_ImpAnim((int)strtol(argv[1], NULL, 0));
    reply("Asked the fire imp for animation %s", argv[1]);
}

/* warp list | warp <level> | warp cp list [level] | warp cp <checkpoint>. A level
 * by its number or the start of its name. */
static int warp_level_arg(const char *arg)
{
    char *end;
    long n = strtol(arg, &end, 0);

    if (!*end)
        return conker_WarpLevelName((int)n) ? (int)n : -1;
    for (int i = 0; i < WARP_LEVELS; i++) {
        const char *name = conker_WarpLevelName(i);
        if (name && !_strnicmp(name, arg, strlen(arg)))
            return i;
    }
    return -1;
}

static void warp_go(int cp, int level)
{
    const char *no = conker_WarpRefused();

    if (no) {
        complain("%s", no);
        return;
    }
    watch_load_guard("the warp loads a level");
    /* A level by itself: its first checkpoint, or as the soak test loads it if none. */
    if (cp < 0)
        cp = conker_WarpFirstCheckpoint(level);
    if (cp >= 0)
        conker_WarpToCheckpoint(cp);
    else
        conker_WarpSoak(level);
    reply("Warping. Nothing is saved until the main menu");
}

/* A level with scenes, by its number or the start of its name. */
static int cutscene_level_arg(const char *arg)
{
    char *end;
    long n = strtol(arg, &end, 0);

    if (!*end)
        return conker_CutsceneLevelName((int)n) ? (int)n : -1;
    for (int i = 0; i < WARP_LEVELS; i++) {
        const char *name = conker_CutsceneLevelName(i);
        if (name && !_strnicmp(name, arg, strlen(arg)))
            return i;
    }
    return -1;
}

/* Level and scene from two words; complains and returns 0 if they aren't. */
static int cutscene_args(const char *lv, const char *sc, int *level, int *scene)
{
    char *end;
    long n;

    *level = cutscene_level_arg(lv);
    if (*level < 0) {
        complain("No scenes in a level called %s (cutscene list shows them)", lv);
        return 0;
    }
    n = strtol(sc, &end, 0);
    if (*end || n < 0 || n > 63 || !(conker_CutsceneScenes(*level) >> n & 1u)) {
        complain("%s has no scene %s (cutscene list %d shows them)",
                 conker_CutsceneLevelName(*level), sc, *level);
        return 0;
    }
    *scene = (int)n;
    return 1;
}

/* cutscene list [level] | cutscene <level> <scene> */
static void cmd_cutscene(int argc, char **argv)
{
    int level, scene;
    const char *no;

    if (argc >= 2 && !strcmp(argv[1], "seek")) {   /* to-do 245, console_task.c */
        console_cutscene_seek(argc, argv);
        return;
    }
    if (argc >= 2 && !strcmp(argv[1], "list")) {
        char line[200];
        int only = argc >= 3 ? cutscene_level_arg(argv[2]) : -1;

        if (argc >= 3 && only < 0) {
            complain("No scenes in a level called %s (cutscene list shows them)", argv[2]);
            return;
        }
        for (int p = 0; p < WARP_LEVELS; p++) {
            const int i = conker_LevelSorted(p);
            unsigned long long s = conker_CutsceneScenes(i);
            size_t at = 0;
            int n, from = -1;

            if (!conker_CutsceneLevelName(i) || (only >= 0 && i != only))
                continue;
            line[0] = '\0';
            for (n = 0; n <= 64; n++) {
                int on = n < 64 && (s >> n & 1u);
                if (on && from < 0)
                    from = n;
                if (!on && from >= 0) {
                    at += (size_t)snprintf(line + at, sizeof(line) - at,
                                           from == n - 1 ? "%s%d" : "%s%d-%d",
                                           at ? ", " : "", from, n - 1);
                    from = -1;
                }
            }
            reply("  %2d  %-20s %s", i, conker_CutsceneLevelName(i), line);
        }
    } else if (argc >= 3) {
        if (!cutscene_args(argv[1], argv[2], &level, &scene))
            return;
        no = conker_CutsceneRefused(level, 0);
        if (no) {
            complain("%s", no);
            return;
        }
        watch_load_guard("the cutscene viewer loads its level");
        conker_CutsceneWatch(level, scene);
        reply("Playing it, then back here. Hold to skip");
    } else {
        complain("cutscene list [level], cutscene <level> <scene>, cutscene seek <seconds>");
    }
}

static void cmd_noclip(int argc, char **argv)
{
    int on = !conker_Noclip();
    const char *no;

    if (argc >= 2) {
        if (!strcmp(argv[1], "on") || !strcmp(argv[1], "1"))
            on = 1;
        else if (!strcmp(argv[1], "off") || !strcmp(argv[1], "0"))
            on = 0;
        else {
            complain("noclip wants on or off (no value: swaps it)");
            return;
        }
    }
    no = conker_NoclipRefused();
    if (on && no) {
        complain("%s", no);
        return;
    }
    conker_SetNoclip(on);
    reply("Noclip is %s", on ? "on" : "off");
}

/* editSave <1|2|3> <word><number> (to-do 147): the save starts at that part. */
static void cmd_editsave(int argc, char **argv)
{
    char msg[256];
    int slot, chapter, part;

    if (argc == 2 && !_stricmp(argv[1], "list")) {
        for (int c = 0; c < ES_CHAPTERS; c++) {
            char line[512];
            int at = snprintf(line, sizeof line, "%-7s %s:", edit_save_word(c),
                              edit_save_chapter_name(c));
            for (int p = 1; p <= edit_save_parts(c) && at < (int)sizeof line; p++)
                at += snprintf(line + at, sizeof line - (size_t)at, "%s %d %s",
                               p > 1 ? "," : "", p, edit_save_part_name(c, p));
            reply("%s", line);
        }
        return;
    }
    if (argc != 3 || argv[1][1] || argv[1][0] < '1' || argv[1][0] > '3') {
        complain("editSave <1|2|3> <word><number> (editSave 1 slop2; editSave list)");
        return;
    }
    slot = argv[1][0] - '0';
    if (!edit_save_parse(argv[2], &chapter, &part)) {
        complain("No part called %s (editSave list shows them)", argv[2]);
        return;
    }
    if (conker_EditSave(slot, chapter, part, msg, sizeof msg))
        complain("%s", msg);
    else
        reply("%s. The old save is in edit_save_backups", msg);
}

/* wireframe [models|all|off|collide|triggers|on]: the drawing as lines (to-do 34) and, over the picture, the level's
 * collision and trigger zones (to-do 58, src/wireframe.cpp). off ends both. */
static void cmd_wireframe(int argc, char **argv)
{
    static const char *const names[3] = { "off", "models", "all" };
    int to = conker_Wireframe() ? 0 : 1;

    if (argc >= 2) {
        int bits = -1;
        if (!strcmp(argv[1], "collide"))
            bits = WIREFRAME_COLLIDE;
        else if (!strcmp(argv[1], "triggers"))
            bits = WIREFRAME_TRIGGERS;
        else if (!strcmp(argv[1], "on"))
            bits = WIREFRAME_COLLIDE | WIREFRAME_TRIGGERS;
        if (bits > 0) {
            wireframe_overlay_set(bits);
            reply("Wireframe overlay: %s (lines over the picture; wireframe off ends it)",
                  bits == WIREFRAME_COLLIDE ? "the level's collision" : bits == WIREFRAME_TRIGGERS
                  ? "the trigger zones" : "collision and trigger zones");
            return;
        }
        for (to = 0; to < 3 && strcmp(argv[1], names[to]); to++)
            ;
        if (to == 3) {
            complain("wireframe wants models, all, collide, triggers, on or off (no value: swaps models and off)");
            return;
        }
        if (to == 0)
            wireframe_overlay_set(0);
    }
    conker_SetWireframe(to);
    reply("Wireframe %s", names[to]);
}

/* To-do 237 (recomp_manual.c "Widescreen HUD"): the HUD's shape, its area,
 * the bubbles' and the pause screen's shapes, for this run only (F2 Display
 * keeps the settings); the multiplayer HUD's pieces (tests). */
void conker_SetHudShape(int shape);
void conker_SetHudArea(float pct);
void conker_SetBubbleShape(int shape);
void conker_SetPauseScreen(int shape);
void conker_GetHud(int *shape, int *area, int *bubble43, int *pause43);
void conker_SetMpHudTest(uint32_t mask);
int conker_SetMpHudPiece(int n, int anchor);
uint32_t conker_GetMpHudPiece(int n, int *anchor);
int conker_SetMpHudWidget(int n, int anchor);
const char *conker_GetMpHudWidget(int n, int *anchor);

static int is_shape(const char *s)
{
    return !strcmp(s, "stretched") || !strcmp(s, "4:3");
}

static void cmd_hud(int argc, char **argv)
{
    static const char *const anchors[] = { "none", "left", "mid", "right" };
    int shape, area, bubble43, pause43;

    if (argc == 3 && !strcmp(argv[1], "mptest")) {
        char *end = NULL;
        unsigned long m = strtoul(argv[2], &end, 16);
        if (*end) {
            complain("hud mptest wants a hex mask");
            return;
        }
        conker_SetMpHudTest((uint32_t)m);
        reply("multiplayer HUD pieces %08lX squeezed round the view's middle (test)", m);
        return;
    }
    if (argc == 4 && !strcmp(argv[1], "mppiece")) {
        int n = atoi(argv[2]), a;
        for (a = 0; a < 4 && strcmp(argv[3], anchors[a]); a++)
            ;
        if (a == 4 || !conker_SetMpHudPiece(n, a)) {
            complain("hud mppiece <0-28> none|left|mid|right");
            return;
        }
        reply("multiplayer HUD piece %d: %s (this run only)", n, anchors[a]);
        return;
    }
    if (argc == 2 && !strcmp(argv[1], "mplist")) {
        int n, a;
        uint32_t fn;
        const char *name;
        for (n = 0; (fn = conker_GetMpHudPiece(n, &a)) != 0; n++)
            reply("piece %2d  0x%08X  %s", n, fn, anchors[a]);
        for (n = 0; (name = conker_GetMpHudWidget(n, &a)) != NULL; n++)
            reply("widget %2d  %s  %s", n, name, a ? anchors[a] : "by its third");
        return;
    }
    if (argc == 4 && !strcmp(argv[1], "mpwidget")) {
        int n = atoi(argv[2]), a;
        for (a = 0; a < 4 && strcmp(argv[3], anchors[a]); a++)
            ;
        if (a == 4 || !conker_SetMpHudWidget(n, a)) {
            complain("hud mpwidget <n> none|left|mid|right");
            return;
        }
        reply("multiplayer HUD widget %d: %s (this run only)", n, anchors[a]);
        return;
    }
    if (argc == 2 && is_shape(argv[1]))
        conker_SetHudShape(argv[1][0] == '4');
    else if (argc == 3 && !strcmp(argv[1], "area")) {
        char *end = NULL;
        double v = strtod(argv[2], &end);
        if (*end || v < 0.0 || v > 100.0) {
            complain("hud area wants 0 to 100");
            return;
        }
        conker_SetHudArea((float)v);
    } else if (argc == 3 && !strcmp(argv[1], "bubbles") && is_shape(argv[2]))
        conker_SetBubbleShape(argv[2][0] == '4');
    else if (argc == 3 && !strcmp(argv[1], "pause") && is_shape(argv[2]))
        conker_SetPauseScreen(argv[2][0] == '4');
    else if (argc != 1) {
        complain("hud [stretched|4:3] | area <0-100> | bubbles <stretched|4:3> | "
                 "pause <stretched|4:3> | mplist | mptest <hex> | mppiece|mpwidget <n> <anchor>");
        return;
    }
    conker_GetHud(&shape, &area, &bubble43, &pause43);
    reply("HUD %s, area %d %%, bubbles %s, pause screen %s (this run only)",
          shape ? "4:3" : "stretched", area, bubble43 ? "4:3" : "stretched",
          pause43 ? "4:3" : "stretched");
}

/* The toolkit's AO tuning (ao_d3d11.c): span, brightness knee, floor. */
void xbox_SetAoTuning(float span, float luma, float floor_);
void xbox_GetAoTuning(float *span, float *luma, float *floor_);

/* To-do 52: off / on / the AO term alone at a held picture, its two
 * sliders, and the pass's tuning, for this run only (F2 Graphics keeps the
 * sliders). */
static void cmd_ao(int argc, char **argv)
{
    static const char *const names[3] = { "off", "on", "alone" };
    int mode;
    float strength, radius, span, luma, floor_;

    conker_GetAo(&mode, &strength, &radius);
    if (argc >= 2 && (!strcmp(argv[1], "span") || !strcmp(argv[1], "luma")
                      || !strcmp(argv[1], "floor"))) {
        float lo = argv[1][0] == 's' ? 0.02f : 0.0f;
        char *end = NULL;
        double v = argc >= 3 ? strtod(argv[2], &end) : -1.0;
        if (argc < 3 || *end || v < lo || v > 1.0) {
            complain("ao %s wants %g to 1", argv[1], lo);
            return;
        }
        xbox_SetAoTuning(argv[1][0] == 's' ? (float)v : -1.0f,
                         argv[1][0] == 'l' ? (float)v : -1.0f,
                         argv[1][0] == 'f' ? (float)v : -1.0f);
        xbox_GetAoTuning(&span, &luma, &floor_);
        reply("Ambient occlusion tuning: span %.2f of the height, dark pixels "
              "below %.2f weakened, floor %.2f (this run only)", span, luma,
              floor_);
        return;
    }
    if (argc >= 2) {
        if (!strcmp(argv[1], "strength") || !strcmp(argv[1], "radius")) {
            int is_s = argv[1][0] == 's';
            float lo = is_s ? 0.0f : 10.0f, hi = 100.0f;
            char *end = NULL;
            double v = argc >= 3 ? strtod(argv[2], &end) : -1.0;
            if (argc < 3 || *end || v < lo || v > hi) {
                complain("ao %s wants %.0f to %.0f", argv[1], lo, hi);
                return;
            }
            if (is_s)
                strength = (float)v;
            else
                radius = (float)v;
        } else {
            for (mode = 0; mode < 3 && strcmp(argv[1], names[mode]); mode++)
                ;
            if (mode == 3) {
                complain("ao wants off, on, alone, strength <0-100> or radius "
                         "<10-100>");
                return;
            }
        }
        conker_SetAo(mode, strength, radius);
        conker_GetAo(&mode, &strength, &radius);
    }
    reply("Ambient occlusion %s, strength %.0f %%, radius %.0f (this run only; "
          "F2 Graphics keeps it)", names[mode], strength, radius);
}

/* To-do 55: better water's mode, detail, clear water's tuning and the debug
 * views (src/water.h), for this run only. */
static void cmd_water(int argc, char **argv)
{
    /* In WATER_* order (src/water.h; 2, clear + ripples, retired into the
     * Ripples switch: `water ripples`). */
    static const char *const names[4] = { "original", "clear", "clear",
                                          "ultra" };
    static const char *const views[6] = { "off", "share", "leak", "flow",
                                          "rings", "light" };
    float depth, shore;
    int mode, view;

    if (argc >= 2 && !strcmp(argv[1], "ripples")) {
        /* In WATER_RIP_* order (src/water.h). */
        static const char *const what[WATER_RIP_VALUES] = {
            "bend", "shade", "sparkle", "fade", "speed", "size" };
        static const float lo[WATER_RIP_VALUES] = { 0, 0, 0, 0.2f, 20, 0 };
        static const float hi[WATER_RIP_VALUES] = { 500, 100, 255, 5, 160,
                                                    1000 };
        static const char *const usage = "water ripples wants on, off, bend "
            "<0-500>, shade <0-100>, sparkle <0-255>, fade <0.2-5>, speed "
            "<20-160>, size <0-1000> or auto for the mode's own";
        float rp[WATER_RIP_VALUES];
        int i, set;
        if (argc == 3 && (!strcmp(argv[2], "on") || !strcmp(argv[2], "off"))) {
            conker_SetWaterRipples(!strcmp(argv[2], "on"));
        } else if (argc == 4) {
            float v = !strcmp(argv[3], "auto") ? -1.0f : (float)atof(argv[3]);
            for (i = 0; i < WATER_RIP_VALUES && strcmp(argv[2], what[i]); i++)
                ;
            if (i == WATER_RIP_VALUES
                || (strcmp(argv[3], "auto") && !(v >= lo[i] && v <= hi[i]))) {
                complain("%s", usage);
                return;
            }
            conker_SetWaterRippleValue(i, v);
        } else if (argc != 2) {
            complain("%s", usage);
            return;
        }
        set = conker_GetWaterRippleValues(rp);
        reply("Ripples (rings) %s; bend %.0f %%%s, shade %.0f %%%s, sparkle "
              "%.0f %%%s, fade %.1f s%s, speed %.0f%s, size %.0f %%%s (this run "
              "only)",
              conker_GetWaterRipples() ? "on with Clear / Ultra Clear" : "off",
              rp[WATER_RIP_BEND], (set & 1) ? " (set)" : "",
              rp[WATER_RIP_SHADE], (set & 2) ? " (set)" : "",
              rp[WATER_RIP_SPARKLE], (set & 4) ? " (set)" : "",
              rp[WATER_RIP_FADE], (set & 8) ? " (set)" : "",
              rp[WATER_RIP_SPEED], (set & 16) ? " (set)" : "",
              rp[WATER_RIP_SIZE], (set & 32) ? " (set)" : "");
        return;
    }

    if (argc >= 2 && !strcmp(argv[1], "light")) {
        /* To-do 525; in WATER_LIGHT_* order (src/water.h). */
        static const char *const what[WATER_LIGHT_VALUES] = {
            "size", "speed", "reach", "indoor" };
        static const float lo[WATER_LIGHT_VALUES] = { 40, 0, 50, 0 };
        static const float hi[WATER_LIGHT_VALUES] = { 2000, 1000, 10000, 100 };
        static const char *const usage = "water light wants <0-100>, size "
            "<40-2000>, speed <0-1000>, reach <50-10000>, indoor <0-100> or "
            "auto for our own";
        float lv[WATER_LIGHT_VALUES], share;
        char *end = NULL;
        double v;
        int i;
        if (argc == 3) {
            v = strtod(argv[2], &end);
            if (end == argv[2] || *end || !(v >= 0.0 && v <= 100.0)) {
                complain("%s", usage);
                return;
            }
            conker_SetWaterLight((float)v);
        } else if (argc == 4) {
            v = !strcmp(argv[3], "auto") ? -1.0 : strtod(argv[3], &end);
            for (i = 0; i < WATER_LIGHT_VALUES && strcmp(argv[2], what[i]); i++)
                ;
            if (i == WATER_LIGHT_VALUES
                || (strcmp(argv[3], "auto")
                    && (end == argv[3] || *end || !(v >= lo[i] && v <= hi[i])))) {
                complain("%s", usage);
                return;
            }
            conker_SetWaterLightValue(i, (float)v);
        } else if (argc != 2) {
            complain("%s", usage);
            return;
        }
        share = conker_GetWaterLightValues(lv);
        reply("Light ripples %.0f %% with Clear / Ultra Clear, this level gets "
              "%.0f %% of it; size %.0f, speed %.0f %%, reach %.0f, indoor %.0f "
              "%% (this run only)", conker_GetWaterLight(), share * 100.0f,
              lv[WATER_LIGHT_SIZE], lv[WATER_LIGHT_SPEED],
              lv[WATER_LIGHT_REACH], lv[WATER_LIGHT_INDOOR]);
        return;
    }

    if (argc >= 2 && !strcmp(argv[1], "flow")) {
        /* In WATER_FLOW_* order (src/water.h). */
        static const char *const what[WATER_FLOW_VALUES] = {
            "strength", "strength2", "size", "size2", "sparkle", "speed",
            "shade" };
        static const char *const usage = "water flow wants on, off, strength "
            "<0-300>, strength2 <0-300>, size <10-2000>, size2 <10-2000>, "
            "sparkle <0-255>, speed <0-1000>, shade <0-100> or auto for the "
            "mode's own";
        float fl[WATER_FLOW_VALUES];
        int i, set;
        if (argc == 3 && (!strcmp(argv[2], "on") || !strcmp(argv[2], "off"))) {
            conker_SetWaterFlow(!strcmp(argv[2], "on"));
        } else if (argc == 4) {
            static const float lo[WATER_FLOW_VALUES] = { 0, 0, 10, 10, 0, 0, 0 };
            static const float hi[WATER_FLOW_VALUES] = {
                300, 300, 2000, 2000, 255, 1000, 100 };
            float v = !strcmp(argv[3], "auto") ? -1.0f : (float)atof(argv[3]);
            for (i = 0; i < WATER_FLOW_VALUES && strcmp(argv[2], what[i]); i++)
                ;
            if (i == WATER_FLOW_VALUES
                || (strcmp(argv[3], "auto") && !(v >= lo[i] && v <= hi[i]))) {
                complain("%s", usage);
                return;
            }
            conker_SetWaterFlowValue(i, v);
        } else if (argc != 2) {
            complain("%s", usage);
            return;
        }
        set = conker_GetWaterFlowValues(fl);
        reply("Ripples %s; strength %.0f %%%s, second layer %.0f %%%s, wave "
              "length %.0f%s / %.0f%s, sparkle %.0f %%%s, speed %.0f %%%s of "
              "the game's swirl, shade %.0f %%%s (this run only)",
              conker_GetWaterFlow() ? "on with Clear / Ultra Clear" : "off",
              fl[WATER_FLOW_A], (set & 1) ? " (set)" : "",
              fl[WATER_FLOW_B], (set & 2) ? " (set)" : "",
              fl[WATER_FLOW_SIZE_A], (set & 4) ? " (set)" : "",
              fl[WATER_FLOW_SIZE_B], (set & 8) ? " (set)" : "",
              fl[WATER_FLOW_SPARKLE], (set & 16) ? " (set)" : "",
              fl[WATER_FLOW_SPEED], (set & 32) ? " (set)" : "",
              fl[WATER_FLOW_SHADE], (set & 64) ? " (set)" : "");
        return;
    }
    if (argc >= 2 && !strcmp(argv[1], "fluid")) {
        static const char *const what[WATER_FLUID_VALUES] = {
            "depth", "least" };
        float fv[WATER_FLUID_VALUES];
        const char *name = "";
        int i, set;
        if (argc == 3 && (!strcmp(argv[2], "on") || !strcmp(argv[2], "off"))) {
            conker_SetWaterFluid(!strcmp(argv[2], "on"));
        } else if (argc == 4) {
            float v = !strcmp(argv[3], "auto") ? -1.0f : (float)atof(argv[3]);
            for (i = 0; i < WATER_FLUID_VALUES && strcmp(argv[2], what[i]); i++)
                ;
            if (i == WATER_FLUID_VALUES
                || (strcmp(argv[3], "auto")
                    && !(i == WATER_FLUID_DEPTH ? v >= 10.0f && v <= 10000.0f
                         : v >= 0.0f && v <= 100.0f))) {
                complain("water fluid wants on, off, depth <10-10000>, least "
                         "<0-100> or auto for the level's own");
                return;
            }
            conker_SetWaterFluidValue(i, v);
        } else if (argc != 2) {
            complain("water fluid wants on, off, depth <10-10000>, least "
                     "<0-100> or auto for the level's own");
            return;
        }
        set = conker_GetWaterFluidValues(fv, &name);
        reply("Fluids %s; here (%s): depth %.0f%s, least %.0f %%%s (this run"
              " only)",
              conker_GetWaterFluid() ? "on with Clear / Ultra Clear"
                                     : "left as drawn", name,
              fv[WATER_FLUID_DEPTH], (set & 1) ? " (set)" : "",
              fv[WATER_FLUID_LEAST] * 100.0f, (set & 2) ? " (set)" : "");
        return;
    }
    if (argc >= 2 && !strcmp(argv[1], "under")) {
        if (argc >= 3 && strcmp(argv[2], "on") && strcmp(argv[2], "off")) {
            complain("water under wants on or off");
            return;
        }
        if (argc >= 3)
            conker_SetWaterUnder(!strcmp(argv[2], "on"));
        reply("From under water: %s (this run only)",
              conker_GetWaterUnder()
                  ? "on (the game's look where the eye is below the surface)"
                  : "off (better water seen from below too, for comparing)");
        return;
    }
    if (argc >= 2 && !strcmp(argv[1], "mask")) {
        if (argc >= 3 && strcmp(argv[2], "on") && strcmp(argv[2], "off")) {
            complain("water mask wants on or off");
            return;
        }
        conker_SetWaterMask(argc >= 3 ? !strcmp(argv[2], "on")
                                      : !conker_GetWaterMask());
    } else if (argc >= 3 && !strcmp(argv[1], "detail")) {
        if (strcmp(argv[2], "half") && strcmp(argv[2], "full")) {
            complain("water detail wants half or full");
            return;
        }
        conker_SetWaterDetail(!strcmp(argv[2], "full"));
    } else if (argc >= 3 && (!strcmp(argv[1], "depth")
                             || !strcmp(argv[1], "shore"))) {
        int d = !strcmp(argv[1], "depth");
        float v = (float)atof(argv[2]);
        if (d ? v != 0.0f && (v < 10.0f || v > 10000.0f)
              : v < 0.0f || v > 100.0f) {
            complain(d ? "water depth wants 10 to 10000 (world units), or 0 for "
                         "the mode's own"
                       : "water shore wants 0 to 100 (percent)");
            return;
        }
        conker_SetWaterTuning(d ? v : -1.0f, d ? -1.0f : v, -1);
    } else if (argc >= 3 && !strcmp(argv[1], "view")) {
        for (view = 0; view < 6 && strcmp(argv[2], views[view]); view++)
            ;
        if (view == 6) {
            complain("water view wants off, share, leak, flow, rings or light");
            return;
        }
        conker_SetWaterTuning(-1.0f, -1.0f, view);
    } else if (argc >= 2) {
        for (mode = 0; mode < 4 && strcmp(argv[1], names[mode]); mode++)
            ;
        if (mode == 4) {
            complain("water wants original, clear, ultra, detail <half|full>, "
                     "depth <units>, shore <percent>, view "
                     "<off|share|leak|flow|rings|light>, mask [on|off], under "
                     "[on|off], fluid ..., flow ..., ripples ... or light ...");
            return;
        }
        conker_SetWater(mode);
    }
    conker_GetWaterTuning(&depth, &shore, &view);
    reply("Water %s, detail %s, depth %.0f, shore %.0f %%, view %s, debug view "
          "%s (this run only)", names[conker_GetWater()],
          conker_GetWaterDetail() ? "full" : "half", depth, shore, views[view],
          conker_GetWaterMask() ? "on: blue clear, orange coloured, magenta as "
          "drawn" : "off");
}

/* To-dos 106, 530, 531: the shadows baked into the levels, for this run only
 * (F2 Graphics keeps the settings). Executor thread, as the light maps'. */
static void cmd_shadows(int argc, char **argv)
{
    char line[160];
    int i;

    if (argc >= 2 && !strcmp(argv[1], "depth")) {
        char *end = NULL;
        double v = argc >= 3 ? strtod(argv[2], &end) : -1.0;
        if (argc < 3 || *end || !(v >= 0.0 && v <= 200.0)) {
            complain("shadows depth wants 0 to 200 (100 = the original)");
            return;
        }
        conker_SetWorldShadowDepth((float)v);
    } else if (argc >= 3 && !strcmp(argv[1], "smooth")
               && (!strcmp(argv[2], "on") || !strcmp(argv[2], "off"))) {
        conker_SetSmoothLightmaps(!strcmp(argv[2], "on"));
    } else if (argc >= 3 && !strcmp(argv[1], "glide")
               && (!strcmp(argv[2], "on") || !strcmp(argv[2], "off"))) {
        conker_SetLightmapGlide(!strcmp(argv[2], "on"));
    } else if (argc >= 2) {
        complain("shadows wants depth <0-200>, smooth <on|off> or glide "
                 "<on|off>");
        return;
    }
    reply("World shadows: depth %.0f %%, smooth %s, glide %s (this run only)",
          conker_GetWorldShadowDepth(),
          conker_GetSmoothLightmaps() ? "on" : "off",
          conker_GetLightmapGlide() ? "on" : "off");
    for (i = 0; lightmaps_describe(i, line, sizeof line); i++)
        reply("%s", line);
}

/* To-do 51: per-pixel character lighting off / on / in even frames only,
 * and its debug views (src/char_lighting.h), for this run only. */
static void cmd_lit(int argc, char **argv)
{
    static const char *const modes[3] = { "off", "on", "even" };
    static const char *const said[3] = {
        "off", "on", "on in even frames only"
    };
    int i, ramp, knee;

    conker_GetBlobSoft(&ramp, &knee);
    if (argc >= 2 && !strcmp(argv[1], "soft")) {
        if (argc < 3) {
            complain("lit soft wants <ramp 0-255> [knee 0-100]");
            return;
        }
        ramp = atoi(argv[2]);
        if (argc >= 4)
            knee = atoi(argv[3]);
        conker_SetBlobSoft(ramp, knee);
        conker_GetBlobSoft(&ramp, &knee);
    } else if (argc >= 3 && !strcmp(argv[1], "view")) {
        for (i = 0; i < LIT_VIEWS && strcmp(argv[2], g_lit_view_names[i]); i++)
            ;
        if (i == LIT_VIEWS) {
            complain("lit view wants off, vertex, key, ambient, blobs, term, "
                     "face or edge");
            return;
        }
        conker_SetLitView(i);
    } else if (argc >= 2 && !strcmp(argv[1], "rim")) {
        char *end = NULL;
        double v = argc >= 3 ? strtod(argv[2], &end) : -1.0;
        if (argc < 3 || *end || !(v >= 0.0 && v <= 100.0)) {
            complain("lit rim wants 0 to 100 (0 = off)");
            return;
        }
        conker_SetRimLight((float)v);
    } else if (argc >= 2) {
        for (i = 0; i < 3 && strcmp(argv[1], modes[i]); i++)
            ;
        if (i == 3) {
            complain("lit wants off, on, even, rim <0-100>, view <off|vertex|"
                     "key|ambient|blobs|term|face|edge> or soft <ramp> [knee]");
            return;
        }
        conker_SetPerPixel(i);
    }
    i = conker_GetPerPixel();
    reply("Per-pixel character lighting %s, rim light %.0f %%, view %s, blob "
          "softness ramp %d knee %d (this run only)",
          said[i >= 0 && i < 3 ? i : 0], conker_GetRimLight(),
          g_lit_view_names[conker_GetLitView()], ramp, knee);
}

/* To-do 526: wet fur by hand, its flat version to compare, and its values
 * (src/wet_look.h), for this run only. */
static void cmd_wet(int argc, char **argv)
{
    /* In WET_* order. */
    static const char *const what[WET_VALUES] = {
        "dark", "shine", "sharp", "time", "flatby" };
    static const float lo[WET_VALUES] = { 0, 0, 1, 0.5f, 0 };
    static const float hi[WET_VALUES] = { 90, 300, 200, 120, 95 };
    static const char *const usage = "wet wants on, off, <0-100>, hold <0-100>|off, "
        "flat on|off, dark <0-90>, shine <0-300>, sharp <1-200>, time <0.5-120>, "
        "flatby <0-95> or auto for our own value";
    float v[WET_VALUES], held, now;
    char *end = NULL;
    double n;
    int i;

    if (argc == 2 && (!strcmp(argv[1], "on") || !strcmp(argv[1], "off"))) {
        conker_SetWetFur(!strcmp(argv[1], "on"));
    } else if (argc == 2) {
        n = strtod(argv[1], &end);
        if (end == argv[1] || *end || !(n >= 0.0 && n <= 100.0)) {
            complain("%s", usage);
            return;
        }
        conker_WetAll((float)n, 0);
        reply("Everybody is %.0f %% wet from the next frame, then dries%s", n,
              conker_GetWetFur() ? "" : " (wet fur is off: wet on)");
        return;
    } else if (argc == 3 && !strcmp(argv[1], "hold")) {
        n = strtod(argv[2], &end);
        if (!strcmp(argv[2], "off"))
            n = -1.0;
        else if (end == argv[2] || *end || !(n >= 0.0 && n <= 100.0)) {
            complain("%s", usage);
            return;
        }
        conker_WetAll((float)n, 1);
    } else if (argc == 3 && !strcmp(argv[1], "flat")
               && (!strcmp(argv[2], "on") || !strcmp(argv[2], "off"))) {
        conker_SetWetFlat(!strcmp(argv[2], "on"));
    } else if (argc == 3) {
        n = !strcmp(argv[2], "auto") ? -1.0 : strtod(argv[2], &end);
        for (i = 0; i < WET_VALUES && strcmp(argv[1], what[i]); i++)
            ;
        if (i == WET_VALUES
            || (strcmp(argv[2], "auto")
                && (end == argv[2] || *end || !(n >= lo[i] && n <= hi[i])))) {
            complain("%s", usage);
            return;
        }
        conker_SetWetValue(i, (float)n);
    } else if (argc != 1) {
        complain("%s", usage);
        return;
    }
    conker_GetWetValues(v);
    now = conker_GetWet(&held);
    reply("Wet fur %s, flat fur %s; the player %.0f %% wet%s; dark %.0f %%, "
          "shine %.0f %%, sharp %.0f, dry in %.1f s, flat by %.0f %% (this run only)",
          conker_GetWetFur() ? "on" : "off", conker_GetWetFlat() ? "on" : "off",
          now, held >= 0.0f ? " (held)" : "", v[WET_DARK], v[WET_SHINE],
          v[WET_SHARP], v[WET_TIME], v[WET_FLAT_BY]);
}

/* To-do 288 part 2b: the texture packs on, switched while the game runs
 * (tex_packs.h; from the next frame), for this run only. The names are the
 * rest of the line (a name may have spaces); a pack called off: "|off". */
static void cmd_texpacks(int argc, char **argv)
{
    static char found[64][TEX_PACK_NAME];
    char list[512];
    const char *rest = line_rest();
    size_t at = 0;
    int n, i;

    (void)argv;
    if (argc >= 2) {
        char want[4096];
        size_t len = strlen(rest);
        if (len >= sizeof want) {
            complain("texpacks: the list is too long");
            return;
        }
        memcpy(want, rest, len + 1);
        while (len && isspace((unsigned char)want[len - 1]))
            want[--len] = 0;
        if (tex_packs_set(!_stricmp(want, "off") ? "" : want) < 0) {
            complain("texpacks: the packs stay as they were (the log says why)");
            return;
        }
    }
    n = tex_packs_found(found, 64);
    if (n < 0) {
        complain("The textures folder is off (RECOMP_TEX_REPLACE): no packs");
        return;
    }
    list[0] = 0;
    for (i = 0; i < n && at + strlen(found[i]) + 8 < sizeof list; i++)
        at += (size_t)snprintf(list + at, sizeof list - at, "%s%s", i ? ", " : "", found[i]);
    if (i < n)
        snprintf(list + at, sizeof list - at, ", ...");
    reply("Texture packs on: %s%s", *tex_packs_on() ? tex_packs_on() : "none",
          argc >= 2 ? " (from the next frame; this run only)" : "");
    reply("Folders in textures\\packs: %s", n ? list : "none");
}

/* To-do 235: off / on / the motion as colour, the strength, and the tuning
 * (ramp, longest smear, sharp middle), for this run only. */
static void cmd_mblur(int argc, char **argv)
{
    static const char *const names[3] = { "off", "on", "view" };
    int mode;
    float strength, lo, hi, max_px, middle;
    double a = -1.0, b = -1.0;
    char *end = NULL;

    conker_GetMotionBlur(&mode, &strength);
    if (argc >= 3) {
        a = strtod(argv[2], &end);
        if (*end)
            a = -1.0;
    }
    if (argc >= 4) {
        b = strtod(argv[3], &end);
        if (*end)
            b = -1.0;
    }
    if (argc >= 2 && !strcmp(argv[1], "strength")) {
        if (a < 0.0 || a > 100.0) {
            complain("mblur strength wants 0 to 100");
            return;
        }
        conker_SetMotionBlur(-1, (float)a);
    } else if (argc >= 2 && !strcmp(argv[1], "ramp")) {
        if (a < 0.0 || b <= a || b > 3600.0) {
            complain("mblur ramp wants <none under> <all from> in degrees a "
                     "second, e.g. 40 140");
            return;
        }
        conker_SetMotionBlurTuning((float)a, (float)b, -1.0f, -1.0f);
    } else if (argc >= 2 && !strcmp(argv[1], "max")) {
        if (a < 1.0 || a > 128.0) {
            complain("mblur max wants 1 to 128 (guest pixels)");
            return;
        }
        conker_SetMotionBlurTuning(-1.0f, -1.0f, (float)a, -1.0f);
    } else if (argc >= 2 && !strcmp(argv[1], "middle")) {
        if (a < 0.0 || a > 1.0) {
            complain("mblur middle wants 0 to 1 (share of the half diagonal)");
            return;
        }
        conker_SetMotionBlurTuning(-1.0f, -1.0f, -1.0f, (float)a);
    } else if (argc >= 2) {
        for (mode = 0; mode < 3 && strcmp(argv[1], names[mode]); mode++)
            ;
        if (mode == 3) {
            complain("mblur wants off, on, view, strength <0-100>, ramp <lo> "
                     "<hi>, max <px> or middle <0-1>");
            return;
        }
        conker_SetMotionBlur(mode, -1.0f);
    }
    conker_GetMotionBlur(&mode, &strength);
    conker_GetMotionBlurTuning(&lo, &hi, &max_px, &middle);
    reply("Motion blur %s, strength %.0f %%; none under %.0f, all from %.0f "
          "deg/s; longest %.0f px; sharp middle %.2f (this run only)",
          names[mode], strength, lo, hi, max_px, middle);
}

static void cmd_timescale(int argc, char **argv)
{
    int to = conker_TimescaleLast();

    if (argc >= 2) {
        char *end;
        long n = strtol(argv[1], &end, 0);
        if (*end || n < 0 || n > 300) {
            complain("timescale wants 0 to 300 (100 = normal; no value: swaps with the last)");
            return;
        }
        to = (int)n;
    }
    conker_SetTimescale(to);
    reply("Timescale %d%%", to);
}

/* To-do 123, for the test kit only (the user 2026-12-28: "there's no real reason to add it to the release"): the high frame
 * rate fixes on / off while the game runs, and the frame rate. Not in s_commands: no help, no Tab, and unknown unless the
 * kit started the game with RECOMP_HIGHFPSFIX_CMD=1 (scripts/test/characters-physics/fps_sweep/start.ps1). */
extern int conker_HighFpsFix(const char *name, int on, const char **list);
extern void conker_SetFrameRate(int fps);

static void cmd_highfpsfix(int argc, char **argv)
{
    const char *list;
    int on = -1;

    if (argc == 3 && !_stricmp(argv[1], "rate")) {
        const int n = atoi(argv[2]);
        if (n < 30 || n > 1000) {
            complain("highfpsfix rate wants 30 to 1000");
            return;
        }
        conker_SetFrameRate(n);
        reply("Frame rate %d until the game is closed", n);
        return;
    }
    if (argc == 3)
        on = !_stricmp(argv[2], "on") ? 1 : !_stricmp(argv[2], "off") ? 0 : -1;
    if (argc == 2 || argc > 3 || (argc == 3 && on < 0) || !conker_HighFpsFix(argc == 3 ? argv[1] : "all", on, &list)) {
        complain("highfpsfix wants nothing, <fix>|all on|off, or rate <n>");
        return;
    }
    reply("Above 30 fps as at 30: %s", list);
}

/* To-dos 313 / 240: a Dumbots match with no menus (recomp_manual.c
 * conker_MpStart). From the multiplayer menus (Mp_Frontend) or a match. */
extern void conker_MpStartAsk(int map, int bots, int minutes);   /* game thread does it */
extern void conker_MpStartClass(int k);

static void cmd_mpstart(int argc, char **argv)
{
    int map, bots = 11, minutes = 0, alone = 0, shc = 0, cls = -1;
    /* A last word "class=<k>": the player's class, the k-th (0-7) of the Tediz side's classes
     * of the map's era, not the first (to-do 63's tests: every class's keys). */
    if (argc >= 2 && _strnicmp(argv[argc - 1], "class=", 6) == 0) {
        cls = atoi(argv[argc - 1] + 6);
        if (cls < 0 || cls > 7) {
            complain("mpstart: class=0 to class=7 (the k-th Tediz class of the map's era)");
            return;
        }
        argc--;
    }
    /* A last word "shc": the player on the SHC side, class=<k> then counts SHC classes (to-do 314's
     * looks at the SHC classes). */
    if (argc >= 2 && _stricmp(argv[argc - 1], "shc") == 0) {
        shc = 1;
        argc--;
    }
    /* A last word "alone": every bot on the other side (the follow cam's killer test, to-do 241). */
    if (argc >= 2 && _stricmp(argv[argc - 1], "alone") == 0) {
        alone = 1;
        argc--;
    }
    if (argc < 2) {
        complain("mpstart <map 0-7> [bots 1-15] [minutes] [alone]");
        return;
    }
    map = atoi(argv[1]);
    if (argc >= 3)
        bots = atoi(argv[2]);
    if (argc >= 4)
        minutes = atoi(argv[3]);
    if (map < 0 || (map > 7 && !cmap_map_name(map)) || bots < 0 || bots > 15 || minutes < 0 || minutes > 99) {
        complain("mpstart <map 0-7, 8 = The Windmill> [bots 0-15] [minutes 0-99] [alone] [shc] [class=<k>]");
        return;
    }
    conker_MpStartClass(cls);
    conker_MpStartAsk(map, bots | (alone ? 0x80 : 0) | (shc ? 0x40 : 0), minutes);   /* MP_START_ALONE, _SHC */
    reply("Asked: map %d with %d bots%s%s%s (the [MPSTART] line says if it started)", map, bots,
          minutes ? "" : ", 20 min", alone ? ", all on the other side" : "", shc ? ", the player on SHC" : "");
}

/* MP-5 (to-do 66): this host's room code to the clipboard (a code holds the
 * address, so it is printed only with RECOMP_NET_LOG_IPS=1, a test switch). */
/* To-do 367: the Servers page's rows as it shows them; `servers pick <n>` = A on row n (0 first). */
static void cmd_servers(int argc, char **argv)
{
    char out[8192];
    if (argc >= 3 && !strcmp(argv[1], "pick")) {
        if (server_browser_pick(atoi(argv[2])))
            reply("Servers: row %d picked", atoi(argv[2]));
        else
            complain("The Servers page is not up");
        return;
    }
    server_browser_info(out, sizeof out);
    for (char *l = out, *e; l; l = e) { /* a line at a time: one reply holds about three rows */
        if ((e = strchr(l, '\n')) != NULL)
            *e++ = 0;
        reply("%s", l);
    }
}

static void cmd_roomcode(int argc, char **argv)
{
    char code[96];
    const char *why = "", *nc = getenv("RECOMP_ONLINE_NOCLIP");
    const int alone = nc && *nc == '1';     /* test copies leave the PC's clipboard alone */
    (void)argc;
    (void)argv;
    if (!net_xnet_room_code(code, sizeof code, &why)) {
        complain("No room code: %s", why);
        return;
    }
#ifdef _WIN32
    if (!alone && OpenClipboard(NULL)) {
        size_t len = strlen(code) + 1;
        HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, len);
        EmptyClipboard();
        if (h) {
            memcpy(GlobalLock(h), code, len);
            GlobalUnlock(h);
            if (!SetClipboardData(CF_TEXT, h))
                GlobalFree(h);
        }
        CloseClipboard();
    }
#else
    if (!alone)
        xbox_FramebufferWindowSetClipboard(code);
#endif
    if (getenv("RECOMP_NET_LOG_IPS") && *getenv("RECOMP_NET_LOG_IPS") == '1') {
        reply("Room code (copied): %s", code);
    } else {
        int digits = 0;
        const char *c;
        for (c = code; *c; c++)
            digits += *c >= '0' && *c <= '9';
        reply("Room code copied to the clipboard (%d digits)", digits);
    }
}

/* To-do 66, the reply code (docs/research/mp/66-reply-code-plan.md): the joiner's reply code to the
 * clipboard (shown only with RECOMP_NET_LOG_IPS=1: it holds this PC's outside address). */
static void cmd_replycode(int argc, char **argv)
{
    char code[96];
    (void)argc;
    (void)argv;
    if (!net_xnet_reply_code(code, sizeof code)) {
        complain("No reply code: join by a room code first (the code comes once STUN answered)");
        return;
    }
#ifdef _WIN32
    if (OpenClipboard(NULL)) {
        size_t len = strlen(code) + 1;
        HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, len);
        const char *e = getenv("RECOMP_ONLINE_NOCLIP");
        if (!(e && *e == '1')) {        /* test copies leave the PC's clipboard alone */
            EmptyClipboard();
            if (h) {
                memcpy(GlobalLock(h), code, len);
                GlobalUnlock(h);
                if (SetClipboardData(CF_TEXT, h))
                    h = NULL;
            }
        }
        if (h)
            GlobalFree(h);
        CloseClipboard();
    }
#else
    {
        const char *e = getenv("RECOMP_ONLINE_NOCLIP");
        if (!(e && *e == '1'))          /* test copies leave the PC's clipboard alone */
            xbox_FramebufferWindowSetClipboard(code);
    }
#endif
    if (getenv("RECOMP_NET_LOG_IPS") && *getenv("RECOMP_NET_LOG_IPS") == '1')
        reply("Reply code: %s", code);
    else
        reply("Reply code copied to the clipboard (%u characters)", (unsigned)strlen(code));
}

/* The host takes a reply code, as a paste in the lobby does (the lobby's line shows how it goes). */
static void cmd_reply(int argc, char **argv)
{
    char text[64] = "";
    int i;
    for (i = 1; i < argc; i++) {
        strncat_s(text, sizeof text, argv[i], _TRUNCATE);
    }
    if (!text[0]) {
        complain("reply <the joiner's reply code>");
        return;
    }
    online_menus_reply_take(text, "console");
    switch (online_menus_lobby_reply()) {
    case ONLINE_REPLY_CONNECTING: reply("Reply code taken: keepalives to the player for 60 s"); break;
    case ONLINE_REPLY_OTHER_ROOM: complain("That reply code is for another room"); break;
    case ONLINE_REPLY_OWN_CODE:   complain("That is your own room code"); break;
    case ONLINE_REPLY_BAD:        complain("That is not a reply code"); break;
    default:                      complain("Not taken (host a game first)"); break;
    }
}

/* To-do 66 (tests of the online Join's code box): text into the game's on-screen keyboard as if
 * typed on the PC's keyboard (a profile name too); "enter" / "esc" alone press Create / Cancel. */
static void cmd_type(int argc, char **argv)
{
    int i, n = 0;
    const char *c;
    if (argc < 2) {
        complain("Usage: type <text> | enter | esc");
        return;
    }
    if (server_browser_up()) {          /* to-do 367: a Servers / Host Game keyboard (server_browser.cpp) */
        char text[96];
        size_t len = 0;
        int n;
        if (argc == 2 && !strcmp(argv[1], "enter")) {
            if (server_browser_enter())
                reply("Keyboard: Done");
            else
                complain("No keyboard of the server browser is up");
            return;
        }
        text[0] = 0;
        for (i = 1; i < argc && len + 1 < sizeof text; i++)
            len += (size_t)snprintf(text + len, sizeof text - len, "%s%s", i > 1 ? " " : "", argv[i]);
        n = server_browser_type(text);
        if (n < 0)
            complain("No keyboard of the server browser is up");
        else
            reply("Keyboard: typed %d character(s)", n);
        return;
    }
    if (online_keypad_up()) {           /* the online Join's keypad page (online_overlay.cpp) */
        char text[96];
        size_t len = 0;
        if (argc == 2 && !strcmp(argv[1], "enter")) {
            online_keypad_enter();
            reply("Keypad: Join");
            return;
        }
        text[0] = 0;
        for (i = 1; i < argc && len + 1 < sizeof text; i++)
            len += (size_t)snprintf(text + len, sizeof text - len, "%s", argv[i]);
        reply("Keypad: typed %d character(s)", online_keypad_type(text));
        return;
    }
    if (!conker_NameKbSnap(NULL, NULL, NULL, NULL)) {
        complain("The game's keyboard is not on screen");
        return;
    }
    if (argc == 2 && (!strcmp(argv[1], "enter") || !strcmp(argv[1], "esc"))) {
        conker_NameKbType(argv[1][0] == 'e' && argv[1][1] == 'n' ? NAMEKB_CREATE : NAMEKB_CANCEL);
        reply("Pressed %s", argv[1]);
        return;
    }
    for (i = 1; i < argc; i++) {
        if (i > 1) {
            conker_NameKbType(' ');
            n++;
        }
        for (c = argv[i]; *c; c++, n++)
            conker_NameKbType((unsigned char)*c);
    }
    reply("Typed %d character(s)", n);
}

/* To-do 241: the follow cam's state for each local player (follow_cam.c). */
static void cmd_follow(int argc, char **argv)
{
    char line[512];
    (void)argc; (void)argv;
    follow_status(line, (int)sizeof line);
    reply("%s", line);
}

/* aimassist [on|off|auto] (to-do 378, tests): the multiplayer aim assist forced on / off for every player, or each
 * player's own setting again; alone it says what each local player has now and why. */
/* hudcolour [<rrggbb> | default | open] (to-do 545): the multiplayer HUD's colour, saved as its screen does; open = the screen. */
static void cmd_hudcolour(int argc, char **argv)
{
    float c[3];
    char t[8];
    if (argc >= 2 && !strcmp(argv[1], "open")) {
        reply(hud_colour_menu_open(1, "the console") ? "HUD Colour is open" : "another menu is up");
        return;
    }
    if (argc >= 2) {
        const char *v = !strcmp(argv[1], "default") ? HUD_COLOUR_DEFAULT : argv[1];
        if (!hud_colour_parse(v, c)) {
            complain("hudcolour [<six hex digits, red green blue> | default | open]");
            return;
        }
        hud_colour_text(c, t);
        mpo_set(HUD_COLOUR_KEY, t);     /* saved by the overlay's next frame, as every option */
        reply("HUD colour: %s", t);
        return;
    }
    hud_colour_now(c);
    hud_colour_text(c, t);
    reply("HUD colour: %s%s", t, !strcmp(t, HUD_COLOUR_DEFAULT) ? " (the game's own blue)" : "");
}

static void cmd_aimassist(int argc, char **argv)
{
    char line[512];
    if (argc >= 3 && (!strcmp(argv[1], "keys") || !strcmp(argv[1], "pad"))
        && (!strcmp(argv[2], "on") || !strcmp(argv[2], "off"))) {
        if (aim_assist_player_set(0, argv[1][0] == 'k', argv[2][1] == 'n') < 0) {
            complain("Player 1 has no profile to keep it in");
            return;
        }
    } else if (argc >= 2) {
        if (!strcmp(argv[1], "on"))
            aim_assist_force(1);
        else if (!strcmp(argv[1], "off"))
            aim_assist_force(0);
        else if (!strcmp(argv[1], "auto"))
            aim_assist_force(-1);
        else {
            complain("aimassist [on|off|auto] | aimassist keys|pad on|off");
            return;
        }
    }
    aim_assist_status(line, (int)sizeof line);
    reply("Aim assist: %s", line);
}

/* vote [map | pick <0-3> | skip | kick <n> | yes | no] (to-do 430): the votes in this game: how it stands, the players a vote
 * could put out, asking and answering as the pause's row and the answer keys do. */
static void cmd_vote(int argc, char **argv)
{
    VoteTarget who[15];
    const int n = votes_targets(who, 15);
    char s[480];
    int i;
    if (argc < 2) {
        for (i = 0; i < n; i++)
            reply("  %d %s", i, who[i].name);
        votes_text(s, sizeof s);
        reply("%s", s);
    } else if (!_stricmp(argv[1], "yes") || !_stricmp(argv[1], "no")) {
        if (votes_answer(!_stricmp(argv[1], "yes")))
            reply("Voted %s", !_stricmp(argv[1], "yes") ? "yes" : "no");
        else
            complain("No vote this copy could answer now");
    } else if (!_stricmp(argv[1], "map")) {
        if (votes_map_open())
            reply("A map vote for 20 seconds, as after a match");
        else
            complain("Only the host of a network game, with no vote running and four maps or more");
    } else if (!_stricmp(argv[1], "pick") && argc >= 3) {
        if (votes_pick(atoi(argv[2])))
            reply("Voted for map %d of the list", atoi(argv[2]));
        else
            complain("No map vote now, or not 0 to 3");
    } else if (!_stricmp(argv[1], "skip")) {
        if (!votes_can_ask(VOTE_SKIP))
            complain("Not in a match whose host allows Vote Skip");
        else {
            votes_console_ask(VOTE_SKIP, 0);
            reply("Asked for a vote to skip this map (vote says how it goes)");
        }
    } else if (!_stricmp(argv[1], "kick") && argc >= 3 && atoi(argv[2]) >= 0 && atoi(argv[2]) < n) {
        if (!votes_can_ask(VOTE_KICK))
            complain("Not in a match whose host allows Vote Kick");
        else {
            votes_console_ask(VOTE_KICK, who[atoi(argv[2])].id);
            reply("Asked for a vote to kick %s (vote says how it goes)", who[atoi(argv[2])].name);
        }
    } else
        complain("vote [map | pick <0-3> | skip | kick <n> | yes | no] (vote alone lists the players)");
}

/* netforge leave|rules|table|bots|awards|drop all|nothost|<peer> (to-do 380, tests; drop: to-do 385): this copy sends
 * one of the host's orders as a modified copy would; every receiver but one whose host this copy is drops it
 * ([NET] lines). */
static void cmd_netforge(int argc, char **argv)
{
    int n = argc >= 3 ? net_xnet_forge(argv[1], argv[2]) : -1;
    if (n < 0) {
        complain("netforge leave|rules|table|bots|awards|vote|drop all|nothost|<peer number>");
        return;
    }
    if (!n)
        complain("Sent to nobody (no such peer, or not in an online game)");
    else
        reply("The host's %s sent to %d peer%s as a modified copy would (see the [NET] lines)", argv[1], n,
              n > 1 ? "s" : "");
}

/* netclaim <kind> [a] [b] [rounds] (to-do 389, tests): this copy sends the game's own messages with claims no real
 * copy makes, a round a second (net_claims.c, from the game thread); the receivers drop them ([NET] "claimed")
 * and the host puts this copy out after four within 30 s. Kinds with two numbers take them before the rounds. */
/* netrules [unlocks on|off] [debug none|host|all] (to-dos 404 / 405, tests): this copy's own rules as host (what X
 * Configure's Allow MP Unlocks and Debug rows set), and the rules in force here. */
static void cmd_netrules(int argc, char **argv)
{
    static const char *const names[] = { "None", "Host", "All" };
    int i;
    for (i = 1; i + 1 < argc; i += 2) {
        if (!_stricmp(argv[i], "unlocks") && (!_stricmp(argv[i + 1], "on") || !_stricmp(argv[i + 1], "off")))
            net_rules_host_unlocks_set(!_stricmp(argv[i + 1], "on"));
        else if (!_stricmp(argv[i], "debug") && !_stricmp(argv[i + 1], "none"))
            net_rules_host_debug_set(NET_DEBUG_NONE);
        else if (!_stricmp(argv[i], "debug") && !_stricmp(argv[i + 1], "host"))
            net_rules_host_debug_set(NET_DEBUG_HOST);
        else if (!_stricmp(argv[i], "debug") && !_stricmp(argv[i + 1], "all"))
            net_rules_host_debug_set(NET_DEBUG_ALL);
        else {
            complain("netrules [unlocks on|off] [debug none|host|all]");
            return;
        }
    }
    reply("As host: Allow MP Unlocks %s, Debug %s. Here now: %s game, Multiplayer unlocks cheat %s, debug tools %s",
          net_rules_host_unlocks() ? "on" : "off", names[net_rules_host_debug() % 3],
          net_rules_networked() ? "an online" : "a local", net_rules_unlocks_ok() ? "allowed" : "held back",
          net_rules_debug_ok() ? "allowed" : "off");
}

/* gamemode [map|tdm|ffa] [limit <0-50>] (to-do 427): the game mode this copy hosts or plays alone, and Free for
 * All's Kill Limit (0 = Off); the mode in force in the match now. */
static void cmd_gamemode(int argc, char **argv)
{
    static const char *const starts[4] = { "one", "quarter", "third", "half" };
    int i, k, mode = -1, lim = -1, rev = -1, ab = -1, mut = -1, set = -1, start = -1, points = -1;
    char mine[64], now[64];
    for (i = 1; i < argc; i++) {
        if (!_stricmp(argv[i], "map"))
            mode = GM_MAP;
        else if (!_stricmp(argv[i], "tdm"))
            mode = GM_TDM;
        else if (!_stricmp(argv[i], "ffa"))
            mode = GM_FFA;
        else if (!_stricmp(argv[i], "gg"))
            mode = GM_GG;
        else if (!_stricmp(argv[i], "infection"))
            mode = GM_INF;          /* to-do 439 */
        else if (!_stricmp(argv[i], "juggernaut"))
            mode = GM_JUG;          /* to-do 523 */
        else if (!_stricmp(argv[i], "points") && i + 1 < argc && atoi(argv[i + 1]) >= 0 && atoi(argv[i + 1]) <= 50)
            points = atoi(argv[++i]);
        else if (!_stricmp(argv[i], "start") && i + 1 < argc) {
            for (i++, k = 0; k < 4; k++)
                if (!_stricmp(argv[i], starts[k]))
                    start = k;
            if (start < 0) {
                complain("gamemode infection start one|quarter|third|half");
                return;
            }
        }
        else if (!_stricmp(argv[i], "instant") && i + 1 < argc
                 && (!_stricmp(argv[i + 1], "on") || !_stricmp(argv[i + 1], "off")))
            gm_inf_instant_choose(!_stricmp(argv[++i], "on"));
        else if (!_stricmp(argv[i], "limit") && i + 1 < argc && atoi(argv[i + 1]) >= 0 && atoi(argv[i + 1]) <= 50)
            lim = atoi(argv[++i]);
        else if (!_stricmp(argv[i], "teamlimit") && i + 1 < argc && atoi(argv[i + 1]) >= 0 && atoi(argv[i + 1]) <= 100)
            gm_team_limit_choose(atoi(argv[++i]));
        else if (!_stricmp(argv[i], "order") && i + 1 < argc
                 && (!_stricmp(argv[i + 1], "normal") || !_stricmp(argv[i + 1], "reverse")))
            rev = !_stricmp(argv[++i], "reverse");
        else if (!_stricmp(argv[i], "abilities") && i + 1 < argc
                 && (!_stricmp(argv[i + 1], "on") || !_stricmp(argv[i + 1], "off")))
            ab = !_stricmp(argv[++i], "on");
        else if (!_stricmp(argv[i], "mutators") && i + 1 < argc && gm_mut_parse(argv[i + 1]) >= 0)
            mut = gm_mut_parse(argv[++i]);      /* to-do 511 */
        else if (!_stricmp(argv[i], "set") && i + 1 < argc && gm_set_parse(argv[i + 1]) >= 0)
            set = gm_set_parse(argv[++i]);      /* to-do 438 */
        else {
            complain("gamemode [map|tdm|ffa|gg|infection|juggernaut] [limit <0-50>] [teamlimit <0-100>] [order normal|reverse] [abilities on|off] "
                     "[start one|quarter|third|half] [instant on|off] [points <0-50>] "
                     "[mutators off|all|bigheads,lowgravity,oneshot,vampire] "
                     "[set normal|snipers|melee|explosives|pistols|automatics]");
            return;
        }
    }
    if (mode >= 0 || lim >= 0)
        gm_choose(mode, lim);
    if (rev >= 0 || ab >= 0)
        gm_gg_choose(rev, ab);
    if (mut >= 0)
        gm_mut_choose(mut);
    if (set >= 0)
        gm_set_choose(set);
    if (start >= 0)
        gm_inf_choose(start);
    if (points >= 0)
        gm_jug_choose(points);
    gm_mut_text(gm_mut_chosen(), mine, sizeof mine);
    gm_mut_text(gm_mut_now(), now, sizeof now);
    reply("This copy's game mode: %s, Kill Limit %d%s, a team's %d, Gun Game order %s, abilities %s, Infection start %s, Instant Infection %s, Juggernaut points %d, mutators %s, "
          "weapon set %s. "
          "In this match: %s, mutators %s, weapon set %s",
          gm_mode_name(gm_chosen()), gm_kill_limit_chosen(), gm_kill_limit_chosen() ? "" : " (Off)", gm_team_limit_chosen(),
          gm_gg_reverse_chosen() ? "reverse" : "normal", gm_gg_abilities_chosen() ? "on" : "off",
          starts[gm_inf_start_chosen() & 3], gm_inf_instant_chosen() ? "on" : "off", gm_jug_points_chosen(), mine,
          gm_set_name(gm_set_chosen()), gm_ours() ? gm_mode_name(gm_now()) : "no mode of ours", now,
          gm_set_name(gm_set_now()));
}

/* preset [list | save|load|delete <name>] (to-do 512): Configure Game's saved presets. */
static void cmd_preset(int argc, char **argv)
{
    static const char *const verb[] = { "", "save", "load", "delete" };
    const char *name = line_rest();
    char nm[MP_PRESET_NAME], t[640];
    int i, k;
    if (argc < 2 || !_stricmp(argv[1], "list")) {
        const int n = mp_presets_count();
        for (i = 0; i < n; i++)
            if (mp_presets_name(i, nm, sizeof nm) && mp_presets_text(i, t, sizeof t))
                reply("  %s: %s", nm, t);
        reply("%d preset%s (%d at most), presets.ini in the save folder", n, n == 1 ? "" : "s", MP_PRESETS_MAX);
        return;
    }
    for (k = 1; k <= 3 && _stricmp(argv[1], verb[k]); k++)
        ;
    while (*name && *name != ' ')
        name++;
    while (*name == ' ')
        name++;
    if (k > 3 || !*name)
        complain("preset [list | save <name> | load <name> | delete <name>]");
    else if (!online_menus_preset_ask(k, name))
        complain("Not now: in the multiplayer menus, out of a match, with a name that has a letter or a digit");
    else
        reply("Asked: preset %s \"%s\" (the [PRESET] line in the log says how it went)", verb[k], name);
}

/* ggstage [<player 0-15> <stage 1-11>] (to-do 425, tests): a Gun Game player's stage (its weapon, 11 = every weapon
 * done: the win) on the machine that owns the player (the host for its bots); with nothing: every player's stage. */
static void cmd_ggstage(int argc, char **argv)
{
    char line[256];
    if (argc >= 3) {
        const int r = gm_gg_stage_force(atoi(argv[1]), atoi(argv[2]));
        if (r < 0) {
            complain(r == -1 ? "Not in a Gun Game match" : "That player is not this copy's (the host owns its bots)");
            return;
        }
    } else if (argc != 1) {
        complain("ggstage [<player 0-15> <stage 1-11>]");
        return;
    }
    gm_gg_stages_text(line, sizeof line);
    reply("Gun Game stages (player:stage/kills): %s", line);
}

/* spawns [map <0-7>|<n>|next|prev|back|mark [note]|marks|list|off] (to-do 474): steps through every spawn spot of a
 * multiplayer map, ours and the map's own, with noclip on and a panel (spawn_tour.c). */
static void cmd_spawns(int argc, char **argv)
{
    static const struct { const char *word; int what; } words[] = {
        { "next", TOUR_NEXT }, { "prev", TOUR_PREV }, { "back", TOUR_BACK }, { "mark", TOUR_MARK },
        { "map", TOUR_MAP }, { "turn", TOUR_TURN }, { "off", TOUR_STOP },
    };
    char note[80] = "", line[320];
    int what = -1, n = 0, i;
    const char *no;

    if (argc == 2 && !_stricmp(argv[1], "marks")) {
        for (i = 0; spawn_tour_marks(i, line, sizeof line); i++)
            reply("%s", line);
        reply("%d spot%s marked as broken (spawn_marks.txt in the save folder)", i, i == 1 ? "" : "s");
        return;
    }
    if (argc == 2 && !_stricmp(argv[1], "list")) {
        for (i = 0; spawn_tour_list(i, line, sizeof line); i++)
            reply("%s", line);
        if (!i)
            complain("Type spawns on a multiplayer map first");
        return;
    }
    if (argc == 1)
        what = TOUR_START;
    else if (isdigit((unsigned char)argv[1][0]) && argc == 2) {
        what = TOUR_GO;
        n = atoi(argv[1]) - 1;
    }
    for (i = 0; what < 0 && i < (int)(sizeof words / sizeof words[0]); i++)
        if (!_stricmp(argv[1], words[i].word))
            what = words[i].what;
    if (what < 0 || ((what == TOUR_MAP || what == TOUR_TURN) && (argc != 3 || !isdigit((unsigned char)argv[2][0])))) {
        complain("spawns [map <0-7> | <n> | next | prev | back | turn <degrees> | mark [note] | marks | list | off]");
        return;
    }
    if (what == TOUR_MAP || what == TOUR_TURN)
        n = atoi(argv[2]);
    for (i = 2; what == TOUR_MARK && i < argc; i++) {
        if (i > 2)
            strcat_s(note, sizeof note, " ");
        if (strlen(note) + strlen(argv[i]) + 2 < sizeof note)
            strcat_s(note, sizeof note, argv[i]);
    }
    if ((no = spawn_tour_refused(what, n)) != NULL) {
        complain("%s", no);
        return;
    }
    spawn_tour_ask(what, n, note);
    if (what == TOUR_START)
        reply("The panel names each spot: arrow keys or D-pad left / right step, down marks it as broken, up goes back "
              "to it");
    else if (what == TOUR_MAP)
        reply("Loading it; the first spot comes by itself");
}

/* ffaspots [list|go <n>|redo] (to-do 427): Free for All's spawn spots of our own on this map (16, made from the bots'
 * route nodes), player 1 at one of them as a spawn there would face (the shots for the user's check). */
/* To-do 246: the graphics pool, the game's fixed ~34 MB for models and pictures. */
static void cmd_memory(int argc, char **argv)
{
    PoolInfo p;

    (void)argc; (void)argv;
    if (caff_pool_info(&p))
        reply("Graphics memory: %.2f MB free, largest gap %.2f MB, %u of %u blocks", p.free_b / 1048576.0,
              p.gap_b / 1048576.0, p.blocks, p.most);
    else
        reply("No graphics memory yet");
}

/* To-do 510: the match awards' numbers; "kills" is the boards' own. */
static void cmd_awards(int argc, char **argv)
{
    char line[256];
    int i;

    (void)argc; (void)argv;
    for (i = 0; match_awards_line(i, line, sizeof line); i++)
        if (line[0])
            reply("%s", line);
}

/* To-do 465: the score line's numbers, against the pause board; top / corner: where it stands, to compare. */
static void cmd_standing(int argc, char **argv)
{
    GmStanding s;
    int v, n = 0;

    if (argc >= 2 && (!_stricmp(argv[1], "top") || !_stricmp(argv[1], "corner"))) {
        score_line_place(!_stricmp(argv[1], "top"));
        reply("The score line stands at the %s until the game ends", !_stricmp(argv[1], "top") ? "top middle" : "bottom right");
        return;
    }
    for (v = 0; v < 2; v++)
        if (gm_standing(v, &s) && s.slot >= 0) {
            reply("view %d: player %d place %d of %d%s, %s %d of %d, %s%s", v, s.slot, s.place, s.players,
                  s.tied ? " (level with others)" : "",
                  s.mode == GM_INF ? "SHC left" : s.mode == GM_JUG ? "points" : s.gun_game ? "weapon" : "kills", s.value, s.limit,
                  s.shown ? "shown" : "hidden",
                  s.lead_age >= 0.0f && s.lead_age < GM_LEAD_SHOW_S ? s.lead_won ? ", took the lead" : ", lost the lead" : "");
            n++;
        }
    if (!n)
        reply("No Free for All or Gun Game match");
}

static void cmd_ffaspots(int argc, char **argv)
{
    float x, y, z, h;
    int n, i;
    if (argc >= 2 && !_stricmp(argv[1], "redo"))
        gm_spots_redo();
    n = gm_spot_count();
    if (argc >= 3 && !_stricmp(argv[1], "go")) {
        float face = argc >= 4 ? (float)atof(argv[3]) : -1.0f;    /* a heading to try (the spot shots) */
        i = atoi(argv[2]);
        if (argc >= 4 && (face < 0.0f || face >= 360.0f)) {
            complain("The heading is 0-359 degrees");
            return;
        }
        if (!gm_spot_go(i, face)) {
            complain("No spot %d here (%d spots on this map)", i, n);
            return;
        }
        gm_spot_get(i, &x, &y, &z, &h);
        if (face >= 0.0f)
            reply("At spot %d: %.0f %.0f %.0f, facing %.0f (a spawn there faces %.0f)", i, x, y, z, face, h);
        else
            reply("At spot %d: %.0f %.0f %.0f, facing %.0f", i, x, y, z, h);
        return;
    }
    if (argc >= 2 && _stricmp(argv[1], "list") && _stricmp(argv[1], "redo")) {
        complain("ffaspots [list | go <n> [heading] | redo]");
        return;
    }
    if (!n) {
        reply("No spots of our own on this map (no bot routes here, or not a multiplayer map)");
        return;
    }
    for (i = 0; i < n; i++) {
        gm_spot_get(i, &x, &y, &z, &h);
        reply("Spot %d: %.0f %.0f %.0f, facing %.0f", i, x, y, z, h);
    }
}

/* voice [mute|unmute <n>] (to-do 429): the other players who could talk, who does, who is muted here. */
static void cmd_voice(int argc, char **argv)
{
    VoicePerson who[16];
    const int n = voice_people(who, 16);        /* with voice chat off too (to-do 428: the mutes are text chat's) */
    int i, heard;
    if (argc >= 3 && (!_stricmp(argv[1], "mute") || !_stricmp(argv[1], "unmute"))) {
        i = atoi(argv[2]);
        if (i < 0 || i >= n) {
            complain("No such player (voice lists them)");
            return;
        }
        voice_mute(who[i].id, !_stricmp(argv[1], "mute"));
        reply("%s: %s", who[i].name, !_stricmp(argv[1], "mute") ? "muted here" : "heard again");
        return;
    }
    if (argc != 1) {
        complain("voice [mute|unmute <n>]");
        return;
    }
    i = voice_mark(&heard);
    reply("Voice chat %s, the microphone %s%s; %d other player%s", voice_on() ? "on" : "off",
          !i ? "closed" : i == 'T' ? "open to the team" : i == 'P' ? "open to the players near" : "open to everyone",
          heard && i ? " and heard" : "", n, n == 1 ? "" : "s");
    for (i = 0; i < n; i++)
        reply("  %d %s%s%s", i, who[i].name, who[i].talking ? ", talking" : "", who[i].muted ? ", muted" : "");
}

/* chat ... (to-do 428): writes a line as the box does; what is shown; a modified copy's datagrams (tests). */
static void cmd_chat(int argc, char **argv)
{
    static const char *const why[] = { "sent", "nothing to send", "too fast: 5 lines in 10 seconds",
                                       "not in an online lobby or match (or text chat is off)", "no team to write to now" };
    static TextChatLine l[32];
    const char *text = line_rest();
    char st[320];
    int i, n, r;
    if (argc < 2 || (argc == 2 && !_stricmp(argv[1], "list"))) {
        n = argc < 2 ? 0 : text_chat_lines(l, 32, 0.0f);
        for (i = 0; i < n; i++)
            reply("  %u %.1f s %s%s, team %d: %s", l[i].serial, l[i].age, l[i].team_only ? "(Team) " : "",
                  l[i].name[0] ? l[i].name : "(this player)", l[i].team, l[i].text);
        text_chat_stats(st, sizeof st);
        reply("Text chat: %s; %s", !text_chat_online() ? "not here (no online game, or off)" : text_chat_online() == 1
              ? "in the lobby" : text_chat_teams() ? "in a match, with teams" : "in a match without teams", st);
        return;
    }
    if (!_stricmp(argv[1], "forge")) {
        n = argc == 3 ? text_chat_forge(argv[2]) : -1;
        if (n < 0)
            complain("chat forge flood|long|broken|control|team|length|format");
        else
            reply("%d datagram%s sent as a modified copy would", n, n == 1 ? "" : "s");
        return;
    }
    r = 0;
    if (argc > 2 && (!_stricmp(argv[1], "team") || !_stricmp(argv[1], "all"))) {
        r = !_stricmp(argv[1], "team");
        while (*text && *text != ' ')
            text++;
        while (*text == ' ')
            text++;
    }
    r = text_chat_send(text, r);
    if (r == TEXT_CHAT_SENT)
        reply("%s", why[r]);
    else
        complain("Not sent: %s", why[r]);
}

/* namefilter <text> (to-do 406, tests): the text as the name filter shows another player's name. */
static void cmd_namefilter(int argc, char **argv)
{
    char out[96];
    const char *text = line_rest();
    (void)argv;
    if (argc < 2 || !*text) {
        complain("namefilter <a player name to try>");
        return;
    }
    if (name_filter_censor(text, out, sizeof out))
        reply("Hidden: %s (the name filter is %s)", out, name_filter_on() ? "on" : "off: names show as they are");
    else
        reply("Shown as it is: %s", out);
}

static void cmd_netclaim(int argc, char **argv)
{
    int a = 0, b = 0, rounds = 1, two = 0, one = 0;
    if (argc >= 2) {
        two = !strcmp(argv[1], "stats") || !strcmp(argv[1], "team") || !strcmp(argv[1], "end");
        one = !strcmp(argv[1], "event") || !strcmp(argv[1], "hit") || !strcmp(argv[1], "flood")
              || !strcmp(argv[1], "level");
    }
    if (argc >= 3 && (two || one))
        a = atoi(argv[2]);
    if (argc >= 4 && two)
        b = atoi(argv[3]);
    if (argc >= 2 + two * 2 + one + 1)
        rounds = atoi(argv[1 + two * 2 + one + 1]);
    if (argc < 2 || !net_claim_forge_ask(argv[1], a, b, rounds)) {
        complain("netclaim stats <kills> <score>|team <a> <b>|death|steal|event <n>|hit <kind>|flood <kind>|"
                 "end <a> <b>|assign|level <0|1> [rounds]");
        return;
    }
    reply("Forged %s claims: %d round%s a second apart, as a modified copy would (see the [NET] lines)", argv[1],
          rounds, rounds == 1 ? "" : "s");
}

/* mpdetail [all|<n>|off|load on|off] (to-do 314, step 1: the preview): a match's characters drawn
 * with their class-select models; alone it says what is loaded and built. */
static void cmd_mpdetail(int argc, char **argv)
{
    char line[900];
    if (argc >= 3 && !strcmp(argv[1], "load")
        && (!strcmp(argv[2], "on") || !strcmp(argv[2], "off") || !strcmp(argv[2], "auto"))) {
        mp_detail_set_load(!strcmp(argv[2], "auto") ? -1 : argv[2][1] == 'n');
        reply("Select models: %s", !strcmp(argv[2], "auto") ? "load as the option says"
              : argv[2][1] == 'n' ? "load with the next match" : "not loaded with the next match");
        return;
    }
    if (argc >= 2 && (!strcmp(argv[1], "log") || !strcmp(argv[1], "helmet") || !strcmp(argv[1], "head")
                      || !strcmp(argv[1], "headshot"))) {
        if (mp_detail_research(argv[1], argc >= 3 ? argv[2] : NULL, line, (int)sizeof line))
            reply("%s", line);
        else
            complain("%s", line);
        return;
    }
    if (argc >= 2) {
        if (!strcmp(argv[1], "all"))
            mp_detail_want(MP_DETAIL_ALL);
        else if (!strcmp(argv[1], "off"))
            mp_detail_want(MP_DETAIL_NONE);
        else if (!strcmp(argv[1], "auto"))
            mp_detail_want(MP_DETAIL_UNSET);
        else if (argv[1][0] >= '0' && argv[1][0] <= '9' && atoi(argv[1]) < 64)
            mp_detail_want(atoi(argv[1]));
        else {
            complain("mpdetail [all|<character 0-63>|off|auto] | load on|off|auto | log on|off | helmet 0|1 "
                     "| head 0|1 | headshot <n>|followed");
            return;
        }
    }
    mp_detail_status(line, (int)sizeof line);
    reply("Detailed characters: %s", line);
}

/* photo ...: photo mode's panel by script (to-do 516; overlay.cpp). */
static void cmd_photo(int argc, char **argv)
{
    char out[240];

    if (overlay_photo_cmd(argc, argv, out, sizeof(out)))
        reply("%s", out);
    else
        complain("%s", out);
}

/* pose <clip> [0-100] | pose off | pose (to-do 515): Conker held in a moment of one of his animations, in photo
 * mode. The game thread does it at its next frame; `pose` alone says what came of it. */
static void cmd_pose(int argc, char **argv)
{
    char out[200];

    if (argc < 2) {
        photo_pose_status(out, sizeof out);
        reply("Pose: %s", out);
        return;
    }
    if (!photo_active() || photo_freecam()) {
        complain("pose needs photo mode (photo on)");
        return;
    }
    if (!_stricmp(argv[1], "off")) {
        photo_pose_ask(NULL, 0.0f);
        reply("His own pose from the next frame");
        return;
    }
    if (!_stricmp(argv[1], "play") || !_stricmp(argv[1], "pause")) {
        photo_pose_play(!_stricmp(argv[1], "play"));
        reply("The pose %s", !_stricmp(argv[1], "play") ? "plays on" : "holds its moment");
        return;
    }
    photo_pose_ask(argv[1], argc >= 3 ? (float)atof(argv[2]) : 50.0f);
    reply("Pose %s asked for; pose says what came of it", argv[1]);
}

static void cmd_freecam(int argc, char **argv)
{
    int on = !photo_freecam();

    if (argc >= 2 && !strcmp(argv[1], "at")) {
        float v[5];
        int i;
        if (argc == 2) {
            if (!photo_freecam_pose(v))
                complain("freecam at needs freecam on (freecam)");
            else
                reply("Freecam at %.0f %.0f %.0f, yaw %.1f, pitch %.1f", v[0], v[1], v[2], v[3], v[4]);
            return;
        }
        if (argc != 7) {
            complain("freecam at <x> <y> <z> <yaw> <pitch> (degrees; yaw 0 = +z, 90 = +x)");
            return;
        }
        for (i = 0; i < 5; i++)
            v[i] = (float)atof(argv[i + 2]);
        if (!photo_freecam_place(v))
            complain("freecam at needs freecam on (freecam)");
        else
            reply("Freecam to %.0f %.0f %.0f, yaw %.1f, pitch %.1f", v[0], v[1], v[2], v[3], v[4]);
        return;
    }
    if (argc >= 2) {
        if (!strcmp(argv[1], "on") || !strcmp(argv[1], "1"))
            on = 1;
        else if (!strcmp(argv[1], "off") || !strcmp(argv[1], "0"))
            on = 0;
        else {
            complain("freecam wants on or off (no value: swaps it)");
            return;
        }
    }
    photo_freecam_set(on);
    reply("Freecam %s", on ? "on (not in multiplayer, under pause or the pause menu)" : "off");
}

static void cmd_warp(int argc, char **argv)
{
    char name[80];
    int level;

    if (argc < 2) {
        complain("warp list, warp <level>, warp soak <level>, warp cp list [level], "
                 "warp cp <number>, warp scene <level> <scene>");
    } else if (!strcmp(argv[1], "soak") && argc >= 3) {
        const char *no = conker_WarpRefused();

        level = warp_level_arg(argv[2]);
        if (level < 0) {
            complain("No level called %s (warp list shows them)", argv[2]);
            return;
        }
        if (no) {
            complain("%s", no);
            return;
        }
        watch_load_guard("the warp loads a level");
        conker_WarpSoak(level);
        reply("Warping, as the soak test loads it. Nothing is saved until the main menu");
    } else if (!strcmp(argv[1], "scene") && argc >= 4) {
        const char *no;
        int scene;

        if (!cutscene_args(argv[2], argv[3], &level, &scene))
            return;
        no = conker_CutsceneRefused(level, 1);
        if (no) {
            complain("%s", no);
            return;
        }
        watch_load_guard("the warp loads a level");
        conker_WarpToCutscene(level, scene);
        reply("Warping. Nothing is saved until the main menu");
    } else if (!strcmp(argv[1], "list")) {
        for (int p = 0; p < WARP_LEVELS; p++) {
            const int i = conker_LevelSorted(p);
            if (conker_WarpLevelName(i))
                reply("  %2d  %s", i, conker_WarpLevelName(i));
        }
    } else if (!strcmp(argv[1], "cp") && argc >= 3 && !strcmp(argv[2], "list")) {
        int only = argc >= 4 ? warp_level_arg(argv[3]) : -1;
        if (argc >= 4 && only < 0) {
            complain("No level called %s (warp list shows them)", argv[3]);
            return;
        }
        for (int i = 0; i < WARP_CHECKPOINTS; i++) {
            level = conker_WarpCheckpoint(i, name, sizeof(name));
            if (level >= 0 && (only < 0 || level == only))
                reply("  %3d  level %2d  %s", i, level, name);
        }
    } else if (!strcmp(argv[1], "cp") && argc >= 3) {
        char *end;
        long cp = strtol(argv[2], &end, 0);
        if (*end || conker_WarpCheckpoint((int)cp, NULL, 0) < 0) {
            complain("No checkpoint %s (warp cp list shows them)", argv[2]);
            return;
        }
        warp_go((int)cp, -1);
    } else {
        level = warp_level_arg(argv[1]);
        if (level < 0) {
            complain("No level called %s (warp list shows them)", argv[1]);
            return;
        }
        warp_go(-1, level);
    }
}

/* ---- position, spots, values, characters (to-dos 155, 156, 158) -------------- */

static const char *level_name(int level)
{
    /* Multiplayer's maps as the game's map list names them (user
     * 2026-11-11; Beach Dead conker-notes 2026-10-27). Not warp targets. */
    static const char *const mp[] = {
        "Beach Dead", "Fortress Deux", "Castle Von Tedistein", "A Bridge Too Narrow",
        "Three Towers", "Doon", "T.M.S Spamono", "The Ditch",
    };
    static char b[24];
    const char *n = conker_WarpLevelName(level);
    if (n)
        return n;
    if (level >= 0x4B && level <= 0x52 && mp[level - 0x4B])
        return mp[level - 0x4B];
    snprintf(b, sizeof b, "0x%02X", level);
    return b;
}

/* "x y z" as the console prints a place. */
/* Who the player is: "Conker" in the story; on a multiplayer map (flag [0x007819D5]) the class played, as
 * "Player-<class>[S|T]" (user 2026-12-08: you never play Conker there). The class: the player's slot 0 in the
 * match's slot table ([0x007761F4] = its record in the class table 0x00777ED0, 0x40 bytes: +8 side, 1 = Tediz,
 * +0x14 kind 1-6, docs on branch mp2-systemlink). */
static const char *player_name(void)
{
    static const char *const kinds[] = { "?", "Demolisher", "Grunt", "Thermophile", "Long Ranger", "Sky Jockey",
                                         "Sneeker" };
    static char name[48];
    uint8_t mp = 0, cls = 0xFF;
    uint32_t side = 0, kind = 0, count = 0;
    if (!conker_Peek(0x007819D5u, &mp, 1) || !mp)
        return "Conker";
    conker_Peek(0x007761F4u, &cls, 1);
    conker_Peek(0x00777EC4u, &count, 4);
    if (cls >= count || count > 64)
        return "Player";
    conker_Peek(0x00777ED0u + 0x40u * cls + 8u, &side, 4);
    conker_Peek(0x00777ED0u + 0x40u * cls + 0x14u, &kind, 4);
    snprintf(name, sizeof name, "Player-%s[%c]", kind >= 1 && kind <= 6 ? kinds[kind] : "?", side ? 'T' : 'S');
    return name;
}

static void say_place(const char *what, float x, float y, float z)
{
    reply("%s %s %.0f %.0f %.0f (%s)", player_name(), what, x, y, z, level_name(conker_Level()));
}

static void cmd_pos(int argc, char **argv)
{
    float x, y, z;
    (void)argc; (void)argv;
    if (!conker_PlayerPos(&x, &y, &z)) {
        complain("Not in a level (pos works where Conker is)");
        return;
    }
    say_place("is at", x, y, z);
}

static int parse_float(const char *s, float *out);

/* pubtitle (to-do 296): the Pub Menu's board titles in the room. */
static const char *const s_pub_boards[6] = { "mp", "options", "chapters", "game1", "game2", "game3" };

static int pub_board(const char *s)
{
    for (int i = 0; i < 6; i++)
        if (!_stricmp(s, s_pub_boards[i]) || (s[0] == '0' + i && !s[1]))
            return i;
    return -1;
}

static void cmd_pubtitle(int argc, char **argv)
{
    float x, y, z, size = 0.0f;
    int b;

    if (argc <= 1) {
        for (b = 0; b < 6; b++) {
            conker_PubTitleGet(b, &x, &y, &z, &size);
            reply("%d %s: %.0f %.0f %.0f, size %.2f", b, s_pub_boards[b], x, y, z, size);
        }
        return;
    }
    if (!_stricmp(argv[1], "show")) {
        b = argc > 2 ? pub_board(argv[2]) : -1;
        if (argc > 2 && b < 0 && _stricmp(argv[2], "off")) {
            complain("Which board? mp, options, chapters, game1, game2, game3 (or 0-5), or off");
            return;
        }
        conker_PubTitle(b, 2, 0, 0, 0, 0);
        if (b < 0)
            reply("Titles as he walks again");
        else
            reply("%s's title shown wherever he is", s_pub_boards[b]);
        return;
    }
    b = pub_board(argv[1]);
    if (b < 0) {
        complain("Which board? mp, options, chapters, game1, game2, game3 (or 0-5)");
        return;
    }
    if (argc >= 5) {
        if (!parse_float(argv[2], &x) || !parse_float(argv[3], &y) || !parse_float(argv[4], &z)
            || (argc >= 6 && (!parse_float(argv[5], &size) || size <= 0.0f))) {
            complain("pubtitle <board> <x> <y> <z> [size]");
            return;
        }
        conker_PubTitle(b, 1, x, y, z, size);
    } else if (argc != 2) {
        complain("pubtitle <board> <x> <y> <z> [size]");
        return;
    }
    conker_PubTitleGet(b, &x, &y, &z, &size);
    reply("%s: %.0f %.0f %.0f, size %.2f", s_pub_boards[b], x, y, z, size);
}

static int parse_float(const char *s, float *out)
{
    char *end;
    double v = strtod(s, &end);
    if (end == s || *end)
        return 0;
    *out = (float)v;
    return 1;
}

/* tp <x> <y> <z> | tp <character number> | tp cam */
static void cmd_tp(int argc, char **argv)
{
    float x, y, z;

    if (!conker_PlayerPos(&x, &y, &z)) {
        complain("Not in a level (tp works where Conker is)");
        return;
    }
    if (argc == 4) {
        if (!parse_float(argv[1], &x) || !parse_float(argv[2], &y)
            || !parse_float(argv[3], &z)) {
            complain("tp wants three numbers: tp <x> <y> <z>");
            return;
        }
    } else if (argc == 2 && !_stricmp(argv[1], "cam")) {
        if (!photo_freecam_pos(&x, &y, &z)) {
            complain("tp cam needs freecam on (freecam), then fly where he goes");
            return;
        }
    } else if (argc == 2 && isdigit((unsigned char)argv[1][0])) {
        int n = atoi(argv[1]);
        if (!conker_CharPos(n, &x, &y, &z)) {
            complain("No character %d (chars lists the ones near)", n);
            return;
        }
        x += 40.0f;                     /* beside it, not inside */
    } else {
        complain("tp <x> <y> <z> | tp <number from chars> | tp cam (freecam's camera)");
        return;
    }
    conker_Teleport(x, y, z);
    say_place("goes to", x, y, z);
}

/* Spots: <save dir>\spots.txt, one "<level> <name> <x> <y> <z>" a line. */
#define MAX_SPOTS 256
typedef struct { int level; char name[40]; float x, y, z; } Spot;

static int spots_load(Spot *sp)
{
    char path[MAX_PATH], line[256];
    FILE *f;
    int n = 0;

    snprintf(path, sizeof path, "%s\\spots.txt", settings_save_dir());
    if (fopen_s(&f, path, "r") || !f)
        return 0;
    while (n < MAX_SPOTS && fgets(line, sizeof line, f)) {
        Spot *s = &sp[n];
        if (line[0] == ';' || line[0] == '#')
            continue;
        if (sscanf_s(line, "%x %39s %f %f %f", &s->level, s->name,
                     (unsigned)sizeof s->name, &s->x, &s->y, &s->z) == 5)
            n++;
    }
    fclose(f);
    return n;
}

static int spots_save(const Spot *sp, int n)
{
    char path[MAX_PATH];
    FILE *f;

    snprintf(path, sizeof path, "%s\\spots.txt", settings_save_dir());
    if (fopen_s(&f, path, "w") || !f)
        return 0;
    fputs("; Saved spots (console: spot save|go|list|delete <name>): level (hex), name, x y z\n", f);
    for (int i = 0; i < n; i++)
        fprintf(f, "%02X %s %.1f %.1f %.1f\n", sp[i].level, sp[i].name, sp[i].x, sp[i].y,
                sp[i].z);
    return fclose(f) == 0;
}

static void cmd_spot(int argc, char **argv)
{
    static Spot sp[MAX_SPOTS];
    int n = spots_load(sp), level = conker_Level(), i, found = -1;
    float x, y, z;

    if (argc == 2 && !_stricmp(argv[1], "list")) {
        int shown = 0;
        for (i = 0; i < n; i++)
            if (sp[i].level == level) {
                reply("%s: %.0f %.0f %.0f", sp[i].name, sp[i].x, sp[i].y, sp[i].z);
                shown++;
            }
        reply("%d spot%s in %s (%d in all, spots.txt in the save folder)", shown,
              shown == 1 ? "" : "s", level_name(level), n);
        return;
    }
    if (argc != 3 || (_stricmp(argv[1], "save") && _stricmp(argv[1], "go")
                      && _stricmp(argv[1], "delete"))) {
        complain("spot save|go|delete <name> | spot list (spots are kept per level)");
        return;
    }
    for (i = 0; i < n; i++)
        if (sp[i].level == level && !_stricmp(sp[i].name, argv[2]))
            found = i;
    if (!_stricmp(argv[1], "save")) {
        if (!conker_PlayerPos(&x, &y, &z)) {
            complain("Not in a level");
            return;
        }
        if (found < 0) {
            if (n == MAX_SPOTS) {
                complain("Too many spots (%d): delete some first", MAX_SPOTS);
                return;
            }
            found = n++;
            sp[found].level = level;
            strncpy_s(sp[found].name, sizeof sp[found].name, argv[2], _TRUNCATE);
        }
        sp[found].x = x;
        sp[found].y = y;
        sp[found].z = z;
        if (!spots_save(sp, n))
            complain("Could not write spots.txt");
        else
            reply("Spot saved: %.0f %.0f %.0f (%s)", x, y, z, level_name(conker_Level()));
        return;
    }
    if (found < 0) {
        complain("No spot %s in %s (spot list)", argv[2], level_name(level));
        return;
    }
    if (!_stricmp(argv[1], "delete")) {
        sp[found] = sp[--n];
        if (!spots_save(sp, n))
            complain("Could not write spots.txt");
        else
            reply("Spot %s deleted", argv[2]);
        return;
    }
    if (!conker_PlayerPos(&x, &y, &z)) {
        complain("Not in a level");
        return;
    }
    conker_Teleport(sp[found].x, sp[found].y, sp[found].z);
    say_place("goes to", sp[found].x, sp[found].y, sp[found].z);
}

/* set energy|lives|cash|oxygen <n> */
static void cmd_set(int argc, char **argv)
{
    static const char *const names[] = { "energy", "lives", "cash", "oxygen" };
    static const int lo[] = { 1, 0, 0, 0 }, hi[] = { 6, 100, 1000000, 72 };
    char *end;
    long v;
    int i;

    for (i = 0; argc == 3 && i < 4 && _stricmp(argv[1], names[i]); i++)
        ;
    if (argc != 3 || i == 4) {
        complain("set energy <1-6> | lives <0-100> | cash <0-1000000> | oxygen <seconds of air, 0-72>");
        return;
    }
    v = strtol(argv[2], &end, 10);
    if (*end || v < lo[i] || v > hi[i]) {
        complain("set %s wants %d to %d", names[i], lo[i], hi[i]);
        return;
    }
    if (!conker_SetValue(i, (int)v)) {
        complain("Not in the story (set works on Conker in a story level)");
        return;
    }
    reply("%s set to %ld%s", names[i], v, i == 3 ? " s" : "");
}

static void cmd_kill(int argc, char **argv)
{
    int mp;
    (void)argc; (void)argv;
    mp = follow_kill_local();           /* a multiplayer match: player 1 dies the game's way */
    if (mp > 0) {
        reply("Player 1 dies (the countdown, then the follow cam)");
        return;
    }
    if (mp < 0) {
        complain("Player 1 is not alive");
        return;
    }
    if (!conker_Kill()) {
        complain("Not in the story (kill works on Conker in a story level)");
        return;
    }
    reply("Conker dies (a life lost)");
    watch_load_guard("the death reloads the level");
}

/* id [last]: what is in the middle of the picture (to-do 173, src/id_tool.c). The answer comes a frame or two later
 * (id_tool_console_frame), so a script asks again with `id last`. */
static void cmd_id(int argc, char **argv)
{
    char line[ID_LINES][ID_LINE];
    float at[2];

    if (argc >= 2 && !_stricmp(argv[1], "last")) {
        const int n = id_tool_text(line, at);
        for (int i = 0; i < n; i++)
            reply("%s", line[i]);
        if (!n)
            complain("Nothing named yet (id asks)");
        return;
    }
    if (argc >= 2) {
        complain("id wants nothing, or last");
        return;
    }
    id_tool_ask();
}

/* idtool [on|off]: the same all the time, in a box on the screen (no word: swaps). */
static void cmd_idtool(int argc, char **argv)
{
    int on = !id_tool_get();

    if (argc >= 2) {
        if (!_stricmp(argv[1], "on"))
            on = 1;
        else if (!_stricmp(argv[1], "off"))
            on = 0;
        else {
            complain("idtool wants on or off (no value: swaps)");
            return;
        }
    }
    id_tool_set(on);
    reply("ID Tool: %s", on ? "on (a cross in the middle; id puts it in the log and the texture's name on the clipboard)" : "off");
}

static void cmd_chars(int argc, char **argv)
{
    ConkerChar list[40];
    int n = conker_CharsNear(list, 40), max = argc >= 2 ? atoi(argv[1]) : 20;

    (void)argv;
    if (n < 0) {
        complain("Not in a level");
        return;
    }
    if (max <= 0 || max > 40)
        max = 20;
    for (int i = 0; i < n && i < max; i++)
        reply("%3d  %-24s %6.0f away  energy %d", list[i].index, list[i].name,
              list[i].dist, list[i].energy);
    reply("%d character%s (nearest first; tp <number> goes there)", n, n == 1 ? "" : "s");
}

/* ---- key binds (to-do 157): settings.ini's [binds]; the keys reach us through
 * overlay.cpp's window hook (--debug, not while typing). ---- */
static int bind_key_ok(const char *name)
{
    int vk = controls_parse_key(name);
    return vk > 0 && vk < 0x100 && vk != VK_LBUTTON && vk != VK_RBUTTON && vk != VK_MBUTTON
           && vk != VK_XBUTTON1 && vk != VK_XBUTTON2;
}

static void cmd_bind(int argc, char **argv)
{
    char cmd[200] = "";
    int n = settings_bind_count();

    if (argc == 1 || (argc == 2 && !_stricmp(argv[1], "list"))) {
        for (int i = 0; i < n; i++)
            reply("%s: %s", settings_bind_key(i), settings_bind_command(i));
        reply("%d key%s bound (bind <key> <command>, unbind <key>, bind reset)", n,
              n == 1 ? "" : "s");
        return;
    }
    if (argc == 2 && !_stricmp(argv[1], "reset")) {
        settings_binds_reset();
        overlay_binds_changed();
        reply("Key binds back to the defaults (none)");
        return;
    }
    if (argc < 3) {
        complain("bind <key> <command> | bind list | bind reset (bind f5 warp Windmill)");
        return;
    }
    if (!bind_key_ok(argv[1])) {
        complain("No key called %s (F3's names: f5, k, numpad1, home, ...; no mouse buttons)",
                 argv[1]);
        return;
    }
    for (int i = 2; i < argc; i++) {
        if (i > 2)
            strcat_s(cmd, sizeof cmd, " ");
        strcat_s(cmd, sizeof cmd, argv[i]);
    }
    if (!settings_bind_set(argv[1], cmd)) {
        complain("Could not save it (48 keys at most)");
        return;
    }
    overlay_binds_changed();
    reply("%s runs: %s", argv[1], cmd);
}

static void cmd_unbind(int argc, char **argv)
{
    if (argc == 2 && !_stricmp(argv[1], "all")) {
        settings_binds_reset();
        overlay_binds_changed();
        reply("No key bound");
        return;
    }
    if (argc != 2) {
        complain("unbind <key> | unbind all");
        return;
    }
    for (int i = 0; i < settings_bind_count(); i++)
        if (!_stricmp(settings_bind_key(i), argv[1])) {
            settings_bind_set(argv[1], NULL);
            overlay_binds_changed();
            reply("%s runs nothing now", argv[1]);
            return;
        }
    complain("%s is not bound (bind list)", argv[1]);
}

/* ---- dev tools: scripts, waits, pad, shot, mark (to-dos 166-168, 174) -------- */

/* What a script or a pipe line waits for before its next line or its reply.
 * A command that takes time sets the hold of the runner whose line it is
 * (s_hold_for); typed lines and binds have none and don't wait. */
enum { HOLD_NONE, HOLD_WAIT, HOLD_LOAD, HOLD_SHOT, HOLD_SCRIPT, HOLD_SCENE };

typedef struct {
    int kind;
    ULONGLONG start, until, quiet_since;
    int started, level0;
    long seq;
} Hold;

static Hold s_pipe_hold, s_script_hold;
static Hold *s_hold_for;        /* the runner of the line running now */
static int s_skip_echo;         /* the pipe's own line: no "> line" in its reply */
static const char *s_cur_line;  /* that line as written (echo, mark: the rest) */

static void run_line(const char *line, int typed);

/* The text after the command's first word, spaces kept. */
static const char *line_rest(void)
{
    const char *p = s_cur_line ? s_cur_line : "";
    while (*p && isspace((unsigned char)*p))
        p++;
    while (*p && !isspace((unsigned char)*p))
        p++;
    while (*p && isspace((unsigned char)*p))
        p++;
    return p;
}

static int need_runner(const char *cmd)
{
    if (s_hold_for)
        return 1;
    complain("%s works in a script (exec) or through the command pipe", cmd);
    return 0;
}

static void cmd_wait(int argc, char **argv)
{
    char *end;
    double s = argc >= 2 ? strtod(argv[1], &end) : -1;

    if (argc < 2 || *end || s < 0 || s > 3600) {
        complain("wait wants seconds (0-3600, 0.5 works)");
        return;
    }
    if (!need_runner("wait"))
        return;
    s_hold_for->kind = HOLD_WAIT;
    s_hold_for->until = GetTickCount64() + (ULONGLONG)(s * 1000.0);
}

static void cmd_waitload(int argc, char **argv)
{
    char *end;
    long s = argc >= 2 ? strtol(argv[1], &end, 0) : 120;

    if (argc >= 2 && (*end || s < 1 || s > 3600)) {
        complain("waitload wants the most seconds to wait (1-3600; default 120)");
        return;
    }
    if (!need_runner("waitload"))
        return;
    memset(s_hold_for, 0, sizeof(*s_hold_for));
    s_hold_for->kind = HOLD_LOAD;
    s_hold_for->start = GetTickCount64();
    s_hold_for->until = s_hold_for->start + (ULONGLONG)s * 1000;
    s_hold_for->level0 = conker_Level();
    s_hold_for->started = conker_LevelLoading();
}

/* Until the cutscene playing ends (the parts it goes on into too); with none
 * playing, one starting within 10 s, as waitload. */
static void cmd_waitscene(int argc, char **argv)
{
    char *end;
    long s = argc >= 2 ? strtol(argv[1], &end, 0) : 600;

    if (argc >= 2 && (*end || s < 1 || s > 3600)) {
        complain("waitscene wants the most seconds to wait (1-3600; default 600)");
        return;
    }
    if (!need_runner("waitscene"))
        return;
    memset(s_hold_for, 0, sizeof(*s_hold_for));
    s_hold_for->kind = HOLD_SCENE;
    s_hold_for->start = GetTickCount64();
    s_hold_for->until = s_hold_for->start + (ULONGLONG)s * 1000;
    s_hold_for->started = conker_SceneBusy();
}

static void cmd_pad(int argc, char **argv)
{
    if (argc < 2) {
        complain("pad wants presses as RECOMP_PAD_LIVE lines: a:100 lup:2000 &rt:300 "
                 "p2-start mouse:40,0 mouse:600,0:1500");
        return;
    }
    for (int i = 1; i < argc; i++)
        if (!xbox_PadLiveLine(argv[i])) {
            complain("pad: too many presses waiting, %s left out", argv[i]);
            return;
        }
    reply("pad %s", line_rest());
}

/* key / wheel (the multiplayer branch's to-do 63 tests and main's to-do 192 kits, one command
 * since the merge of 2026-12-09): keys of the keyboard and mouse as if typed, for a test copy
 * without the focus (nothing reaches it from the real keyboard; a test game's window sits off
 * every screen and never in front, where a click doesn't reach the game: this presses Mouse 1,
 * W-16's Attack, as a held mouse would). Keys go to the toolkit's keyboard layer as the window's
 * key messages do (xbox_KbmKey: the game's bound keys and everything that asks whether a key is
 * held), not to the window's own hotkeys (F1, F2, ...). Two forms: "key <name|0xVK> [ms|down|up]"
 * (one key) and "key <key>[:ms] ..." (several at once, each held its time). A timed press is let
 * go by keys_frame. The wheel goes the window's way (overlay_wheel_as_typed: the Unlocked
 * Camera's zoom, the multiplayer weapon wheel, the bound wheel keys). */
void xbox_KbmKey(unsigned input, int down);
void overlay_wheel_as_typed(int notches);

#define KEY_HELD_MAX 16
#define KEY_MS_DEFAULT 150
static struct {
    int input;
    ULONGLONG until;
} s_key_held[KEY_HELD_MAX];

static void keys_frame(void)
{
    const ULONGLONG now = GetTickCount64();

    for (int i = 0; i < KEY_HELD_MAX; i++)
        if (s_key_held[i].input && now >= s_key_held[i].until) {
            xbox_KbmKey((unsigned)s_key_held[i].input, 0);
            s_key_held[i].input = 0;
        }
}

/* A key by its name as F3 and settings.ini give it, or 0x<vk>: its input number (256 / 257 =
 * the wheel up / down), -1 for none. */
static int key_input(const char *name)
{
    char *end;
    int input;

    if (!_strnicmp(name, "0x", 2)) {
        input = (int)strtol(name, &end, 16);
        if (*end)
            return -1;
    } else
        input = controls_parse_key(name);
    return input <= 0 || input > 257 ? -1 : input;
}

/* A key pressed and held for ms (held already: its time starts again); 0 = no free slot. */
static int key_hold(int input, long ms)
{
    int slot = -1;

    for (int j = 0; j < KEY_HELD_MAX && slot < 0; j++)
        if (s_key_held[j].input == input)
            slot = j;
    for (int j = 0; j < KEY_HELD_MAX && slot < 0; j++)
        if (!s_key_held[j].input)
            slot = j;
    if (slot < 0)
        return 0;
    s_key_held[slot].until = GetTickCount64() + (ULONGLONG)ms;
    s_key_held[slot].input = input;
    xbox_KbmKey((unsigned)input, 1);
    return 1;
}

static void cmd_key(int argc, char **argv)
{
    char *end;
    long ms;
    int input;

    if (argc < 2) {
        complain("key <name|0xVK> [ms | down | up], or key <key>[:ms] ... (several at once): "
                 "default 150 ms; names as F3 and settings.ini give them (g, 1, ctrl, space, "
                 "mouse1, wheelup ...)");
        return;
    }
    /* one key with a time, down or up */
    if (argc == 3 && !strchr(argv[1], ':')
        && (!_stricmp(argv[2], "down") || !_stricmp(argv[2], "up")
            || (argv[2][0] >= '0' && argv[2][0] <= '9'))) {
        input = key_input(argv[1]);
        if (input < 0) {
            complain("key: no such key %s (names as F3 and settings.ini give them, or 0x<vk>)",
                     argv[1]);
            return;
        }
        if (input >= 256) {
            complain("key: the wheel takes no time, down or up (key %s alone, or wheel <notches>)",
                     argv[1]);
            return;
        }
        for (int i = 0; i < KEY_HELD_MAX; i++)  /* a press of its own replaces a timed one */
            if (s_key_held[i].input == input)
                s_key_held[i].input = 0;
        if (!_stricmp(argv[2], "up")) {
            xbox_KbmKey((unsigned)input, 0);
            reply("key %s up", controls_key_name(input));
            return;
        }
        if (!_stricmp(argv[2], "down")) {
            xbox_KbmKey((unsigned)input, 1);
            reply("key %s down (key %s up lets go)", controls_key_name(input), argv[1]);
            return;
        }
        ms = strtol(argv[2], &end, 0);
        if (*end || ms < 1 || ms > 600000) {
            complain("key: ms 1-600000, down or up");
            return;
        }
        if (!key_hold(input, ms)) {
            complain("key: %d keys held already, %s left out", KEY_HELD_MAX, argv[1]);
            return;
        }
        reply("key %s for %ld ms", controls_key_name(input), ms);
        return;
    }
    /* keys at once, each held its time */
    for (int i = 1; i < argc; i++) {
        char name[48], *colon;

        ms = KEY_MS_DEFAULT;
        snprintf(name, sizeof name, "%s", argv[i]);
        if ((colon = strchr(name, ':')) != NULL) {
            *colon = '\0';
            ms = strtol(colon + 1, &end, 10);
            if (*end || ms < 1 || ms > 600000) {
                complain("key: %s wants its time in ms (1-600000)", argv[i]);
                return;
            }
        }
        input = key_input(name);
        if (input < 0) {
            complain("key: no key called %s (F3's names: mouse1, ctrl, space, q ...)", name);
            return;
        }
        if (input >= 256) {                 /* wheelup / wheeldown: one notch */
            overlay_wheel_as_typed(input == 256 ? 1 : -1);
            continue;
        }
        if (!key_hold(input, ms)) {
            complain("key: %d keys held already, %s left out", KEY_HELD_MAX, argv[i]);
            return;
        }
    }
    reply("key %s", line_rest());
}

static void cmd_wheel(int argc, char **argv)
{
    char *end;
    long n = argc >= 2 ? strtol(argv[1], &end, 0) : 0;

    if (argc < 2 || *end || n == 0 || n < -20 || n > 20) {
        complain("wheel <notches>: + up (away from you), - down; -20 to 20, not 0");
        return;
    }
    overlay_wheel_as_typed((int)n);
    reply("wheel %+ld", n);
}

/* To-do 360's tests: a multiplayer cylinder list (the menus, the pause, the
 * respawn-point pane) asked for row n, and A on it, as the mouse's hover and
 * click ask (menu_mouse.cpp): posted mouse messages don't reach a test copy's
 * pointer in a match. */
void conker_MenuCylGo(int target, int press);
static void cmd_menulist(int argc, char **argv)
{
    char *end;
    long n = argc >= 2 ? strtol(argv[1], &end, 0) : -1;
    int a = argc >= 3 && !_stricmp(argv[2], "a");

    if (argc < 2 || *end || n < 0 || n > 31 || (argc >= 3 && !a)) {
        complain("menulist <row 0-31> [a]: the list's selection to that row (and A on it)");
        return;
    }
    conker_MenuCylGo((int)n, a ? 1 : 0);    /* 1 = MENU_CYL_A (menu_page.h) */
    reply("menulist: row %ld%s asked", n, a ? ", A" : "");
}

/* A name of letters, digits, - _ . only (the file name in shots\). */
static int shot_name_ok(const char *n)
{
    if (!*n || strlen(n) > 80 || n[0] == '.')
        return 0;
    for (; *n; n++)
        if (!isalnum((unsigned char)*n) && *n != '-' && *n != '_' && *n != '.')
            return 0;
    return 1;
}

/* A shot into <save dir>\shots\<name>.png (taken by the overlay at this
 * frame's present, before any menu of ours is drawn); a runner's line waits
 * for the file. 0 when it can't. */
static long shot_take(const char *name)
{
    char path[MAX_PATH], why[160];
    long seq;

    snprintf(path, sizeof(path), "%s\\shots", settings_save_dir());
    CreateDirectoryA(path, NULL);
    snprintf(path, sizeof(path), "%s\\shots\\%s%s", settings_save_dir(), name,
             _stricmp(name + (strlen(name) > 4 ? strlen(name) - 4 : 0), ".png") ? ".png"
                                                                               : "");
    seq = overlay_dev_shot(path, why, sizeof(why));
    if (!seq) {
        complain("No shot: %s", why);
        return 0;
    }
    if (s_hold_for) {
        memset(s_hold_for, 0, sizeof(*s_hold_for));
        s_hold_for->kind = HOLD_SHOT;
        s_hold_for->seq = seq;
        s_hold_for->until = GetTickCount64() + 10000;
    }
    return seq;
}

static void stamp_now(char *out, size_t size)
{
    SYSTEMTIME t;
    GetLocalTime(&t);
    snprintf(out, size, "%04u-%02u-%02u_%02u-%02u-%02u", t.wYear, t.wMonth, t.wDay,
             t.wHour, t.wMinute, t.wSecond);
}

static void cmd_shot(int argc, char **argv)
{
    char name[96];

    if (argc >= 2) {
        if (!shot_name_ok(argv[1])) {
            complain("shot wants a name of letters, digits, - _ . (no name: the date and time)");
            return;
        }
        snprintf(name, sizeof(name), "%s", argv[1]);
    } else {
        char stamp[32];
        stamp_now(stamp, sizeof(stamp));
        snprintf(name, sizeof(name), "shot_%s", stamp);
    }
    shot_take(name);
}

static const char *level_name(int level);

/* Where the game is, one line (to-do 169): level, checkpoint, the story's
 * part, place, cutscene, what Conker is doing, weapon, what B does (to-do
 * 201), vehicle, camera, frame rate, then what we changed. */
static void state_line(char *out, size_t size)
{
    const int level = conker_Level();
    float x, y, z;
    size_t n;
    uint32_t on = cheats_active();
    ConkerState st;
    double fps = overlay_fps_now();

    conker_State(&st);
    n = (size_t)snprintf(out, size, "level %s (0x%02X)", level_name(level), level & 0xFF);
    if (n < size && st.checkpoint >= 0)
        n += (size_t)snprintf(out + n, size - n, " | cp %d %s (spawn %d)", st.checkpoint,
                              st.cp_name, st.spawn);
    if (n < size && st.part)
        n += (size_t)snprintf(out + n, size - n, " | story %s%d %s",
                              edit_save_word(st.chapter), st.part,
                              edit_save_part_name(st.chapter, st.part));
    if (n < size && conker_PlayerPos(&x, &y, &z))
        n += strcmp(player_name(), "Conker")    /* a multiplayer map: who plays (user 2026-12-08) */
             ? (size_t)snprintf(out + n, size - n, " | %s at %.0f %.0f %.0f", player_name(), x, y, z)
             : (size_t)snprintf(out + n, size - n, " | pos %.0f %.0f %.0f", x, y, z);
    if (n < size && st.scene >= 0)
        n += (size_t)snprintf(out + n, size - n, " | cutscene %d (%.1f of %.1f s)", st.scene,
                              st.scene_s, st.scene_len);
    if (n < size && st.doing)
        n += (size_t)snprintf(out + n, size - n, " | %s", st.doing);
    if (n < size && st.weapon)
        n += st.weapon_name
             ? (size_t)snprintf(out + n, size - n, " | weapon %s", st.weapon_name)
             : (size_t)snprintf(out + n, size - n, " | weapon 0x%02X", st.weapon);
    if (n < size && st.b_doing)
        n += st.b_doing_name
             ? (size_t)snprintf(out + n, size - n, " | B doing %s", st.b_doing_name)
             : (size_t)snprintf(out + n, size - n, " | B doing 0x%02X", st.b_doing);
    if (n < size && st.b_here)
        n += st.b_here_name
             ? (size_t)snprintf(out + n, size - n, " | B %s", st.b_here_name)
             : (size_t)snprintf(out + n, size - n, " | B 0x%02X", st.b_here);
    if (n < size && st.b_after)
        n += st.b_after_name
             ? (size_t)snprintf(out + n, size - n, ", then %s", st.b_after_name)
             : (size_t)snprintf(out + n, size - n, ", then 0x%02X", st.b_after);
    if (n < size && st.carry[0])
        n += (size_t)snprintf(out + n, size - n, " | carries %s", st.carry);
    if (n < size && st.vehicle[0])
        n += (size_t)snprintf(out + n, size - n, " | vehicle %s", st.vehicle);
    if (n < size && st.camera)
        n += (size_t)snprintf(out + n, size - n, " | camera 0x%X", st.camera);
    if (n < size && fps > 0.0)
        n += (size_t)snprintf(out + n, size - n, " | %.0f fps", fps);
    if (n < size && conker_LevelLoading())
        n += (size_t)snprintf(out + n, size - n, " | loading");
    if (n < size && conker_Timescale() != 100)
        n += (size_t)snprintf(out + n, size - n, " | timescale %d%%", conker_Timescale());
    if (n < size && conker_Noclip())
        n += (size_t)snprintf(out + n, size - n, " | noclip");
    if (n < size && photo_freecam())
        n += (size_t)snprintf(out + n, size - n, " | freecam");
    else if (photo_active() && st.doing && !strcmp(st.doing, "photo mode"))
        ;   /* the keys' set said it already: once (user 2026-11-11) */
    else if (n < size && photo_active())
        n += (size_t)snprintf(out + n, size - n, " | photo mode");
    else if (n < size && photo_frozen())
        n += (size_t)snprintf(out + n, size - n, " | paused");
    for (int id = 0; id < CHEAT_COUNT && n < size; id++)
        if (on & CHEAT_BIT(id))
            n += (size_t)snprintf(out + n, size - n, "%s%s",
                                  n && strstr(out, " | cheats ") ? ", " : " | cheats ",
                                  cheat_name(id));
}

static void cmd_state(int argc, char **argv)
{
    char line[MAX_TEXT];
    (void)argc; (void)argv;
    state_line(line, sizeof(line));
    reply("%s", line);
}

static int s_marks;

static void cmd_mark(int argc, char **argv)
{
    char line[MAX_TEXT - 40], name[96], stamp[32];
    const char *note = line_rest();
    (void)argc; (void)argv;

    s_marks++;
    state_line(line, sizeof(line));
    stamp_now(stamp, sizeof(stamp));
    fprintf(stderr, "[MARK] %d%s%s | %s | %s\n", s_marks, note[0] ? " " : "", note,
            stamp, line);
    reply("Mark %d%s%s: %s", s_marks, note[0] ? " " : "", note, line);
    snprintf(name, sizeof(name), "mark_%s_%d", stamp, s_marks);
    shot_take(name);
}

static void cmd_echo(int argc, char **argv)
{
    (void)argc; (void)argv;
    reply("%s", line_rest());
}

/* Scripts: a stack of files (exec inside a script runs the other file, then
 * goes on), one line a frame, holding on the waits. # or ; starts a comment
 * line. The first error stops them all. */
#define SCRIPT_DEPTH 4
#define SCRIPT_LINES 2000

typedef struct {
    char *text;                 /* the file, lines ended by '\0' */
    char *line[SCRIPT_LINES];
    int lineno[SCRIPT_LINES];
    int n, at;
    char name[MAX_PATH];
} Script;

static Script s_scripts[SCRIPT_DEPTH];
static int s_nscripts;
static ULONGLONG s_script_t0;

static void script_pop(void)
{
    Script *sc = &s_scripts[--s_nscripts];
    free(sc->text);
    memset(sc, 0, sizeof(*sc));
}

static void script_stop_all(void)
{
    while (s_nscripts)
        script_pop();
    memset(&s_script_hold, 0, sizeof(s_script_hold));
}

/* The file as given, else in the save folder; .txt may be left out. */
static FILE *script_open(const char *arg, char *found, size_t size)
{
    char try_[MAX_PATH];
    const int has_ext = strchr(arg, '.') != NULL && strrchr(arg, '.') > strrchr(arg, '\\');
    const int absolute = arg[0] == '\\' || (arg[0] && arg[1] == ':');
    FILE *f = NULL;

    for (int pass = 0; pass < 4 && !f; pass++) {
        const int in_save = pass >= 2, ext = pass & 1;
        if ((in_save && absolute) || (ext && has_ext))
            continue;
        snprintf(try_, sizeof(try_), "%s%s%s%s", in_save ? settings_save_dir() : "",
                 in_save ? "\\" : "", arg, ext ? ".txt" : "");
        if (!fopen_s(&f, try_, "rb") && f)
            snprintf(found, size, "%s", try_);
        else
            f = NULL;
    }
    return f;
}

static int script_push(const char *arg)
{
    Script *sc;
    FILE *f;
    long len;
    char *p;
    int lineno = 0;

    if (s_nscripts == SCRIPT_DEPTH) {
        complain("exec: scripts nested more than %d deep", SCRIPT_DEPTH);
        return 0;
    }
    sc = &s_scripts[s_nscripts];
    f = script_open(arg, sc->name, sizeof(sc->name));
    if (!f) {
        complain("exec: no file %s (a path, or a file in the save folder)", arg);
        return 0;
    }
    fseek(f, 0, SEEK_END);
    len = ftell(f);
    fseek(f, 0, SEEK_SET);
    sc->text = (char *)malloc((size_t)len + 1);
    if (!sc->text || fread(sc->text, 1, (size_t)len, f) != (size_t)len) {
        fclose(f);
        free(sc->text);
        memset(sc, 0, sizeof(*sc));
        complain("exec: %s could not be read", arg);
        return 0;
    }
    fclose(f);
    sc->text[len] = '\0';
    for (p = sc->text; *p && sc->n < SCRIPT_LINES;) {
        char *nl = strchr(p, '\n'), *e;
        if (nl)
            *nl = '\0';
        lineno++;
        e = p + strlen(p);
        while (e > p && (e[-1] == '\r' || isspace((unsigned char)e[-1])))
            *--e = '\0';
        while (*p && isspace((unsigned char)*p))
            p++;
        if (*p && *p != '#' && *p != ';') {
            sc->line[sc->n] = p;
            sc->lineno[sc->n++] = lineno;
        }
        if (!nl)
            break;
        p = nl + 1;
    }
    if (!s_nscripts)
        s_script_t0 = GetTickCount64();
    s_nscripts++;
    reply("exec: %s (%d lines)", sc->name, sc->n);
    return 1;
}

static void cmd_exec(int argc, char **argv)
{
    if (argc < 2) {
        if (!s_nscripts) {
            reply("No script running (exec <file> starts one)");
            return;
        }
        for (int i = 0; i < s_nscripts; i++)
            reply("Running %s, line %d of %d", s_scripts[i].name,
                  s_scripts[i].at ? s_scripts[i].lineno[s_scripts[i].at - 1] : 0,
                  s_scripts[i].n);
        return;
    }
    if (!strcmp(argv[1], "stop")) {
        if (!s_nscripts) {
            reply("No script running");
            return;
        }
        script_stop_all();
        reply("Scripts stopped");
        return;
    }
    if (s_hold_for == &s_script_hold) {
        script_push(line_rest());           /* a script's exec: that file, then on */
        return;
    }
    if (s_nscripts) {
        complain("A script is running (exec stop ends it)");
        return;
    }
    if (script_push(line_rest()) && s_hold_for) {
        memset(s_hold_for, 0, sizeof(*s_hold_for));
        s_hold_for->kind = HOLD_SCRIPT;     /* the pipe answers when it ends */
    }
}

static int s_shots_told;        /* shots whose outcome was printed, by number */

/* 1 once what h waits for is over (its outcome printed), 0 while it lasts. */
static int hold_done(Hold *h)
{
    const ULONGLONG now = GetTickCount64();

    switch (h->kind) {
    case HOLD_WAIT:
        if (now < h->until)
            return 0;
        break;
    case HOLD_LOAD: {
        const int loading = conker_LevelLoading();
        if (!h->started) {
            if (loading || conker_Level() != h->level0) {
                h->started = 1;
            } else if (now - h->start >= 10000) {
                reply("waitload: no load started in 10 s");
                break;
            } else {
                return 0;
            }
        }
        if (loading) {
            h->quiet_since = 0;
        } else if (!h->quiet_since) {
            h->quiet_since = now;
        } else if (now - h->quiet_since >= 1000) {
            reply("waitload: %s loaded after %.1f s", level_name(conker_Level()),
                  (now - h->start) / 1000.0);
            break;
        }
        if (now >= h->until) {
            complain("waitload: still loading after %.0f s", (now - h->start) / 1000.0);
            break;
        }
        return 0;
    }
    case HOLD_SCENE: {
        /* Over once no scene plays or waits, and no load runs, for 0.5 s: the
         * gap between two parts is shorter. */
        const int busy = conker_SceneBusy() || (h->started && conker_LevelLoading());
        if (!h->started) {
            if (busy) {
                h->started = 1;
            } else if (now - h->start >= 10000 || now >= h->until) {
                reply("waitscene: no cutscene started in %.0f s", (now - h->start) / 1000.0);
                break;
            } else {
                return 0;
            }
        }
        if (busy) {
            h->quiet_since = 0;
        } else if (!h->quiet_since) {
            h->quiet_since = now;
        } else if (now - h->quiet_since >= 500) {
            reply("waitscene: the cutscene ended after %.1f s",
                  (h->quiet_since - h->start) / 1000.0);
            break;
        }
        if (now >= h->until) {
            complain("waitscene: still in a cutscene after %.0f s", (now - h->start) / 1000.0);
            break;
        }
        return 0;
    }
    case HOLD_SHOT:
        if (s_shots_told >= h->seq)
            break;
        if (now >= h->until) {
            complain("shot: no picture came in 10 s");
            break;
        }
        return 0;
    case HOLD_SCRIPT:
        if (s_nscripts)
            return 0;
        break;
    default:
        break;
    }
    h->kind = HOLD_NONE;
    return 1;
}

static void shots_frame(void)
{
    char msg[MAX_TEXT];
    int r;

    while ((r = overlay_dev_shot_result(s_shots_told + 1, msg, sizeof(msg))) != 0) {
        s_shots_told++;
        if (r > 0)
            reply("%s", msg);
        else
            complain("%s", msg);
    }
}

static void script_frame(void)
{
    Script *sc;
    int errors = s_errors;

    if (!s_nscripts)
        return;
    sc = &s_scripts[s_nscripts - 1];
    if (s_script_hold.kind) {
        if (!hold_done(&s_script_hold))
            return;
    } else if (sc->at < sc->n) {
        s_hold_for = &s_script_hold;
        run_line(sc->line[sc->at++], 0);
        s_hold_for = NULL;
    }
    if (s_errors != errors && s_nscripts) {
        sc = &s_scripts[s_nscripts - 1];
        complain("exec: stopped at %s line %d", sc->name,
                 sc->at ? sc->lineno[sc->at - 1] : 0);
        script_stop_all();
        return;
    }
    /* Finished files go; the last one says how long it all took. */
    while (s_nscripts && !s_script_hold.kind
           && s_scripts[s_nscripts - 1].at >= s_scripts[s_nscripts - 1].n) {
        char name[MAX_PATH];
        snprintf(name, sizeof(name), "%s", s_scripts[s_nscripts - 1].name);
        script_pop();
        if (!s_nscripts)
            reply("exec: %s done after %.1f s", name,
                  (GetTickCount64() - s_script_t0) / 1000.0);
    }
}

static int s_pipe_busy;

static void pipe_finish(void)
{
    cmd_pipe_done(s_cap ? s_cap : "", s_cap_errors);
    s_capturing = 0;
    s_cap_n = 0;
    if (s_cap)
        s_cap[0] = '\0';
    s_pipe_busy = 0;
}

static void pipe_frame(void)
{
    char line[1024];

    if (s_pipe_busy) {
        if (hold_done(&s_pipe_hold))
            pipe_finish();
        return;
    }
    if (!cmd_pipe_take(line, sizeof(line)))
        return;
    s_pipe_busy = 1;
    s_capturing = 1;
    s_cap_errors = 0;
    s_cap_n = 0;
    if (s_cap)
        s_cap[0] = '\0';
    memset(&s_pipe_hold, 0, sizeof(s_pipe_hold));
    s_hold_for = &s_pipe_hold;
    s_skip_echo = 1;            /* the client knows what it sent */
    run_line(line, 0);
    s_skip_echo = 0;
    s_hold_for = NULL;
    if (!s_pipe_hold.kind)
        pipe_finish();
}

void console_frame(void)
{
    static int started;

    if (!started) {
        started = 1;
        cmd_pipe_start();
    }
    shots_frame();
    keys_frame();
    id_tool_console_frame();    /* to-do 173: its answer */
    script_frame();
    pipe_frame();
    if (conker_LevelLoading())      /* a load the console didn't start (a door, a death) */
        watch_load_guard("a level is loading");
}

/* ---- logs switched live (to-do 171) ---------------------------------------- */

static void cmd_log(int argc, char **argv)
{
    int id, level;
    char *end;

    if (argc < 2 || !_stricmp(argv[1], "list")) {
        for (int i = 0; i < DLOG_COUNT; i++)
            reply("%-9s %-4s %s", dev_log_name(i),
                  dev_log(i) == 0 ? "off" : dev_log(i) == 1 ? "on" : dev_log(i) == 2 ? "2" : "3+",
                  dev_log_what(i));
        reply("log <name> on|off|2: the lines go to the log (con_out detailed shows them)");
        return;
    }
    id = dev_log_find(argv[1]);
    if (id < 0) {
        complain("No log called %s (log list)", argv[1]);
        return;
    }
    if (argc < 3) {
        reply("%s is %s (%s)", dev_log_name(id), dev_log(id) ? "on" : "off", dev_log_env(id));
        return;
    }
    level = !_stricmp(argv[2], "on") ? 1 : !_stricmp(argv[2], "off") ? 0
          : (int)strtol(argv[2], &end, 10);
    if ((_stricmp(argv[2], "on") && _stricmp(argv[2], "off") && *end)
        || level < 0 || level > dev_log_max(id)) {
        complain("log %s on|off%s", dev_log_name(id), dev_log_max(id) > 1 ? "|2" : "");
        return;
    }
    dev_log_set(id, level);
    fprintf(stderr, "[LOGSWITCH] %s = %d\n", dev_log_env(id), level);
    reply("%s %s", dev_log_name(id), level == 0 ? "off" : level == 1 ? "on" : "on, level 2");
}

/* ---- story flags by name (to-do 170) --------------------------------------- */

/* The flag's name holds the text (any case). */
static int flag_holds(int i, const char *text)
{
    const char *name = conker_FlagName(i);
    char a[96], b[96];

    if (!name)
        return 0;
    snprintf(a, sizeof a, "%s", name);
    snprintf(b, sizeof b, "%s", text);
    _strlwr_s(a, sizeof a);
    _strlwr_s(b, sizeof b);
    return strstr(a, b) != NULL;
}

/* A task by number or name: the exact name (any case), else the one name
 * holding the text. -1 = none or several, said. */
static int flag_find(const char *text)
{
    char *end;
    long n = strtol(text, &end, 10);
    int found = -1, count = 0;

    if (!*end && n >= 0 && n < conker_FlagCount())
        return (int)n;
    for (int i = 0; i < conker_FlagCount(); i++) {
        const char *name = conker_FlagName(i);
        if (name && !_stricmp(name, text))
            return i;
    }
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < conker_FlagCount(); i++) {
            if (!flag_holds(i, text))
                continue;
            if (!pass) {
                count++;
                found = i;
            } else if (count++ < 8) {
                reply("  %d %s", i, conker_FlagName(i));
            }
        }
        if (!pass && count < 2)
            break;
        if (!pass)
            count = 0;
    }
    if (count == 1)
        return found;
    if (!count)
        complain("No story flag called %s (flag list)", text);
    else
        complain("%d flags hold \"%s\"%s: say which", count, text, count > 8 ? " (8 shown)" : "");
    return -1;
}

static void flag_line(int i)
{
    int state = 0, on = conker_Flag(i, &state);
    /* The state byte is the game's own bookkeeping, not saved: 1 = the task
     * runs in this level, 3 = done this session. */
    reply("%3d %-34s %s%s", i, conker_FlagName(i) ? conker_FlagName(i) : "?",
          on ? "on" : "off", state == 1 ? " (running here)" : "");
}

static void cmd_flag(int argc, char **argv)
{
    int id, shown = 0;

    if (argc < 2) {
        complain("flag list [text|on|off] | flag <name|number> [on|off]");
        return;
    }
    if (conker_Flag(0, NULL) < 0) {
        complain("No story is being played");
        return;
    }
    if (!_stricmp(argv[1], "list")) {
        for (int i = 0; i < conker_FlagCount(); i++) {
            if (argc >= 3 && !_stricmp(argv[2], "on")) {
                if (conker_Flag(i, NULL) != 1)
                    continue;
            } else if (argc >= 3 && !_stricmp(argv[2], "off")) {
                if (conker_Flag(i, NULL) != 0)
                    continue;
            } else if (argc >= 3 && !flag_holds(i, argv[2])) {
                continue;
            }
            flag_line(i);
            shown++;
        }
        reply("%d flag%s", shown, shown == 1 ? "" : "s");
        return;
    }
    id = flag_find(argv[1]);
    if (id < 0)
        return;
    if (argc < 3) {
        flag_line(id);
        return;
    }
    if (_stricmp(argv[2], "on") && _stricmp(argv[2], "off")) {
        complain("flag <name|number> on|off");
        return;
    }
    if (!conker_FlagSet(id, !_stricmp(argv[2], "on"))) {
        complain("No story is being played");
        return;
    }
    reply("%d %s %s: the level sees it from its next load (warp, a death's reload)", id,
          conker_FlagName(id) ? conker_FlagName(id) : "?", argv[2]);
}

/* ---- memory: peek / poke / watch (to-do 172) ------------------------------- */

int xbox_WatchSet(const char *spec);
void xbox_WatchStop(void);
uint32_t xbox_WatchAddress(void);

/* A guest address: 0x0084B290, or a chain as RECOMP_WATCH takes it,
 * [[0x008470DC]+0x3E0]+0x568 (each [ ] reads the dword there). 0 = not one,
 * with the reason said. */
static int parse_addr(const char *text, uint32_t *out)
{
    const char *p = text;
    int depth = 0;
    uint32_t a = 0;
    char *end;

    while (*p == '[') {
        if (depth == 8) {
            complain("%s: more than 8 [ ]", text);
            return 0;
        }
        depth++;
        p++;
    }
    a = strtoul(p, &end, 16);
    if (end == p) {
        complain("%s is no address (hex, 0x0084B290 or [0x008470DC]+0x3E0)", text);
        return 0;
    }
    p = end;
    for (;;) {
        if (*p == '+' || *p == '-') {
            const int minus = *p == '-';
            uint32_t off = strtoul(p + 1, &end, 16);
            if (end == p + 1) {
                complain("%s: an offset wants hex", text);
                return 0;
            }
            a = minus ? a - off : a + off;
            p = end;
        } else if (*p == ']') {
            uint32_t v;
            if (!depth) {
                complain("%s: a ] without its [", text);
                return 0;
            }
            if (!conker_Peek(a, &v, 4)) {
                complain("%s: 0x%08X can't be read", text, a);
                return 0;
            }
            if (!v) {
                complain("%s: the pointer at 0x%08X is 0", text, a);
                return 0;
            }
            a = v;
            depth--;
            p++;
        } else {
            break;
        }
    }
    if (*p || depth) {
        complain("%s is no address (hex, 0x0084B290 or [0x008470DC]+0x3E0)", text);
        return 0;
    }
    *out = a;
    return 1;
}

static int type_size(const char *t)
{
    return !_stricmp(t, "u8") || !_stricmp(t, "s8") ? 1
         : !_stricmp(t, "u16") || !_stricmp(t, "s16") ? 2
         : !_stricmp(t, "u32") || !_stricmp(t, "s32") || !_stricmp(t, "f32") ? 4 : 0;
}

static void value_text(const char *t, const uint8_t *b, char *out, size_t size)
{
    uint32_t u = 0;
    float f;

    memcpy(&u, b, (size_t)type_size(t));
    if (!_stricmp(t, "f32")) {
        memcpy(&f, b, 4);
        snprintf(out, size, "%g", f);
    } else if (t[0] == 's' || t[0] == 'S') {
        const int v = type_size(t) == 1 ? (int8_t)u : type_size(t) == 2 ? (int16_t)u : (int32_t)u;
        snprintf(out, size, "%d", v);
    } else {
        snprintf(out, size, "0x%0*X (%u)", type_size(t) * 2, u, u);
    }
}

static void cmd_peek(int argc, char **argv)
{
    uint32_t a;
    uint8_t b[256];

    if (argc < 2) {
        complain("peek <address> [bytes | u8|u16|u32|s8|s16|s32|f32 [count]]");
        return;
    }
    if (!parse_addr(argv[1], &a))
        return;
    if (argc >= 3 && type_size(argv[2])) {
        const int sz = type_size(argv[2]);
        long count = argc >= 4 ? strtol(argv[3], NULL, 0) : 1;
        if (count < 1 || count > 64) {
            complain("peek: a count of 1-64");
            return;
        }
        if (!conker_Peek(a, b, (unsigned)(sz * count))) {
            complain("0x%08X can't be read", a);
            return;
        }
        for (long i = 0; i < count; i++) {
            char v[48];
            value_text(argv[2], b + i * sz, v, sizeof v);
            reply("0x%08X %s %s", a + (uint32_t)(i * sz), argv[2], v);
        }
        return;
    }
    if (argc >= 3) {
        char *end;
        long n = strtol(argv[2], &end, 0);
        if (*end || n < 1 || n > 256) {
            complain("peek: bytes 1-256, or a type (u8 u16 u32 s8 s16 s32 f32)");
            return;
        }
        if (!conker_Peek(a, b, (unsigned)n)) {
            complain("0x%08X can't be read", a);
            return;
        }
        for (long i = 0; i < n; i += 16) {
            char line[16 * 3 + 1];
            size_t k = 0;
            for (long j = i; j < n && j < i + 16; j++)
                k += (size_t)snprintf(line + k, sizeof line - k, " %02X", b[j]);
            reply("0x%08X%s", a + (uint32_t)i, line);
        }
        return;
    }
    if (!conker_Peek(a, b, 4)) {
        complain("0x%08X can't be read", a);
        return;
    }
    {
        uint32_t u;
        float f;
        memcpy(&u, b, 4);
        memcpy(&f, b, 4);
        reply("0x%08X: 0x%08X (%u, f32 %g) bytes %02X %02X %02X %02X", a, u, u, f,
              b[0], b[1], b[2], b[3]);
    }
}

static void cmd_poke(int argc, char **argv)
{
    uint32_t a;
    const char *t;
    uint8_t was[4], now[4];
    char *end;
    char before[48], after[48];

    if (argc < 3) {
        complain("poke <address> <value> [u8|u16|u32|s8|s16|s32|f32] (a value with . is f32)");
        return;
    }
    if (!parse_addr(argv[1], &a))
        return;
    t = argc >= 4 ? argv[3] : strchr(argv[2], '.') ? "f32" : "u32";
    if (!type_size(t)) {
        complain("poke: the type is u8, u16, u32, s8, s16, s32 or f32");
        return;
    }
    if (!_stricmp(t, "f32")) {
        float f = strtof(argv[2], &end);
        memcpy(now, &f, 4);
    } else {
        long long v = strtoll(argv[2], &end, 0);
        uint32_t u = (uint32_t)v;
        memcpy(now, &u, 4);
    }
    if (*end) {
        complain("poke: %s is no number", argv[2]);
        return;
    }
    if (!conker_Peek(a, was, (unsigned)type_size(t))
        || !conker_Poke(a, now, (unsigned)type_size(t))) {
        complain("0x%08X can't be written", a);
        return;
    }
    value_text(t, was, before, sizeof before);
    value_text(t, now, after, sizeof after);
    reply("0x%08X %s: %s -> %s", a, t, before, after);
}

/* A watch write-protects the dword's 4 KB page. A level load that reads a
 * package into that page then fails (st 0xC0000001) and the game halts
 * (r5-big-cheats-checks.md "Gotcha"). Packages are read into the heap, never
 * into the XBE's own image, so a watch past the image's end is stopped before
 * any load: by warp / cutscene / kill as they ask for one, and once a frame
 * for any other (console_frame). A watch on the image's globals stays on. */
#define WATCH_IMAGE_END 0x00891D10u

static void watch_load_guard(const char *why)
{
    uint32_t a = xbox_WatchAddress();

    if (!a || a < WATCH_IMAGE_END)
        return;
    xbox_WatchStop();
    reply("Watch on 0x%08X off: %s (a watched heap page breaks the level's file reads)", a, why);
}

static void cmd_watch(int argc, char **argv)
{
    uint32_t a;
    int r;

    if (argc < 2) {
        a = xbox_WatchAddress();
        if (a)
            reply("Watching 0x%08X ([WATCH] lines in the log: con_out detailed shows them)", a);
        else
            reply("Nothing watched (watch <address>)");
        return;
    }
    if (!_stricmp(argv[1], "off")) {
        xbox_WatchStop();
        reply("Watch off");
        return;
    }
    /* A chain is followed now: the dword it leads to is the one watched. */
    if (!parse_addr(argv[1], &a))
        return;
    {
        char spec[16];
        snprintf(spec, sizeof spec, "0x%08X", a);
        r = xbox_WatchSet(spec);
    }
    if (r == 1)
        reply("Watching 0x%08X: each change is a [WATCH] line with the writer (con_out "
              "detailed shows them); a page fault per write to its page, so slower", a);
    else if (r == 2)
        reply("0x%08X isn't mapped yet: watched once it is", a);
    else
        complain("0x%08X can't be watched", a);
}

/* The 1.0.0 menus' game-style page kit (game_page.h; to-dos 320-322). */
static void cmd_gamepage(int argc, char **argv)
{
    if (argc >= 2 && strcmp(argv[1], "demo") == 0) {
        if (game_page_demo())
            reply("The kit's demo page: B / Esc closes it");
        else
            complain("another menu is up");
    } else if (argc >= 2 && strcmp(argv[1], "close") == 0) {
        game_page_close();
        reply("closed");
    } else
        complain("usage: gamepage demo | close");
}

/* To-do 355: the cheat menu's page (tests: as F8 opens it). Its Enter Cheat keyboard is
 * A-Z (the user's pick, 2026-12-05; `cheatmenu keys` switched to QWERTY until then). */
/* prompts [xbox | playstation | switch | generic | off | auto]: the button pictures' set (to-do 292). */
static void cmd_prompts(int argc, char **argv)
{
    if (argc >= 2 && !prompt_set_force(argv[1])) {
        complain("prompts wants xbox, playstation, switch, generic, keyboard, off or auto");
        return;
    }
    reply("Button prompts: %s", prompt_set_state());
}

/* pad3d [<name> | auto | off]: the context pads' letter, the 3D pads and the picture-only ones (to-do 464). */
static void cmd_pad3d(int argc, char **argv)
{
    if (argc >= 3 && !strcmp(argv[1], "key")) {        /* the context action's keys, as F3 sets them */
        ControlKeys k;
        if (controls_parse_keys(argv[2], &k)) {
            complain("pad3d key wants keys as settings.ini writes them (e, shift, mouse4, shift+e)");
            return;
        }
        settings_set(strcmp(settings_get("story_scheme"), "modern") ? "story_weapon" : "story_context", argv[2]);
        controls_apply();
    } else if (argc >= 2 && !context_pad_force(argv[1])) {
        complain("pad3d wants one of the 59 names (E, 7, SHIFT, M4, TRIANGLE, RB, ZL, BULB ...), off or auto");
        return;
    }
    reply("Context pads: %s; %s", context_pad_forced(), pad3d_state());
}

/* First-person view (first_person.h; to-do 244), for this run. */
static void cmd_firstperson(int argc, char **argv)
{
    char line[160];

    if (argc >= 3 && !_stricmp(argv[1], "bob") && (!_stricmp(argv[2], "on") || !_stricmp(argv[2], "off"))) {
        first_person_bob_set(!_stricmp(argv[2], "on"));
        reply("Head bob in first person: %s", argv[2]);
        return;
    }
    if (argc >= 2 && _stricmp(argv[1], "on") && _stricmp(argv[1], "off")) {
        complain("firstperson wants on, off or bob on|off (no value: says how it stands)");
        return;
    }
    if (argc >= 2) {
        first_person_set(!_stricmp(argv[1], "on"));
        reply("First-person view: %s", first_person_wanted() ? "on" : "off");
        return;
    }
    first_person_state(line, sizeof line);
    reply("First-person view: %s", line);
}

static void cmd_cheatmenu(int argc, char **argv)
{
    if (argc >= 2 && !_stricmp(argv[1], "close")) {
        cheat_menu_close();
        reply("Cheat menu closed");
    } else if (argc >= 2) {
        complain("usage: cheatmenu [close]");
    } else if (cheat_menu_up()) {
        reply("The cheat menu is up");
    } else if (!cheat_menu_open("the console"))
        complain("Not opened: the cheats are locked or a menu is up");
    else
        reply("Cheat menu opened");
}

/* To-do 354: the Back + Start list's page (tests: as the chord opens it). */
int overlay_pad_list_open(void);        /* overlay.cpp */
static void cmd_padmenu(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    if (overlay_pad_list_open())
        reply("The Back + Start list is up");
    else
        complain("Not opened: a menu is up");
}

/* The first-time setup (first_setup.h; to-do 320). */
static void cmd_setup(int argc, char **argv)
{
    if (argc < 2) {
        if (first_setup_open_now())
            reply("The first-time setup's page (no restart; Skip Intro, Skip Walk In, Pub "
                  "Crawl and Uncensored Audio from the next start, as in F2)");
        else
            complain("the setup is up already, or another menu is");
    } else if (!_stricmp(argv[1], "again")) {
        if (first_setup_again())
            reply("first_setup = again: the setup runs at the next start (with --debug)");
        else
            complain("settings.ini could not be written (see the log)");
    } else if (!_stricmp(argv[1], "apply") && argc >= 3
               && (!_stricmp(argv[2], "updated") || !_stricmp(argv[2], "original"))) {
        const int p = !_stricmp(argv[2], "updated") ? FIRST_SETUP_UPDATED : FIRST_SETUP_ORIGINAL;
        if (first_setup_apply(p))
            reply("Preset %s set%s", argv[2], first_setup_holding()
                  ? " (the boot is held: for this start too)" : "");
        else
            complain("not every key was saved (see the log)");
    } else if (!_stricmp(argv[1], "state")) {
        reply("%s", first_setup_state());
    } else
        complain("usage: setup [again | apply updated|original | state]");
}

/* Any number of story saves and Menu Layout Updated (menu_layout.h; to-do 322). */
static void cmd_saves(int argc, char **argv)
{
    char line[64] = "", msg[512];
    for (int i = 1; i < argc; i++) {
        strcat_s(line, sizeof line, argv[i]);
        strcat_s(line, sizeof line, " ");
    }
    if (menu_layout_command(line, msg, sizeof msg))
        complain("%s", msg);
    else
        reply("%s", msg);
}

/* The spawn menu's command (spawn_menu.h; to-do 61). Everything is only asked for here and done at the game's next frame:
 * the [SPAWN] line in the log and `spawn` alone say how it went. */
static void cmd_spawn(int argc, char **argv)
{
    char name[80] = "", line[MAX_TEXT];
    const int try_it = argc >= 2 && !_stricmp(argv[1], "try");
    const int place = argc >= 2 && !_stricmp(argv[1], "place");
    int words = argc, i;
    float at[3];
    const float *where = NULL;

    if (argc < 2) {
        spawn_state(line, sizeof line);
        reply("Spawn: %s", line);
        return;
    }
    if (!_stricmp(argv[1], "list")) {
        for (i = 0; spawn_name(i); i++)
            reply("  %-20s %s%s", spawn_name(i), spawn_here(i) ? "here" : "not in this level",
                  spawn_listed(i) ? "" : " (not watched yet: not on the page)");
        return;
    }
    if (!_stricmp(argv[1], "clear")) {
        spawn_ask_clear();
        reply("Spawn: %d to take away", spawn_used());
        return;
    }
    if (!_stricmp(argv[1], "max")) {
        const int n = argc >= 3 ? atoi(argv[2]) : 0;
        if (argc >= 3 && (n < 1 || n > SPAWN_MOST)) {
            complain("spawn max wants 1 to %d", SPAWN_MOST);
            return;
        }
        if (argc >= 3)
            spawn_set_max(n);
        reply("Spawn: %d at once from the next load (%d now)", spawn_max(), spawn_room());
        return;
    }
    if (!_stricmp(argv[1], "menu")) {
        if (cheat_menu_open_spawn("the console"))
            reply("The spawn page opened");
        else
            complain("Not opened: a menu is up");
        return;
    }
    if (spawn_why_not()) {
        complain("%s", spawn_why_not());
        return;
    }
    /* A place at the end: three numbers after the name (or after "place"). */
    if (argc >= 5 && parse_float(argv[argc - 3], &at[0]) && parse_float(argv[argc - 2], &at[1])
        && parse_float(argv[argc - 1], &at[2])) {
        where = at;
        words = argc - 3;
    }
    if (place && words == 2) {
        spawn_ask_place(where);
        reply("Spawn: the last one goes %s", where ? "there" : "where Conker stands");
        return;
    }
    for (i = try_it ? 2 : 1; i < words; i++) {
        strncat_s(name, sizeof name, name[0] ? " " : "", _TRUNCATE);
        strncat_s(name, sizeof name, argv[i], _TRUNCATE);
    }
    i = !name[0] || place ? -1 : try_it ? spawn_find_type(name) : spawn_find(name);
    if (i < 0) {
        complain("spawn wants list, <name> [x y z], try <the game's type name or number> [x y z], place [x y z], clear, "
                 "max <1-%d> or menu", SPAWN_MOST);
        return;
    }
    if (!(try_it ? spawn_ask_type(i, where) : spawn_ask(i, where)))
        complain("Too many asked for at once");
    else
        reply("Spawn: %s asked for (%d of %d out)", name, spawn_used(), spawn_room());
}

/* The boss rush (boss_rush.h; to-do 243). */
static void cmd_bossrush(int argc, char **argv)
{
    char line[64] = "", msg[512];
    for (int i = 1; i < argc; i++) {
        strcat_s(line, sizeof line, argv[i]);
        strcat_s(line, sizeof line, " ");
    }
    if (boss_rush_command(line, msg, sizeof msg))
        complain("%s", msg);
    else
        reply("%s", msg);
}

/* outfit [default|hunter|soldier|theone|off] (to-do 59, docs/outfits.md):
 * Conker drawn in that outfit; off = the game's own. No word: what is drawn.
 * Step 3: unlock / lock <outfit>|all (the Outfits menu's unlocks, outfits.txt),
 * menu (opens it). */
/* weapon [<word> [draw]]: the Weapon Selector's pick (to-do 192). */
static void cmd_weapon(int argc, char **argv)
{
    char line[700];
    int w;

    if (argc < 2) {
        weapon_select_state(line, sizeof line);
        reply("%s", line);
        return;
    }
    if (!_stricmp(argv[1], "model")) {
        /* weapon model <w> [r <size> | mid <x> <y> <z> | rot <x> <y> <z>]: a slot's
         * spinning model (stage 4) tuned live. */
        float v[3] = { 0.0f, 0.0f, 0.0f };
        if (argc >= 3 && (!_stricmp(argv[2], "spin") || !_stricmp(argv[2], "tilt") || !_stricmp(argv[2], "solo")
                          || !_stricmp(argv[2], "dump"))) {
            char low[8];
            snprintf(low, sizeof low, "%s", argv[2]);
            for (char *q = low; *q; q++)
                *q = (char)tolower((unsigned char)*q);
            weapon_models_debug(low, argc >= 4 ? argv[3] : NULL, line, sizeof line);
            reply("%s", line);
            return;
        }
        const int k = argc >= 4 ? (!_stricmp(argv[3], "r") ? 1 : 3) : 0;
        w = argc >= 3 ? weapon_select_parse(argv[2]) : -2;
        if (w < 0 || (argc >= 4 && (_stricmp(argv[3], "r") && _stricmp(argv[3], "mid")
                                    && _stricmp(argv[3], "rot"))) || (k && argc < 4 + k)) {
            complain("weapon model <weapon> [r <size> | mid <x> <y> <z> | rot <x> <y> <z>]");
            return;
        }
        for (int i = 0; i < k; i++)
            v[i] = (float)atof(argv[4 + i]);
        weapon_models_tune(w, argc >= 4 ? argv[3] : NULL, v, line, sizeof line);
        reply("%s", line);
        return;
    }
    w = weapon_select_parse(argv[1]);
    if (w == -2) {
        complain("weapon wants pan, bat, slingshot, flaming, knives, toilet, shotgun, smg, crossbow, bazooka, pee, open or game");
        return;
    }
    if (!(cheats_active() & CHEAT_BIT(CHEAT_WEAPON)))
        reply("(the Weapon Selector cheat is off: 'weaponwheel on' first, or the pick waits for it)");
    weapon_select_pick(w, argc >= 3 && !_stricmp(argv[2], "draw"));
    if (w == WSEL_GAME)
        reply("Weapon: each level's own (from the next time nothing is out)");
    else if (w == WSEL_OPEN)
        reply("Weapon: open hand (none: a weapon out is put away, B does only a context pad's own)");
    else
        reply("Weapon: %s%s", weapon_select_word(w),
              argc >= 3 && !_stricmp(argv[2], "draw") ? ", out at the next safe frame"
              : " (B takes it out; 'weapon' says the kits)");
}

static void cmd_outfit(int argc, char **argv)
{
    char line[300];
    int o;

    if (argc < 2) {
        outfit_state(line, sizeof line);
        reply("%s", line);
        outfit_acc_state(line, sizeof line);
        reply("%s", line);
        return;
    }
    if (!_stricmp(argv[1], "unlock") || !_stricmp(argv[1], "lock")) {
        const int all = argc >= 3 && !_stricmp(argv[2], "all");
        const int acc = argc >= 3 && !all ? outfit_acc_parse(argv[2]) : -1;
        o = argc >= 3 && !all ? outfit_parse(argv[2]) : OUTFIT_GAME;
        if (argc < 3 || (!all && o <= OUTFIT_DEFAULT && acc < 0)) {
            complain("outfit %s wants hunter, soldier, theone, suit, an accessory (gasmask, minershelmet, "
                     "wolfhat, armyhelmet, cigar, sunglasses, crown) or all", argv[1]);
            return;
        }
        if (!_stricmp(argv[1], "lock")) {
            if (all || o > OUTFIT_DEFAULT)
                outfit_lock(o);
            if (all || acc >= 0)
                outfit_acc_lock(acc);
            reply("Locked: %s (the Outfits menu hides it until it is worn again; a save past it "
                  "unlocks it when the menu opens)", all ? "all" : acc >= 0 ? outfit_acc_word(acc) : outfit_name(o));
            return;
        }
        for (int k = OUTFIT_DEFAULT + 1; k <= OUTFIT_SUIT; k++)
            if (k != OUTFIT_CUSTOM && (all || k == o))
                outfit_unlock(k, "the console");
        for (int a = 0; a < ACC_COUNT; a++)
            if (all || a == acc)
                outfit_acc_unlock(a, "the console");
        reply("Unlocked: %s", all ? "all" : acc >= 0 ? outfit_acc_word(acc) : outfit_name(o));
        return;
    }
    /* outfit glasses <x> <y> <z> [size [rx ry rz [px py pz]]]: another place for the sunglasses (along
     * his head bone's axes; the size and turns about the point p; this run). */
    if (!_stricmp(argv[1], "glasses")) {
        float v[10] = { 0, 0, 0, 1, 0, 0, 0, 0, 0, 0 };
        if (argc < 5) {
            complain("outfit glasses wants <x> <y> <z> [size [rx ry rz [px py pz]]] (his head bone's axes)");
            return;
        }
        for (int i = 0; i < 10 && 2 + i < argc; i++)
            v[i] = (float)atof(argv[2 + i]);
        outfit_acc_glasses_try(v);
        reply("Sunglasses: move %g %g %g, size %g, turn %g %g %g about %g %g %g (this run)", v[0], v[1], v[2], v[3],
              v[4], v[5], v[6], v[7], v[8], v[9]);
        return;
    }
    /* Step 4: outfit hat <hat>|none, outfit acc <accessory> on|off (saved, as the menu's). */
    if (!_stricmp(argv[1], "hat")) {
        const int a = argc >= 3 && _stricmp(argv[2], "none") ? outfit_acc_parse(argv[2]) : -1;
        if (argc < 3 || (a < 0 && _stricmp(argv[2], "none")) || (a >= 0 && !outfit_acc_is_hat(a))) {
            complain("outfit hat wants minershelmet, wolfhat, armyhelmet, crown or none");
            return;
        }
        outfit_acc_set_hat(a);
        reply("Hat: %s (saved; %s)", a >= 0 ? outfit_acc_word(a) : "none",
              a >= 0 && !outfit_acc_unlocked(a) ? "locked: not worn until unlocked" : "from the next frame");
        return;
    }
    if (!_stricmp(argv[1], "acc")) {
        const int a = argc >= 3 ? outfit_acc_parse(argv[2]) : -1;
        if (argc < 3) {
            outfit_acc_state(line, sizeof line);
            reply("%s", line);
            return;
        }
        if (a == ACC_SUNGLASSES && argc >= 4 && (!strcmp(argv[3], "1") || !strcmp(argv[3], "2"))) {
            outfit_acc_set_glasses(argv[3][0] - '0');   /* decision 29: 1 The One's head, 2 ours */
            outfit_acc_state(line, sizeof line);
            reply("Sunglasses %s (saved). %s", argv[3], line);
            return;
        }
        if (a < 0 || argc < 4 || (_stricmp(argv[3], "on") && _stricmp(argv[3], "off"))) {
            complain("outfit acc wants <gasmask|cigar|a hat> on|off, or sunglasses off|1|2");
            return;
        }
        outfit_acc_set(a, !_stricmp(argv[3], "on"));
        outfit_acc_state(line, sizeof line);
        reply("%s %s (saved). %s", outfit_acc_word(a), argv[3], line);
        return;
    }
    if (!_stricmp(argv[1], "menu")) {
        if (outfit_menu_open("the console"))
            reply("The Outfits menu is up");
        else
            complain("Not now (a menu is up, or a multiplayer match)");
        return;
    }
    /* Step 5 (mix and match): outfit head|body|legs <outfit|story>, outfit mix <head> <body>
     * <legs> (this run, not saved); outfit hide <word>... | none (parts whose name holds a
     * word left out of his draw: research), outfit parts (the drawn models' parts). */
    if (outfit_part_parse(argv[1]) >= 0) {
        const int p = outfit_part_parse(argv[1]);
        o = argc >= 3 ? outfit_parse(argv[2]) : -2;
        if (o < OUTFIT_GAME || o == OUTFIT_SUIT) {
            complain("outfit %s wants default, hunter, soldier, theone or story", argv[1]);
            return;
        }
        outfit_set_part(p, o);
        reply("%s: %s (this run; the outfit now %s)", outfit_part_word(p), outfit_name(o), outfit_name(outfit_get()));
        return;
    }
    if (!_stricmp(argv[1], "mix")) {
        int v[OUTFIT_PART_COUNT];
        for (int p = 0; p < OUTFIT_PART_COUNT; p++)
            if (argc < 3 + p || (v[p] = outfit_parse(argv[2 + p])) < OUTFIT_GAME || v[p] == OUTFIT_SUIT) {
                complain("outfit mix wants <head> <body> <legs>, each default, hunter, soldier, theone or story");
                return;
            }
        for (int p = 0; p < OUTFIT_PART_COUNT; p++)
            outfit_set_part(p, v[p]);
        reply("Mix: head %s, body %s, legs %s (this run)", outfit_name(v[0]), outfit_name(v[1]), outfit_name(v[2]));
        return;
    }
    if (!_stricmp(argv[1], "hide")) {
        const int none = argc < 3 || !_stricmp(argv[2], "none");
        outfit_hide_parts((const char *const *)argv + 2, none ? 0 : argc - 2);
        if (none)
            reply("No parts hidden");
        else
            reply("Parts hidden whose name holds: %s%s (this run)", argv[2], argc > 3 ? " ..." : "");
        return;
    }
    if (!_stricmp(argv[1], "turn")) {   /* tests: the Outfits page's view round him, exactly */
        const float deg = argc >= 3 ? (float)atof(argv[2]) : 0.0f;
        if (argc < 3)
            complain("outfit turn wants <degrees> (the Outfits page's view round him)");
        else if (!outfit_cam_turn(deg))
            complain("The Outfits page's camera isn't on him");
        else
            reply("The view turns %g degrees round him", deg);
        return;
    }
    if (!_stricmp(argv[1], "waist")) {  /* research: outfit waist [<mask hex> <pull> <tuck>] [fills on|off] [push <n>] */
        uint32_t mask;
        float pull, tuck, push;
        int fills, i = 2;
        outfit_waist_get(&mask, &pull, &tuck, &fills, &push);
        if (argc >= 5 && _stricmp(argv[2], "fills") && _stricmp(argv[2], "push")) {
            mask = (uint32_t)strtoul(argv[2], NULL, 16);
            pull = (float)atof(argv[3]);
            tuck = (float)atof(argv[4]);
            i = 5;
        }
        for (; i < argc; i += 2) {
            if (i + 1 < argc && !_stricmp(argv[i], "fills"))
                fills = _stricmp(argv[i + 1], "off") != 0;
            else if (i + 1 < argc && !_stricmp(argv[i], "push"))
                push = (float)atof(argv[i + 1]);
            else {
                complain("outfit waist wants <joint mask hex> <pull> <tuck>, fills on|off, push <units>");
                return;
            }
        }
        outfit_waist_set(mask, pull, tuck, fills, push);
        reply("Waist: joints %08X, legs under another top pulled in to %.2f, the coats' fills tucked to %.2f, "
              "pushed back %.1f, fills %s", mask, pull, tuck, push, fills ? "on" : "off");
        return;
    }
    if (!_stricmp(argv[1], "collapse")) {   /* research: joints folded while he draws */
        static const struct { const char *word; uint32_t mask; } s_sets[] = {
            { "hips", 1u << 0 },
            { "spine", (1u << 1) | (1u << 2) },
            { "arms", (1u << 6) | (1u << 7) | (1u << 12) | (1u << 13) | (1u << 20) | (1u << 21) | (0xFu << 25) },
            { "head", (1u << 8) | (1u << 14) | (1u << 15) | (1u << 16) },
            { "legs", (1u << 3) | (1u << 4) | (1u << 9) | (1u << 10) | (1u << 17) | (1u << 18) | (1u << 22) | (1u << 23) },
            { "thighs", (1u << 3) | (1u << 4) },
            { "tail", (1u << 5) | (1u << 11) | (1u << 19) | (1u << 24) },
        };
        uint32_t mask = 0;
        for (int i = 2; i < argc; i++) {
            int found = 0;
            for (size_t k = 0; k < sizeof s_sets / sizeof s_sets[0]; k++)
                if (!_stricmp(argv[i], s_sets[k].word)) {
                    mask |= s_sets[k].mask;
                    found = 1;
                }
            if (!found && _stricmp(argv[i], "none")) {
                const int j = atoi(argv[i]);
                if (j < 0 || j > 31 || (j == 0 && argv[i][0] != '0')) {
                    complain("outfit collapse wants joint numbers (0-28) or hips, spine, arms, head, legs, thighs, "
                             "tail, or none");
                    return;
                }
                mask |= 1u << j;
            }
        }
        outfit_collapse_joints(mask);
        reply("Joints folded while he draws: %08X (outfit collapse none: all back)", mask);
        return;
    }
    if (!_stricmp(argv[1], "vis")) {    /* research: outfit vis <outfit> <range start hex> <bit> | reset */
        if (argc >= 3 && !_stricmp(argv[2], "reset")) {
            outfit_vis_try(OUTFIT_GAME, 0, -1);
            reply("Every visibility node back");
            return;
        }
        o = argc >= 3 ? outfit_parse(argv[2]) : -2;
        if (argc < 5 || o < OUTFIT_GAME) {
            complain("outfit vis wants <outfit> <range start, hex> <part bit> or reset");
            return;
        }
        if (outfit_vis_try(o, (uint32_t)strtoul(argv[3], NULL, 16), atoi(argv[4])))
            reply("%s's node at %s now follows bit %s (outfit vis reset puts it back)", outfit_name(o), argv[3], argv[4]);
        else
            complain("No such visibility node (outfit tree lists them)");
        return;
    }
    if (!_stricmp(argv[1], "dump")) {   /* research: outfit dump <outfit> <folder> | <address> <bytes> <file> */
        long w;
        if (argc >= 5) {
            uint32_t a;
            if (!parse_addr(argv[2], &a))
                return;
            w = outfit_dump_mem(a, (uint32_t)strtoul(argv[3], NULL, 0), argv[4]);
        } else {
            o = argc >= 3 ? outfit_parse(argv[2]) : -2;
            if (argc < 4 || o < OUTFIT_GAME) {
                complain("outfit dump wants <outfit> <folder>, or <address> <bytes> <file>");
                return;
            }
            w = outfit_dump(o, argv[3]);
        }
        if (w < 0)
            complain("Nothing saved (no such model on him, or the file couldn't be made)");
        else
            reply("Saved (%ld bytes of memory)", w);
        return;
    }
    if (!_stricmp(argv[1], "tree")) {   /* research: the model's node tree into the log */
        o = argc >= 3 ? outfit_parse(argv[2]) : OUTFIT_GAME;
        outfit_tree_log(o);
        reply("The node tree of %s is in the log ([OUTFIT] tree lines)", o >= 0 ? outfit_name(o) : "his own model");
        return;
    }
    if (!_stricmp(argv[1], "parts")) {
        static char big[4000];
        char *s = big, *e;
        outfit_parts_line(big, sizeof big);
        while (*s) {                    /* a reply per model */
            e = strchr(s, ';');
            if (e)
                *e = 0;
            reply("%s", s);
            if (!e)
                break;
            s = e + 1;
            while (*s == ' ')
                s++;
        }
        return;
    }
    o = outfit_parse(argv[1]);
    if (o < OUTFIT_GAME) {
        complain("outfit wants default, hunter, soldier, theone, suit, off, head|body|legs, mix, hide, parts, "
                 "unlock, lock or menu");
        return;
    }
    outfit_set(o);
    if (o == OUTFIT_GAME)
        reply("Outfit: the game's own");
    else if (o == OUTFIT_SUIT)
        reply("Outfit: the Vault suit (this run; on once he is on the ground with nothing in his hands)");
    else
        reply("Outfit: %s (from the next frame; 'outfit' says what is drawn)", outfit_name(o));
}

static const Command s_commands[] = {
    { "help", "[command]", "what the commands do", cmd_help },
    { "setup", "[again | apply updated|original | state]",
      "the first-time setup: no word opens it now; again runs it at the next start (the "
      "launcher's Set Up Wizard); apply sets a preset's keys as its pages will; state says "
      "where it stands", cmd_setup },
    { "gamepage", "demo | close", "the 1.0.0 menus' game-style page kit: demo shows every "
      "widget on one page (look tests, shots); close closes the page that is up", cmd_gamepage },
    { "cheatmenu", "[close]", "the cheat menu (to-do 355) as F8 opens it; close", cmd_cheatmenu },
    { "padmenu", "", "the Back + Start list (to-do 354), as the chord opens it", cmd_padmenu },
    { "saves", "list | play <n> | new | delete <n> | frame <n> | finished",
      "story saves (to-do 322): list, play, new game, delete (backup first), show in the Play "
      "frame (0 = off), Boss Rush unlocked?", cmd_saves },
    { "bossrush", "[start [<1-8>] | stop | state]",
      "the boss rush (to-do 243): start = the eight bosses back to back (from boss n), "
      "nothing saved; stop = back to the main menu; state (or no word) = where it stands",
      cmd_bossrush },
    { "spawn", "[list | <name> [x y z] | try <type> [x y z] | place [x y z] | clear | max <1-32> | menu]",
      "puts one of the level's own characters in front of Conker (to-do 61), or at a place; try: any type by the "
      "game's name or number (chars), tested or not; place: the last one moved to Conker or there; clear: all of "
      "them away; max: how many at once, from the next load; menu: the page; no word: how it went", cmd_spawn },
    { "warp", "list | <level> | soak <level> | cp list [level] | cp <number> | scene <level> <scene>",
      "goes to a level, checkpoint or cutscene; nothing is saved until the main menu", cmd_warp },
    { "cutscene", "list [level] | <level> <scene> | seek <seconds>|+<s>|-<s>",
      "plays a cutscene, then back to where you were; seek jumps the one playing to a time "
      "(events between are skipped or played again; the voice plays on)", cmd_cutscene },
    { "noclip", "[on|off]", "Conker flies through everything", cmd_noclip },
    { "pos", "", "where Conker is (on a multiplayer map: the player, as Player-<class>[S|T])", cmd_pos },
    { "tp", "<x> <y> <z> | <number> | cam",
      "puts Conker there (a number from chars; cam = freecam's camera)", cmd_tp },
    { "spot", "save|go|delete <name> | list",
      "named places, kept per level in the save folder (spots.txt)", cmd_spot },
    { "pubtitle", "[<board> [<x> <y> <z> [size]]] | show <board>|off",
      "Pub Crawl's board titles in the room (mp, options, chapters, game1, game2, game3): "
      "where each stands and its size for this run; show: one shown wherever he is", cmd_pubtitle },
    { "set", "energy|lives|cash|oxygen <n>", "sets one of Conker's values (oxygen: seconds of air)",
      cmd_set },
    { "kill", "", "Conker dies now: a life lost and the reload, as the game's instant kills; in a "
      "multiplayer match player 1 dies the game's way",
      cmd_kill },
    { "chars", "[count]", "the characters in the level, nearest first (tp <number> goes there)",
      cmd_chars },
    { "editSave", "<1|2|3> <word><number> | list",
      "moves a save to the start of a chapter's part, as the Chapters list starts it",
      cmd_editsave },
    { "firstperson", "[on|off] | bob on|off", "the story from Conker's eyes (to-do 244, being built): walking, looking and "
      "aiming; bob = the head bob (off); a cutscene, water, a vehicle or photo mode shows the game's view meanwhile; no word: how it stands", cmd_firstperson },
    { "freecam", "[on|off] | at [<x> <y> <z> <yaw> <pitch>]",
      "photo mode's fly camera with the world running; at = put it there (no values: where it is)", cmd_freecam },
    { "pose", "<clip> [0-100] | play | pause | off", "photo mode: Conker held in a moment (percent, 50) of one of his animations (a clip of "
      "characters\\conker\\Single this level has, e.g. idlysitting); off = his own pose; no word: what came of it", cmd_pose },
    { "photo", "on | off | take | size <1-4> | look <0-6> [strength] | grain|fringe <0-100> | tilt off|[place] [width]",
      "photo mode and its panel by script: a photo, the colour look (1 black and white, 2 sepia, 3 warm, 4 cool, "
      "5 faded, 6 high contrast), film grain, colour fringing, tilt-shift (percent)", cmd_photo },
    { "mpstart", "<map 0-7> [bots] [minutes] [alone] [shc] [class=<k>]",
      "a Dumbots match on that map with no menus (from the multiplayer menus or a match)", cmd_mpstart },
    { "roomcode", "",
      "this host's room code (online play) to the clipboard; while hosting with system_link_upnp on", cmd_roomcode },
    { "replycode", "",
      "the joiner's reply code (online play, no answer from the host) to the clipboard", cmd_replycode },
    { "reply", "<code>",
      "the host takes a joiner's reply code, as a paste in the lobby (keepalives open the way in)", cmd_reply },
    { "follow", "",
      "the follow cam for each local player: held / out / off, team, whom it follows", cmd_follow },
    { "vote", "[map | pick <0-3> | skip | kick <n> | yes]", "votes in an online game (to-do 430): map = a map vote now (the "
      "host), pick = vote in it; alone: how it stands and the players; ask to skip the map or kick player n; "
      "vote yes, as the vote key", cmd_vote },
    { "netforge", "leave|rules|table|bots|awards|vote|drop all|nothost|<peer>",
      "online tests: this copy sends one of the host's orders as a modified game would; only a copy whose host "
      "this is takes it, every other drops it", cmd_netforge },
    { "gamemode", "[map|tdm|ffa|gg|infection|juggernaut] [limit <0-50>] [teamlimit <0-100>] [order normal|reverse] [abilities on|off] [start "
      "one|quarter|third|half] [instant on|off] [points <0-50>] [mutators "
      "off|all|bigheads,lowgravity,oneshot,vampire] [set "
      "normal|snipers|melee|explosives|pistols|automatics]", "the game mode this "
      "copy hosts or plays alone (Free for All, to-do 427; Gun Game, to-do 425), Free for All's Kill Limit (0 = Off) and Team Deathmatch's for a team, "
      "Gun Game's Weapon Order and Abilities, how many start as Tediz in Infection (to-do 439), Juggernaut's "
      "Points to Win (to-do 523, 0 = Off), the party mutators (to-do "
      "511), the weapon set (to-do 438); "
      "with nothing: the mode now", cmd_gamemode },
    { "ggstage", "[<player 0-15> <stage 1-11>]", "Gun Game tests (to-do 425): set a player's stage (its weapon; 11 = "
      "every weapon done, the win) on the copy that owns the player; with nothing: every player's stage and kills",
      cmd_ggstage },
    { "memory", "", "the game's graphics memory (to-do 246): free, the largest single gap, blocks in use", cmd_memory },
    { "preset", "[list | save|load|delete <name>]", "Configure Game's saved presets (to-do 512), in the multiplayer menus: the "
      "list with what each holds; save the setup as it is now, load one, delete one", cmd_preset },
    { "awards", "", "the match awards' numbers (to-do 510): per player kills (the boards' own), deaths, streaks and lives of "
      "this match, or of the last one until the next begins; the awards once it is over", cmd_awards },
    { "standing", "[top|corner]", "the score line's numbers in Free for All and Gun Game (to-do 465): place, kills or "
      "weapon, shown or not; top / corner: the line at the top middle or the bottom right, to compare", cmd_standing },
    { "spawns", "[map <0-7> | <n> | next | prev | back | turn <degrees> | mark [note] | marks | list | off]",
      "every spawn spot of a multiplayer map one by one, ours and the map's own, with noclip on (arrow keys or D-pad; "
      "down marks a broken one, spawn_marks.txt; turn: look that way there)", cmd_spawns },
    { "ffaspots", "[list|go <n> [heading]|redo]", "Free for All's spawn spots on this map (made from the bots' routes; "
      "to-do 427): list them, put player 1 at one facing as a spawn there would (or the heading given), or make them "
      "again", cmd_ffaspots },
    { "namefilter", "<text>", "online tests (to-do 406): the text as the name filter shows another player's name "
      "(a word of its list as *)", cmd_namefilter },
    { "netrules", "[unlocks on|off] [debug none|host|all]", "online tests (to-dos 404, 405): this copy's rules as "
      "host (X Configure's Allow MP Unlocks and Debug) and the rules in force here", cmd_netrules },
    { "netclaim", "stats <kills> <score>|team <a> <b>|death|steal|event <n>|hit <kind>|flood <kind>|end <a> <b>|assign "
      "|level <0|1> [rounds]",
      "online tests (to-do 389, 400): this copy sends game messages that claim what no real copy does (a score, kills, "
      "hits, events, the match's end, the host's map pick), as a modified game would, a round a second; the others "
      "drop them and the host puts this copy out after four", cmd_netclaim },
    { "aimassist", "[on|off|auto] | keys|pad on|off",
      "the multiplayer aim assist: forced on / off for every player, or each player's own setting (auto); "
      "keys / pad: player 1's profile value for that device", cmd_aimassist },
    { "hudcolour", "[<rrggbb> | default | open]",
      "the multiplayer HUD's colour (to-do 545): six hex digits, or the game's own blue; open: its screen", cmd_hudcolour },
    { "mpdetail", "[all|<n>|off|auto] | load on|off|auto | log on|off | helmet 0|1 | head 0|1 | headshot <n>|followed",
      "detailed multiplayer characters (to-do 314; F2's option for this run): everyone, character n (see chars), "
      "nobody or as the option says; load: whether the select models load with the next match; research: log "
      "lines, the Thermophile's helmet, the look after a headshot, a character's head shot off", cmd_mpdetail },
    { "type", "<text> | enter | esc",
      "types into the game's on-screen keyboard (a profile name, the online Join's room code box; the server "
      "browser's name and password keyboards)", cmd_type },
    { "voice", "[mute|unmute <n>]", "voice chat (to-do 429): the other players, who is talking, who is muted here; "
      "mute n = that player's voice and text off on this PC until the game is closed", cmd_voice },
    { "chat", "[list | [all|team] <text> | forge <kind>]", "text chat (to-do 428): the counts, the lines kept, a line "
      "written; forge flood|long|broken|control|team|length|format = what a modified copy could send (tests)", cmd_chat },
    { "servers", "[pick <n>]",
      "the Servers page's rows (online play, to-do 367); pick n = A on row n (0 first)", cmd_servers },
    { "timescale", "[0-300]", "the game's speed in percent; no value swaps with the last",
      cmd_timescale },
    { "godmode", "[on|off]", "God mode", cmd_cheat },
    { "reloading", "[on|off]", "No reload", cmd_cheat },
    { "rosebud", "[on|off]", "$1,000,000", cmd_cheat },
    { "inftail", "[on|off]", "Infinite tail spin", cmd_cheat },
    { "allchapters", "[on|off]", "Unlock all chapters", cmd_cheat },
    { "infoxygen", "[on|off]", "Infinite oxygen", cmd_cheat },
    { "inflives", "[on|off]", "Infinite lives", cmd_cheat },
    { "mpunlocks", "[on|off]", "Multiplayer unlocks", cmd_cheat },
    { "glass", "[on|off]", "Glass Squirrel", cmd_cheat },
    { "bullettime", "[on|off]", "Bullet time (then T or its controller chord)", cmd_cheat },
    { "moonjump", "[on|off]", "Moon Jump", cmd_cheat },
    { "superspeed", "[on|off]", "Super Speed", cmd_cheat },
    { "bighead", "[on|off]", "Big Head", cmd_cheat },
    { "ironboots", "[on|off]", "Iron Boots (walks on the bottom under water)", cmd_cheat },
    { "holysquirrel", "[on|off]", "Holy Squirrel (walks on water)", cmd_cheat },
    { "diveanywhere", "[on|off]", "Dive Anywhere (dives in any water)", cmd_cheat },
    { "mouse", "[on|off]", "Conker the Mouse (half size, higher voice)", cmd_cheat },
    { "bear", "[on|off]", "Conker the Bear (twice the size, lower voice)", cmd_cheat },
    { "batmode", "[on|off]", "Vampire Rat (then B or its controller chord: the bat from Count Batula and back)", cmd_cheat },
    { "weaponwheel", "[on|off]", "Weapon Selector (then the wheel, D-pad left / Tab held, or the weapon command)",
      cmd_cheat },
    { "mirror", "[on|off]", "Mirror mode (the story's world flipped left to right, sticks and mouse to match)", cmd_cheat },
    { "helium", "[on|off]", "Helium (every line of story dialogue higher; Nitrous goes off)", cmd_cheat },
    { "nitrous", "[on|off]", "Nitrous (every line of story dialogue lower; Helium goes off)", cmd_cheat },
    { "hangover", "[on|off]", "Hangover (Conker hungover in every story level: the game's own walk and sway)", cmd_cheat },
    { "weapon", "[pan|bat|slingshot|flaming|knives|toilet|shotgun|smg|crossbow|bazooka|pee|open|game] [draw] | "
      "model <weapon> [r <size> | mid <x> <y> <z> | rot <x> <y> <z>] | model spin|tilt <deg>|off | model solo <weapon>|off | model dump <file>",
      "the Weapon Selector's pick (the cheat on): what B takes out in any level from now on; draw = "
      "out at once, as the wheel; game = each level's own again (no word: the pick, B now, the kits); "
      "model: a wheel slot's spinning model tuned live (its size, middle, turn; no more: its numbers); "
      "spin / tilt: every slot held at that turn; solo: that slot alone; dump: the next model picture and the slots to a file",
      cmd_weapon },
    { "outfit","[default|hunter|soldier|theone|suit|off | head|body|legs <outfit>|story | mix <head> <body> <legs> | "
      "hide <word>...|none | parts | tree [<outfit>] | vis <outfit> <start> <bit>|reset | collapse <joints>|none | "
      "dump <outfit> <folder>|<address> <bytes> <file> | waist [<mask> <pull> <tuck>] [fills on|off] | "
      "turn <degrees> | hat <hat>|none | acc [<accessory> on|off | sunglasses off|1|2] | "
      "unlock|lock <outfit>|<accessory>|all | menu]",
      "Conker drawn in that outfit, looks only, not saved (off = the game's own; no word: what is "
      "drawn, the saved pick, the accessories and the unlocks); an outfit from another chapter comes "
      "from the asset cache; suit = the Vault suit put on him (the character, not a look; not saved); "
      "head / body / legs / mix = his parts from different outfits (not saved); "
      "hide = parts whose name holds a word left out of his draw, parts = the drawn models' parts; "
      "hat / acc = the Accessories page's choices (saved); unlock / lock = the "
      "Outfits menu's unlocks; menu opens it", cmd_outfit },
    { "id", "[last]", "what is in the middle of the picture: who or what, its texture's name (also on the clipboard, for a "
      "replacement texture), what is in front and behind; every draw there in the log ([ID]); last: the last answer again",
      cmd_id },
    { "idtool", "[on|off]", "the ID Tool: a cross in the middle of the picture and a box that says what is there (see id)",
      cmd_idtool },
    { "wireframe", "[models|all|collide|triggers|on|off]", "draws characters and objects, or everything, as lines; "
      "collide / triggers / on: the level's collision and trigger zones over the picture; off ends all",
      cmd_wireframe },
    { "hud", "[stretched|4:3] | area <0-100> | bubbles <stretched|4:3> | pause <stretched|4:3> "
      "| mplist | mptest <hex> | mppiece <n> <a> | mpwidget <n> <a>",
      "the HUD's, speech bubbles' and pause screen's shapes on a wide picture for this run "
      "(area: the side pieces from the 4:3 box in the middle, 0, to the screen edges, 100; "
      "mp...: the multiplayer HUD's pieces, their anchors none|left|mid|right, mptest "
      "squeezes the masked ones round the middle to find them)",
      cmd_hud },
    { "ao", "[off|on|alone] | strength <0-100> | radius <10-100> | span|luma|floor <0-1>",
      "ambient occlusion for this run (alone = the AO term only, grey; span, luma, "
      "floor: the pass's tuning)", cmd_ao },
    { "shadows", "[depth <0-200> | smooth <on|off> | glide <on|off>]",
      "the shadows baked into the levels for this run: how dark they are (percent, 100 = "
      "the original), read smoothly or not, and swinging lamps' shadows gliding from "
      "picture to picture (part of smooth); no value also lists the level's animated "
      "light maps", cmd_shadows },
    { "mblur", "[off|on|view] | strength <0-100> | ramp <lo> <hi> | max <px> | middle <0-1>",
      "camera motion blur for this run (view = the motion as colour each frame; ramp: "
      "none under lo, all from hi degrees a second; max: the longest smear, guest pixels; "
      "middle: the share of the half diagonal kept sharp)", cmd_mblur },
    { "water", "[original|clear|ultra] | detail <half|full> | depth <units> | "
      "shore <percent> | light <0-100> | light size|speed|reach|indoor <value|auto> | "
      "view <off|share|leak|flow|rings|light> | mask [on|off] | under [on|off] | fluid [on|off|"
      "depth|least <value|auto>] | flow [on|off|strength|strength2|size|size2|"
      "sparkle|speed|shade <value|auto>] | ripples [on|off|bend|shade|sparkle|fade|"
      "speed|size <value|auto>]",
      "better water for this run (ultra: Ultra Clear; depth: how thick clear water "
      "is before it shows 63 % of the game's colour, 0 = the mode's own: 600 clear, "
      "1500 ultra; shore: the least of it anywhere, "
      "default 0; view share: that share in grey, "
      "leak: red where the bend reaches "
      "above the water, flow: the ripples' slope in red / green, the current's "
      "speed in blue; mask: every water batch tinted by its kind, blue clear, "
      "orange coloured, magenta left as drawn; fluid: coloured fluids on or left as "
      "drawn, and this level's values as clear water's depth (world units) and shore "
      "(percent), auto = the level's own; flow: clear water's ripples drifting along "
      "the current, on or off, their strength (percent of the game's swirl added; "
      "strength2 the second layer, 0 = one), wave lengths (world units), sparkle "
      "(percent), speed (percent of the game's swirl) and shade (percent lighter / "
      "darker on their slopes), auto = the mode's own; ripples: rings round "
      "swimmers, splashes and drops (F2 Ripples), on or off, how much they bend "
      "the bed (percent), shade and sparkle (percent), fade (seconds), speed "
      "(world units a second), size (percent of each ring's dip); view rings: a "
      "checker of 100 world units on the water, red round the player, that must "
      "stay put as the camera moves; light: the net of light on the bed (F2 Light "
      "ripples), percent, its size (world units), speed and indoor share (percent), "
      "reach (how far it shows under water), view light: it alone, in grey; "
      "under: the game's look where the camera is "
      "below the surface (photo mode, freecam), on or off for comparing; the share, "
      "leak and flow views show those pixels blue)",
      cmd_water },
    { "wet", "[on|off] | <0-100> | hold <0-100>|off | flat on|off | dark|shine|sharp|time|flatby <value|auto>",
      "wet fur for this run: a number makes everybody that wet now (percent), then they dry; "
      "hold keeps them so; flat: their fur lies flatter too, to compare; dark: percent darker, "
      "shine: percent, sharp: how small the highlight is, time: seconds to dry, flatby: "
      "percent shorter fur when flat", cmd_wet },
    { "lit", "[off|on|even] | rim <0-100> | view <off|vertex|key|ambient|blobs|term|face|edge> | soft <ramp> [knee]",
      "per-pixel character lighting for this run (even = in even frames only; views: "
      "vertex = the maths at the corners, key / ambient / blobs / term alone, face = "
      "outside green, inside red, edge = where the rim light can show: characters dark "
      "with a white outline, other lit things blue; rim: the rim light's strength, 0 = "
      "off; soft: the blob shadows' soft edge, ramp 0-255 = "
      "hundredths of a blob's size around its edge, knee 0-100 = how round their sum "
      "reaches full shadow, 0 0 = the game's hard blobs)", cmd_lit },
    { "prompts", "[xbox | playstation | switch | generic | keyboard | off | auto]", "the button pictures' set: a controller "
      "kind's, off (the game's own and the sharper set) or auto (the controller used last); no word says what shows",
      cmd_prompts },
    { "pad3d", "[<name> | auto | off | key <keys>]", "the context pads' letter (needs RECOMP_PADS_DIR): one of the 59 "
      "names whatever the bind, off = the game's own B, auto = the player's bind again; key sets the context "
      "action's keys (the scheme's, not saved); no word says what they show", cmd_pad3d },
    { "texpacks", "[<pack>|<pack>... | off]",
      "the texture packs on for this run, the top one first (it wins on a texture two "
      "change), switched from the next frame; a pack is a folder in textures\\packs (no "
      "value: which are on, and the folders there)", cmd_texpacks },
    { "cue", "<number>", "plays one of the game's sounds", cmd_cue },
    { "tune", "list [name] | <number|name> | stop", "plays one of the game's music tunes",
      cmd_tune },
    { "imp", "<number>", "the fire imp's animation, on the main menu", cmd_imp },
    { "processing", "[standard|full|swap]",
      "how the sound is made: Standard (as before) or Full DSP (the console's own "
      "effects); switches at once, kept in settings.ini (no value: which plays)",
      cmd_processing },
    { "output", "[stereo|headphones|surround|mono]",
      "where the sound goes: stereo, headphones (Full DSP without the speaker crosstalk), "
      "5.1 surround (Full DSP; from the next start) or mono (both sides the same); kept in "
      "settings.ini (no value: which plays)", cmd_output },
    { "subwoofer", "[on|off|<dB>]",
      "the game's subwoofer channel below 120 Hz mixed into both sides (F2 Sound's Subwoofer "
      "channel, for 2.1 speakers); on / off kept in settings.ini, a level in dB a side "
      "(-30 to 12, default +4) for this run turns it on (no value: whether it plays)",
      cmd_subwoofer },
    { "speakertest", "[left|right|both|fl|c|fr|bl|br|sub|all|off]",
      "the game's cash register on one speaker (as F2 Sound's speaker test; all = each speaker of "
      "the output in turn, the game's sound faded out meanwhile; no value: what plays)",
      cmd_speakertest },
    { "reverb", "[off|auto|<0-25>|<name>]",
      "Enhanced room reverb: off / auto (the level's room, under water when Conker is; kept in "
      "settings.ini), a preset's number or name everywhere (cave, stone room, sewer pipe ...; "
      "not saved; no value: what plays and why)", cmd_reverb },
    { "bind", "<key> <command> | list | reset",
      "a key runs a console command (kept in settings.ini; reset = none); autoexec.txt in the "
      "save folder runs at the main menu", cmd_bind },
    { "unbind", "<key> | all", "a bound key runs nothing again", cmd_unbind },
    { "clear", "", "empties this console", cmd_clear },
    { "con_out", "[simple|detailed|full]",
      "what this console shows: command replies; + the tagged log lines; the "
      "whole log", cmd_con_out },
    { "metrics", "[0|1|2]",
      "the F1 counter: off; fps; fps, frame times and memory", cmd_metrics },
    { "debugpage", "[number|next|prev|off]",
      "Rare's debug pages (no value: the list)", cmd_debugpage },
    { "soak", "", "the game's soak test (from the main menu)", cmd_soak },
    { "exec", "<file> | stop", "runs a script: a text file of console commands, one a frame, "
      "waiting on wait / waitload / shot; stops at the first error (no value: what runs)",
      cmd_exec },
    { "wait", "<seconds>", "a script or the command pipe waits that long (0.5 works)", cmd_wait },
    { "waitload", "[most seconds]", "a script or the command pipe waits until a level has "
      "loaded (a load starting within 10 s, then 1 s with none; default at most 120 s)",
      cmd_waitload },
    { "waitscene", "[most seconds]", "a script or the command pipe waits until the cutscene "
      "playing has ended, with the parts it goes on into (none playing: one starting within "
      "10 s; default at most 600 s)", cmd_waitscene },
    { "pad", "<press> ...", "presses on the game's controller: a:100, lup:2000, &rt:300 "
      "(at once, on top of a held one), p2-start, mouse:40,0 (mouse:600,0:1500: spread "
      "over 1500 ms)", cmd_pad },
    { "key", "<name|0xVK> [ms|down|up] | <key>[:ms] ...", "keys as if typed, for a test copy "
      "without the focus: one key for ms, down or up, or several at once, each held its time "
      "(default 150 ms; F3's names: g, 1, ctrl, mouse1, wheelup ...); the game's keys, not the "
      "window's own (F1, F2 ...)", cmd_key },
    { "wheel", "<notches>", "mouse wheel notches as if turned (+ up, - down): the bound wheel "
      "keys, the multiplayer weapon wheel, the Unlocked Camera's zoom", cmd_wheel },
    { "menulist", "<row> [a]", "a multiplayer list's selection to that row (and A on it), as the "
      "mouse's hover and click: the menus, the pause, the respawn-point pane", cmd_menulist },
    { "shot", "[name]", "the picture as shown, without menus, into shots\\ in the save "
      "folder (no name: shot_<date>_<time>)", cmd_shot },
    { "mark", "[note]", "a numbered [MARK] line in the log with where the game is, and a "
      "shot (also the mark key, F7)", cmd_mark },
    { "state", "", "where the game is: level, checkpoint, the story's part, Conker's place, "
      "cutscene, what he is doing, weapon, vehicle, camera mode, frame rate, loading, "
      "timescale, noclip, freecam / photo mode, cheats on", cmd_state },
    { "echo", "<text>", "prints the text (notes in a script's output)", cmd_echo },
    { "log", "list | <name> [on|off|2]", "switches a log on or off while the game runs "
      "(as its RECOMP_<NAME>_LOG at start; the lines go to the log)", cmd_log },
    { "flag", "list [text|on|off] | <name|number> [on|off]",
      "the story's flags (the game's 238 tasks, as Edit Save names them): which are done, "
      "and setting one; the level sees a change from its next load", cmd_flag },
    { "task", "[list | <id|name> [code [0-6|+offset] [lines]]]",
      "the level scripts loaded (the game's tasks): state, flags; one's variables (BSS) and "
      "its bytecode from an event or offset", console_cmd_task },
    { "peek", "<address> [bytes | u8|u16|u32|s8|s16|s32|f32 [count]]",
      "reads the game's memory (hex address; [0x008470DC]+0x3E0 reads the pointer there)",
      cmd_peek },
    { "poke", "<address> <value> [u8|u16|u32|s8|s16|s32|f32]",
      "writes the game's memory (default u32, f32 when the value has a .)", cmd_poke },
    { "watch", "[<address> | off]", "names the game code that changes a dword: [WATCH] "
      "lines in the log, one address at a time (no value: what is watched)", cmd_watch },
};
#define COMMANDS ((int)(sizeof(s_commands) / sizeof(s_commands[0])))

static void cmd_help(int argc, char **argv)
{
    for (int i = 0; i < COMMANDS; i++) {
        const Command *c = &s_commands[i];
        if (argc >= 2 && strcmp(argv[1], c->name))
            continue;
        reply("%s%s%s: %s", c->name, c->args[0] ? " " : "", c->args, c->help);
        if (argc >= 2)
            return;
    }
    if (argc >= 2)
        complain("No command called %s", argv[1]);
}

/* ---- typing ------------------------------------------------------------------ */

#define HISTORY 32
#define HISTORY_TEXT 256

static char s_history[HISTORY][HISTORY_TEXT];
static int s_history_n;         /* lines kept, oldest first */
static int s_history_at;        /* the one Up / Down is on; s_history_n = none */

static void remember(const char *line)
{
    if (s_history_n && !strcmp(s_history[s_history_n - 1], line)) {
        s_history_at = s_history_n;
        return;
    }
    if (s_history_n == HISTORY) {
        memmove(s_history[0], s_history[1], (HISTORY - 1) * HISTORY_TEXT);
        s_history_n--;
    }
    strncpy_s(s_history[s_history_n], HISTORY_TEXT, line, _TRUNCATE);
    s_history_n++;
    s_history_at = s_history_n;
}

const char *console_history(int step)
{
    int at = s_history_at + step;

    if (at < 0 || at > s_history_n)
        return NULL;
    s_history_at = at;
    return at == s_history_n ? "" : s_history[at];
}

/* A line from a script or the pipe (typed 0) stays out of Up / Down. */
static void run_line(const char *line, int typed)
{
    char copy[HISTORY_TEXT], *argv[MAX_ARGS], *ctx = NULL, *tok;
    char echo[HISTORY_TEXT + 2];
    const char *was = s_cur_line;
    int argc = 0;

    while (*line && isspace((unsigned char)*line))
        line++;
    if (!*line)
        return;
    /* To-do 405: in a System Link / online game the console (typed, a key bind or the command pipe) works only when
     * the host's Debug lets this copy (net_rules.c; --debug reads as off otherwise). */
    if (net_rules_networked() && !net_rules_debug_ok()) {
        complain("Debug tools are off in this online game (the host's Debug in X Configure decides)");
        return;
    }
    if (typed)
        remember(line);
    snprintf(echo, sizeof(echo), "> %s", line);
    add_line(CONSOLE_COMMAND, echo, strlen(echo));
    fprintf(stderr, "[CONSOLE] %s\n", echo);
    if (!s_skip_echo)
        cap_add(echo);
    s_skip_echo = 0;

    strncpy_s(copy, sizeof(copy), line, _TRUNCATE);
    for (tok = strtok_s(copy, " \t", &ctx); tok && argc < MAX_ARGS;
         tok = strtok_s(NULL, " \t", &ctx))
        argv[argc++] = tok;
    s_cur_line = line;
    if (argc && !_stricmp(argv[0], "highfpsfix") && getenv("RECOMP_HIGHFPSFIX_CMD")) {
        cmd_highfpsfix(argc, argv);
        s_cur_line = was;
        return;
    }
    for (int i = 0; i < COMMANDS; i++)
        if (!_stricmp(argv[0], s_commands[i].name)) {
            s_commands[i].run(argc, argv);
            s_cur_line = was;
            return;
        }
    s_cur_line = was;
    complain("No command called %s (help lists them)", argv[0]);
}

void console_run(const char *line)
{
    run_line(line, 1);
}

int console_complete(char *buf, int size)
{
    size_t len = strlen(buf), common = 0;
    const char *first = NULL;
    int n = 0;

    if (strchr(buf, ' ')) {
        char name[32] = "";
        sscanf_s(buf, "%31s", name, (unsigned)sizeof(name));
        for (int i = 0; i < COMMANDS; i++)
            if (!_stricmp(name, s_commands[i].name) && s_commands[i].args[0])
                reply("%s %s", s_commands[i].name, s_commands[i].args);
        return 0;
    }
    for (int i = 0; i < COMMANDS; i++) {
        const char *c = s_commands[i].name;
        if (_strnicmp(c, buf, len))
            continue;
        if (!first) {
            first = c;
            common = strlen(c);
        } else {
            size_t k = len;
            while (k < common && first[k] == c[k])
                k++;
            common = k;
        }
        n++;
    }
    if (!n)
        return 0;
    if (n > 1 && common == len) {
        for (int i = 0; i < COMMANDS; i++)
            if (!strncmp(s_commands[i].name, buf, len))
                reply("  %s", s_commands[i].name);
        return 0;
    }
    if ((int)common + 2 > size)
        return 0;
    memcpy(buf, first, common);
    buf[common] = '\0';
    if (n == 1)
        strcat_s(buf, (size_t)size, " ");
    return 1;
}
