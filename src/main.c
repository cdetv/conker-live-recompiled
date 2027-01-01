/**
 * Conker: Live & Reloaded - Recompiled Game Entry Point
 *
 * Based on xboxrecomp/templates/new-game/src/main.c. Conker changes: the entry
 * point, and game/save folders taken from the command line:
 *
 *   conker.exe [--game-dir <folder>] [--save-dir <folder>] [--debug]
 *
 *   --game-dir  folder holding default.xbe and the disc files (read-only).
 *               Default: a "game" folder next to the .exe (the launcher
 *               imports the disc there; a dev build has a link there to
 *               CONKER_GAME_DIR, see CMakeLists.txt).
 *   --save-dir  where T:/U:/cache/partition images go (the user files).
 *               Default: "userdata" next to the .exe, or
 *               %LOCALAPPDATA%\conker-lr-recomp (default_save_dir).
 *   --debug     the F2 menu also shows debug-only choices, the title bar
 *               the frame rate, and the console (~) and the Debug menu (F8)
 *               can be opened (SPEC 10.3).
 *   --precompile-shaders
 *               the launcher's "Precompile Shaders" (Files tab): runs every
 *               level and chapter behind a progress screen so their shaders
 *               go into the save folder's shader cache, then quits
 *               (src/precompile.c).
 *   (--quick-match: the launcher's QUICK MATCH until 2026-12-06, out for
 *               1.0.0 (to-do 240; back with the server browser, to-do 367);
 *               an older launcher's is ignored, the game starts as usual.)
 *
 *   conker.exe --dump-settings
 *
 *               for the launcher (SPEC 9.2): every settings.ini option and
 *               the F2 and F3 menus' entries as JSON to stdout, then exit;
 *               reads and writes no file and starts nothing.
 *
 *   conker.exe --list-pads
 *
 *               for the launcher's Slots choices: the controllers the game
 *               sees, as JSON to stdout (takes 1.5 s), then exit.
 *
 *   conker.exe --pad-feed
 *
 *               for the launcher's controller navigation: a line on
 *               stdout per controller change, until stdin closes
 *               (src/padfeed.c).
 *
 *   conker --gpu-check   (native Linux only, N3.14)
 *
 *               for the launcher: can DXVK use a graphics card here? One
 *               line ("ok <device>", "too-old <device, driver>",
 *               "cpu-only <device>", "no-device", "no-vulkan"); exit 0 = ok.
 *
 *   conker.exe --bug-report [--save-dir <folder>] [--desc-file <file>]
 *              [--shot <png>] [--no-saves] [--after-crash | --after-freeze]
 *
 *               for the launcher's Report Bug button: writes the report
 *               zip (src/bug_report.c) and prints its path, then exit.
 *               --after-crash / --after-freeze (native Linux only): the
 *               launcher's crash / freeze pop-up, so report.txt says
 *               "after a crash" / "in a freeze".
 *
 *   conker.exe --edit-save <1|2|3> <word><number> [--save-dir <folder>]
 *              [--game-dir <folder>]
 *
 *               for the launcher's save editor (to-do 147, SPEC 10.3): moves
 *               Game 1-3 to the start of a chapter's part (`slop2`), as the
 *               Chapters list starts it, then exit; a copy of the slot goes
 *               to <save>\edit_save_backups first (src/edit_save.c).
 *
 *   conker.exe --list-package <package> [--json] [--game-dir <folder>]
 *   conker.exe --extract <package> <resource> <out file> [--game-dir <folder>]
 *   conker.exe --unpack-all <out folder> [--game-dir <folder>]
 *   conker.exe --carve [--check] [--game-dir <folder>] [--save-dir <folder>]
 *
 *               the package reader without the game (to-do 43,
 *               src/caff_tool.c): one package's header, sections and
 *               directory; developer switches: one resource as a loose
 *               package, or every package unpacked by the game's own code
 *               into a folder (game data: _work only); --carve is the
 *               launcher's step after an import: the asset cache in
 *               <save>\assets (src/caff_cache.c), --check only asks.
 *
 *   conker.exe --texture-list <out.tsv> [--game-dir <folder>]
 *   conker.exe --texture-export <out folder> [--game-dir <folder>]
 *
 *               the texture pack kit (to-do 238, src/texkit.c): every
 *               picture of the player's packages with its replacement name;
 *               the export also writes each one as a PNG, once per hash.
 *
 *   conker.exe --bug-report --crash | --freeze [--save-dir <folder>]
 *
 *               what the game starts when it crashed (the question, then the
 *               small report window; src/bug_report_win.c) or on F10 with no
 *               new picture (the window straight away).
 *
 * Started without its output captured (double-clicked, or from the
 * launcher), it writes its log to <save dir>\logs (open_log).
 *
 * The player's settings are in settings.ini in the save folder
 * (src/settings.c); it can also give the game folder. F2 in the game opens
 * a menu that edits them (src/overlay.cpp).
 *
 * This is the Windows executable that hosts the recompiled game code.
 * It performs the following initialization sequence:
 *
 * 1. Load the original XBE file from disk
 * 2. Initialize the Xbox memory layout (map data sections to original VAs)
 * 3. Initialize the Xbox kernel replacement layer
 * 4. Initialize the kernel bridge (thunk table in Xbox memory)
 * 5. Set up game file paths for I/O redirection
 * 6. Initialize the stack pointer
 * 7. Install VEH crash handler for diagnostics
 * 8. Call the game's original entry point (recompiled)
 *
 * XBE Details (from tools.xbe_parser; PAL disc, hash in docs/conker-notes.md):
 *   Title:       Conker: Live and Reloaded
 *   Title ID:    0x4D530051
 *   Base addr:   0x00010000
 *   Entry point: 0x0042F0E9
 *   Code size:   ~4592 KB (.text at 0x00011000)
 *   XDK:         5849, built 2005-04-28
 */

#include <windows.h>
#include <intrin.h>     /* __readgsqword: veh_thread_storage_ok */
#ifdef _WIN32
#include <dbghelp.h>
#endif
#include <stdio.h>
#include <locale.h>     /* setlocale: UTF-8 text conversions (to-do 262) */
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include <math.h>
#include <io.h>         /* _dup2, _get_osfhandle: open_log */
#include <fcntl.h>      /* _O_BINARY: bug_report_cmd */
#ifndef _WIN32
#include <dlfcn.h>      /* dladdr: a crash's nearest symbol */
#include <execinfo.h>   /* backtrace: a crash's native frames */
#include <sys/prctl.h>  /* PR_GET_NAME: the crashed thread's name */
#include "gpu_check.h"  /* N3.14: --gpu-check, the GPU renderer's failure */
int recomp_dispatch_init(void);   /* recomp_dispatch.c (generated) */
void xbox_FramebufferWindowOnGpuFail(void (*fn)(void));   /* fb_present_sdl3.c */
#endif
#ifdef _WIN32
#include <shlobj.h>     /* SHCreateDirectoryExA */
#include <bcrypt.h>     /* the default.xbe check */
#else
#include "compat/sha1_posix.h"   /* the default.xbe check without BCrypt */
#include "data_dir.h"            /* the AppImage's data folder (to-do 346) */
#endif

/* xboxrecomp runtime headers */
#include <xbox/xboxrecomp.h>

/*
 * If xboxrecomp.h is not an umbrella header in your setup, include
 * the individual headers directly:
 *
 * #include "kernel.h"
 * #include "xbox_memory_layout.h"
 * #include "d3d8_xbox.h"
 * #include "dsound_xbox.h"
 * #include "xinput_xbox.h"
 */

/* ── Global register state (defined in xbox_memory_layout.c) ── */

/* RECOMP_TLS is not optional here. The runtime defines these thread-local, and
 * a plain `extern` referencing a __declspec(thread) variable does not resolve
 * to the calling thread's copy -- it resolves to the image's TLS template. The
 * host side then writes g_esp somewhere the generated code never reads, so the
 * guest starts with every register at zero and faults immediately, having
 * apparently ignored the setup that visibly ran. */
extern RECOMP_TLS uint32_t g_eax, g_ecx, g_edx, g_esp;
extern RECOMP_TLS uint32_t g_ebx, g_esi, g_edi;
extern RECOMP_TLS uint32_t g_seh_ebp;
/* x87 and SSE state. Global for the same reason the volatile GPRs are: one
 * guest routine can lift to several C functions, so a value written in one
 * body is read in the next. Defined in xbox_memory_layout.c like the rest of
 * the register file. */
extern RECOMP_TLS double g_fp_stack[8];
extern RECOMP_TLS int g_fp_top;
extern RECOMP_TLS uint16_t g_fp_control_word;
extern RECOMP_TLS int g_fp_cmp;
extern RECOMP_TLS RecompXmm g_xmm0, g_xmm1, g_xmm2, g_xmm3;
extern RECOMP_TLS RecompXmm g_xmm4, g_xmm5, g_xmm6, g_xmm7;
extern ptrdiff_t g_xbox_mem_offset;

/* ── XBE Constants ─────────────────────────────────────────── */

#define CONKER_ENTRY_POINT   0x0042F0E9  /* XBE entry point VA */

/* The window's and message boxes' title (SPEC 9.2). */
#define APP_TITLE    L"Conker: Live & Recompiled"
#define APP_TITLE_A  "Conker: Live & Recompiled"

/* The toolkit's window (fb_present.c). */
extern void xbox_FramebufferWindowSetAppTitle(const wchar_t *title, int stats);

/* The toolkit's host check (host_info.c): Wine / Proton, Steam Deck. */
extern int xbox_HostIsWine(void);
extern void xbox_HostLogLine(void);

/* ── Game and save folders ─────────────────────────────────── */

static char s_game_dir[MAX_PATH];
static char s_save_dir[MAX_PATH];
static void old_copy_wait(void);        /* above main */
/* The game wrote its log into <save dir>\logs (open_log), so a player's report
 * holds this run; run.ps1 and other scripts capture it themselves. */
static int s_own_log;

/* settings.ini in the save folder (src/settings.c), and the F2 menu that
 * edits it (src/overlay.cpp). */
#include "disk_full.h"
#include "settings.h"
#include "voice_pitch.h"
#include "decensor.h"
#include "save_names.h"
#include "precompile.h"
#include "bug_report.h"
#include "edit_save.h"
#include "legacy_cp.h"      /* [CODEPAGE]: the PC's own code page (to-do 262) */
#include "cheats.h"
#include "audio_fx.h"
#include "speaker_test.h"
#include "room_reverb.h"
#include "tex_packs.h"
#include "berri_pack.h"
#include "first_setup.h"       /* to-do 320: the first-time setup */

/* The asset cache's features at start (caff_cache_start): "voice" = the lip
 * timelines for the Mouse / Bear voice in conversations (to-do 216), wanted
 * when the player unlocked either cheat, it is on, or the cheat menu is
 * unlocked (to-do 216 (a): the table is read only at start, and that player
 * can turn either on mid-session; a run that began without it kept every
 * conversation as recorded until a restart). --debug's blanket unlock alone
 * doesn't count: test runs on save copies would carve every start.
 * "pan" (Extras' Frying Pan, to-do 44), "milk" (the Milk Fix, to-do 45),
 * "pee" (the Pub Menu's peeing, to-do 296) and "sharp" (the sharper text and
 * buttons, to-do 53): always, so the options work without a restart (user
 * 2026-11-16: made at the first start whatever the options). */
static int cache_feature_on(const char *feature)
{
    if (!strcmp(feature, "pan") || !strcmp(feature, "milk") || !strcmp(feature, "pee")
        || !strcmp(feature, "sharp") || !strcmp(feature, "bat")
        || !strcmp(feature, "outfit")        /* to-do 59: any outfit in any level */
        || !strcmp(feature, "ctrlpic")       /* to-do 356: the Advanced menu's controller picture */
        || !strcmp(feature, "hudpic")        /* to-do 545: the HUD Colour screen's preview */
        || !strcmp(feature, "n64intro")      /* to-do 128: the N64 intro's missing pieces */
        || !strcmp(feature, "winner")        /* to-do 463: the results screen's winner as in class select */
        || !strcmp(feature, "maps")          /* to-do 444: the custom multiplayer map's packages */
        || !strcmp(feature, "weapon")        /* to-do 192: the Weapon Selector's kits */
        || !strcmp(feature, "hangover")      /* to-do 502: the Hangover cheat's walk */
        || !strcmp(feature, "pose"))         /* to-do 515: photo mode's poses from other levels */
        return 1;
    if (!strcmp(feature, "voice"))
        return cheat_unlocked_saved(CHEAT_MOUSE) || cheat_unlocked_saved(CHEAT_BEAR)
            || (cheats_active() & (CHEAT_BIT(CHEAT_MOUSE) | CHEAT_BIT(CHEAT_BEAR))) != 0
            || cheats_menu_unlocked();
    return 0;
}

extern void overlay_init(void);
extern void overlay_dump_settings(FILE *f);
extern void overlay_list_pads(FILE *f);
extern int pad_feed_run(void);

/* Laptops with two graphics chips (to-do 205): NVIDIA Optimus and AMD
 * switchable graphics drivers look for these two exports in the .exe and run
 * it on the fast chip; without them the game can land on the slow built-in
 * one. Windows' own per-app graphics setting still overrides them. The
 * weak-PC check (settings_first_start_preset) asks about the same chip. */
__declspec(dllexport) DWORD NvOptimusEnablement = 0x00000001;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;

/* ── Built-in defaults for the runtime switches ────────────── */

/* The switches Conker needs to run at all, which the toolkit leaves off for
 * other titles. Each becomes the default here, so a plain double-click runs
 * the game; the environment (run.ps1 -Env) still wins. Most of them are read
 * in the toolkit as "set at all?", where =0 would mean on, so an off word
 * (0, off, false, no) removes the variable instead: the runtime then sees
 * exactly the old unset state. Applied after settings.ini (which holds none
 * of these) and before anything reads them. */
static const struct { const char *name, *value; } s_defaults[] = {
    { "RECOMP_EXT_VMA",       "1" },
    { "RECOMP_AC97_READY",    "1" },
    { "RECOMP_APU_DSP_ACK",   "0x82AC8810" },  /* conker-notes: DSP doorbell; + the graphics pool's
                                                * extra (apply_builtin_defaults, to-do 59) */
    { "RECOMP_FB_WINDOW",     "1" },
    { "RECOMP_PB_EXEC",       "1" },
    { "RECOMP_VBLANK",        "1" },
    { "RECOMP_PGRAPH_SWM",    "1;5;C;D;E" },
    /* D3D's PGRAPH acknowledge is cleared by our override of its handler
     * (recomp_manual.c sub_005411D0), not a DR0 write breakpoint: =0 = the
     * breakpoint again (r-linux-proton.md R2). */
    { "RECOMP_PGRAPH_NO_DR0", "1" },
    { "RECOMP_TITLE_KEVENTS", "1" },
    { "RECOMP_USB",           "1" },
    { "RECOMP_FLIP_PACE",     "title" },
    { "RECOMP_GPU",           "d3d11" },
    { "RECOMP_VSH_GPU",       "1" },      /* vertex programs on the GPU */
    { "RECOMP_PAD_FOLLOW",    "1" },      /* last pad used is player 1 */
    { "RECOMP_IO_LATENCY_MS", "2" },      /* async reads pending 2 ms, as on disc */
    { "RECOMP_CUTOUT_DEPTH",  "1" },      /* barbed wire hides smoke behind it */
    { "RECOMP_VSH_PRECOMPILE", "1" },     /* shaders found in memory compiled early */
};

/* The graphics pool's extra bytes (recomp_manual.c, to-do 59): every
 * contiguous block after the pool sits that much higher, the DSP doorbell
 * too, so its built-in address moves with it. */
extern uint32_t conker_gfx_pool_extra_bytes(void);

static void apply_builtin_defaults(void)
{
    size_t i;
    char dsp_ack[16];

    snprintf(dsp_ack, sizeof dsp_ack, "0x%08X", 0x82AC8810u + conker_gfx_pool_extra_bytes());
    for (i = 0; i < sizeof(s_defaults) / sizeof(s_defaults[0]); i++) {
        const char *name = s_defaults[i].name;
        const char *def = !strcmp(name, "RECOMP_APU_DSP_ACK") ? dsp_ack : s_defaults[i].value;
        const char *v = getenv(name);
        if (!v) {
            _putenv_s(name, def);
        } else if (!strcmp(v, "0") || !_stricmp(v, "off")
                   || !_stricmp(v, "false") || !_stricmp(v, "no")) {
            fprintf(stderr, "[DEFAULTS] %s=%s: off\n", name, v);
            _putenv_s(name, "");    /* an empty value removes it */
        } else if (strcmp(v, def)) {
            fprintf(stderr, "[DEFAULTS] %s=%s from the environment "
                    "(built-in %s)\n", name, v, def);
        }
    }
}

/* A crash_dumps.txt beside conker.exe turns the crash dump on
 * (RECOMP_CRASH_DUMP=1): the friends' test zips hold one (package_release.ps1
 * -Draft -CrashDumps; user 2026-12-04, for the joiner's crash inside the shader
 * compiler, multiplayer progress item 50), a release never does, so a
 * player's game never writes a dump. The environment wins. */
static void crash_dump_marker(void)
{
    const char *e = getenv("RECOMP_CRASH_DUMP");
    char path[MAX_PATH], *slash;

    /* An empty value counts as unset: PowerShell 7 hands a child "X=" for an
     * emptied variable (dump_check.ps1, 2026-12-04). */
    if ((e && e[0]) || !GetModuleFileNameA(NULL, path, MAX_PATH))
        return;
    slash = strrchr(path, '\\');
    if (!slash)
        return;
    slash[1] = '\0';
    if (strcat_s(path, MAX_PATH, "crash_dumps.txt")
        || GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES)
        return;
    _putenv_s("RECOMP_CRASH_DUMP", "1");
    fprintf(stderr, "[CRASH] crash_dumps.txt beside conker.exe: a crash also writes a dump file\n");
}

/* The log of a run nobody captures (SPEC 9.2): stdout and stderr, which
 * the game and the runtime print everything to, go to
 * <save dir>\logs\conker_<date>_<time>.log, and the runtime's kernel log
 * next to it; the newest LOG_KEEP runs are kept. A run whose output is
 * already going somewhere (run.ps1, a console) is left alone. */
#define LOG_KEEP 5

static int cmp_names(const void *a, const void *b)
{
    return strcmp((const char *)a, (const char *)b);
}

static void prune_logs(const char *dir)
{
    static char names[64][MAX_PATH];
    char pattern[MAX_PATH], path[MAX_PATH * 2];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    int n = 0, i;

    sprintf_s(pattern, MAX_PATH, "%s\\conker_*.log", dir);
    h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do {
        if (!strstr(fd.cFileName, "_kernel.log") && n < 64)
            strcpy_s(names[n++], MAX_PATH, fd.cFileName);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    /* conker_<date>_<time>.log: name order is time order. */
    qsort(names, n, MAX_PATH, cmp_names);
    for (i = 0; i + LOG_KEEP <= n; i++) {        /* <=: room for this run's */
        char *dot;
        sprintf_s(path, sizeof path, "%s\\%s", dir, names[i]);
        DeleteFileA(path);
        dot = strrchr(path, '.');
        if (dot) {
            *dot = '\0';
            strcat_s(path, sizeof path, "_kernel.log");
            DeleteFileA(path);
        }
    }
}

static void open_log(void)
{
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    char dir[MAX_PATH], path[MAX_PATH], kpath[MAX_PATH];
    SYSTEMTIME t;
    FILE *f;

    /* Under Wine (Proton) stdout is the Unix one (Steam's output, a pipe or
     * a terminal), so it always looks valid: write our own log there anyway,
     * or a Linux player has no log to send (r-linux-proton.md R9). A script
     * that reads stdout itself sets RECOMP_LOG_STDOUT=1. */
#ifdef _WIN32
    if (out && out != INVALID_HANDLE_VALUE
        && GetFileType(out) != FILE_TYPE_UNKNOWN
        && (!xbox_HostIsWine() || getenv("RECOMP_LOG_STDOUT")))
        return;
#else
    /* Native Linux: as under Wine, for the same reason (started by Steam,
     * stdout is its pipe; N3.11: a crash names this log's folder). */
    if (out && out != INVALID_HANDLE_VALUE
        && GetFileType(out) != FILE_TYPE_UNKNOWN
        && getenv("RECOMP_LOG_STDOUT"))
        return;
#endif
    s_own_log = 1;
    sprintf_s(dir, MAX_PATH, "%s\\logs", s_save_dir);
    SHCreateDirectoryExA(NULL, dir, NULL);
    prune_logs(dir);
    GetLocalTime(&t);
    sprintf_s(path, MAX_PATH, "%s\\conker_%04u%02u%02u_%02u%02u%02u.log", dir,
              t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    /* freopen, not freopen_s: the _s one opens the file unshared, so nobody
     * could read this run's log while the game runs (Report Bug's zip, to-do
     * 12b, a tester's editor); freopen lets others read and write. */
#pragma warning(suppress: 4996)
    f = freopen(path, "w", stdout);
    if (!f)
        return;
    /* A windowed .exe starts with no stderr descriptor (_fileno = -2), and
     * _dup2 needs a real one to point at the log: open stderr on NUL first,
     * or every stderr line (settings, [CRASH], most diagnostics) is lost
     * (to-do 111). */
    if (_fileno(stderr) < 0) {
        FILE *e;
        if (freopen_s(&e, "NUL", "w", stderr) || !e)
            return;
    }
    if (_dup2(_fileno(stdout), _fileno(stderr)) != 0)
        fprintf(stdout, "[LOG] stderr not captured: _dup2 failed\n");
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
    SetStdHandle(STD_OUTPUT_HANDLE, (HANDLE)_get_osfhandle(_fileno(stdout)));
    SetStdHandle(STD_ERROR_HANDLE, (HANDLE)_get_osfhandle(_fileno(stderr)));
    if (!getenv("XBOX_KERNEL_LOG")) {
        strcpy_s(kpath, MAX_PATH, path);
        kpath[strlen(kpath) - 4] = '\0';                   /* ".log" */
        strcat_s(kpath, MAX_PATH, "_kernel.log");
#ifndef _WIN32
        /* The toolkit opens it with plain fopen: '/' only (a '\' made a
         * file named "<save>\logs\..._kernel.log" in the working folder). */
        for (char *c = kpath; *c; c++)
            if (*c == '\\')
                *c = '/';
#endif
        _putenv_s("XBOX_KERNEL_LOG", kpath);
    }
#ifndef _WIN32
    /* DXVK writes conker_d3d11.log and conker_dxgi.log into the working
     * folder unless DXVK_LOG_PATH says where: the program's folder when the
     * launcher starts the game (session 12). In logs/dxvk/, not logs/: there
     * they would pass for run logs (conker_*.log: prune_logs, Report Bug). */
    if (!getenv("DXVK_LOG_PATH")) {
        char d[MAX_PATH];
        snprintf(d, sizeof d, "%s/dxvk", dir);
        for (char *c = d; *c; c++)
            if (*c == '\\')
                *c = '/';
        SHCreateDirectoryExA(NULL, d, NULL);
        setenv("DXVK_LOG_PATH", d, 0);
    }
#endif
}

/* The save folder without --save-dir (SPEC 9.1, user files): "userdata"
 * next to the .exe, or %LOCALAPPDATA%\conker-lr-recomp when
 * user_files_in_appdata.txt sits next to the .exe (the launcher's choice),
 * when the folder can't be written (Program Files), or when it doesn't exist
 * yet while the AppData one holds an older version's files: the launcher
 * moves those in at its next start, and until then the game keeps using
 * them. The launcher always passes --save-dir, so these rules only matter
 * for a double-clicked conker.exe. */
#ifndef _WIN32
/* Native Linux (N3.13; user 2026-11-22: "userdata next to the binary + XDG
 * fallback"): the same rules with Linux's places: <binary's folder>/userdata
 * when it can be written and user_files_in_appdata.txt is not there, else
 * $XDG_DATA_HOME/conker-lr-recomp (~/.local/share/conker-lr-recomp), which
 * also wins while userdata/ does not exist yet and that one holds an older
 * version's files. '/' paths: GetModuleFileNameA gives them here.
 * The AppImage (to-do 346): its data folder stands in for the binary's
 * folder (data_dir.h); when that is the XDG folder itself (the folder beside
 * the .AppImage couldn't be written), the user files go right in it, as the
 * launcher keeps them (UserFiles.CheckWritable). */
static void default_save_dir(char *out)
{
    char exe[MAX_PATH], path[MAX_PATH], xdg_dir[MAX_PATH], *slash;
    const char *xdg = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
    const char *data = conker_data_dir();
    int use_xdg;
    HANDLE h;

    if (xdg && xdg[0] == '/')
        snprintf(xdg_dir, MAX_PATH, "%s/conker-lr-recomp", xdg);
    else
        snprintf(xdg_dir, MAX_PATH, "%s/.local/share/conker-lr-recomp",
                 home && home[0] ? home : ".");
    if (data && !strcmp(data, xdg_dir)) {
        SHCreateDirectoryExA(NULL, xdg_dir, NULL);
        strcpy_s(out, MAX_PATH, xdg_dir);
        return;
    }
    if (data) {
        snprintf(exe, MAX_PATH, "%s", data);
    } else {
        GetModuleFileNameA(NULL, exe, MAX_PATH);
        slash = strrchr(exe, '/');
        if (slash)
            *slash = '\0';
    }
    snprintf(out, MAX_PATH, "%s/userdata", exe);

    snprintf(path, MAX_PATH, "%s/user_files_in_appdata.txt", exe);
    use_xdg = GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
    if (!use_xdg && GetFileAttributesA(out) == INVALID_FILE_ATTRIBUTES) {
        char ini[MAX_PATH], udata[MAX_PATH];
        snprintf(ini, MAX_PATH, "%s/settings.ini", xdg_dir);
        snprintf(udata, MAX_PATH, "%s/UserData", xdg_dir);
        use_xdg = GetFileAttributesA(ini) != INVALID_FILE_ATTRIBUTES
                  || GetFileAttributesA(udata) != INVALID_FILE_ATTRIBUTES;
    }
    if (!use_xdg) {
        CreateDirectoryA(out, NULL);
        snprintf(path, MAX_PATH, "%s/write_test.tmp", out);
        h = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_DELETE_ON_CLOSE, NULL);
        if (h != INVALID_HANDLE_VALUE) {
            CloseHandle(h);
            return;
        }
    }
    SHCreateDirectoryExA(NULL, xdg_dir, NULL);
    strcpy_s(out, MAX_PATH, xdg_dir);
}
#else
static void default_save_dir(char *out)
{
    char exe[MAX_PATH], path[MAX_PATH], appdata_dir[MAX_PATH], *slash;
    const char *appdata = getenv("LOCALAPPDATA");
    BOOL use_appdata;
    HANDLE h;

    /* Our own folder rather than the runtime's shared default
     * (%LOCALAPPDATA%\xboxrecomp), so saves and partition images from
     * other recompiled games never mix with Conker's. */
    sprintf_s(appdata_dir, MAX_PATH, "%s\\conker-lr-recomp",
              appdata ? appdata : ".");
    GetModuleFileNameA(NULL, exe, MAX_PATH);
    slash = strrchr(exe, '\\');
    if (slash)
        *slash = '\0';
    sprintf_s(out, MAX_PATH, "%s\\userdata", exe);

    sprintf_s(path, MAX_PATH, "%s\\user_files_in_appdata.txt", exe);
    use_appdata = GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
    if (!use_appdata && GetFileAttributesA(out) == INVALID_FILE_ATTRIBUTES) {
        char ini[MAX_PATH], udata[MAX_PATH];
        sprintf_s(ini, MAX_PATH, "%s\\settings.ini", appdata_dir);
        sprintf_s(udata, MAX_PATH, "%s\\UserData", appdata_dir);
        use_appdata = GetFileAttributesA(ini) != INVALID_FILE_ATTRIBUTES
                      || GetFileAttributesA(udata) != INVALID_FILE_ATTRIBUTES;
    }
    if (!use_appdata) {
        /* Writable? A probe file, as a folder's read-only flag says nothing. */
        CreateDirectoryA(out, NULL);
        sprintf_s(path, MAX_PATH, "%s\\write_test.tmp", out);
        h = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                        FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE,
                        NULL);
        if (h != INVALID_HANDLE_VALUE) {
            CloseHandle(h);
            return;
        }
    }
    strcpy_s(out, MAX_PATH, appdata_dir);
}
#endif

/* conker.exe --bug-report [--save-dir <folder>] [--desc-file <file>]
 * [--shot <png>] [--no-saves] (to-do 12, SPEC 9.2): the launcher's Report
 * Bug button. Writes the report zip (bug_report.c) and prints its path on
 * stdout; a reason on stderr and exit code 1 when it fails. Before
 * parse_args on purpose: open_log there would start a new log and delete
 * the oldest one the report is meant to hold. */
static int bug_report_cmd(int argc, char **argv)
{
    char save[MAX_PATH], zip[MAX_PATH * 2];
    const char *desc_file = NULL;
    char *desc = NULL;
    BugReport r;
    int i, rc, window = 0;

    memset(&r, 0, sizeof r);
    r.include_saves = 1;
    r.origin = "from the launcher";
    save[0] = '\0';
    for (i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "--save-dir") && i + 1 < argc) {
            strcpy_s(save, MAX_PATH, argv[++i]);
        } else if (!strcmp(argv[i], "--desc-file") && i + 1 < argc) {
            desc_file = argv[++i];
        } else if (!strcmp(argv[i], "--shot") && i + 1 < argc) {
            r.shot_png = argv[++i];
        } else if (!strcmp(argv[i], "--no-saves")) {
            r.include_saves = 0;
        } else if (!strcmp(argv[i], "--crash")) {
            window = BUG_WINDOW_CRASH;
        } else if (!strcmp(argv[i], "--freeze")) {
            window = BUG_WINDOW_FREEZE;
#ifndef _WIN32
        } else if (!strcmp(argv[i], "--after-crash")) {
            /* Native Linux (N3.11 step 2): the launcher's pop-up that the
             * crash child opened (src/compat/bug_report_posix.c). */
            r.origin = "after a crash";
        } else if (!strcmp(argv[i], "--after-freeze")) {
            /* The same for a freeze (session 13). */
            r.origin = "in a freeze";
#endif
        } else {
            fprintf(stderr, "Unknown or incomplete argument: %s\n"
                    "Usage: conker --bug-report [--save-dir <folder>] "
                    "[--desc-file <file>] [--shot <png>] [--no-saves] "
                    "[--crash | --freeze]\n",
                    argv[i]);
            return 2;
        }
    }
    if (!save[0])
        default_save_dir(save);
    if (window)
        return bug_report_window(save, window);
    r.save_dir = save;
    if (desc_file) {
        /* UTF-8 text, at most 64 KB; a BOM is dropped. */
        FILE *f;
        if (fopen_s(&f, desc_file, "rb") == 0 && f) {
            desc = (char *)calloc(65537, 1);
            if (desc) {
                size_t n = fread(desc, 1, 65536, f);
                desc[n] = '\0';
            }
            fclose(f);
        }
        if (desc && !strncmp(desc, "\xEF\xBB\xBF", 3))
            memmove(desc, desc + 3, strlen(desc + 3) + 1);
        r.description = desc;
    }
    rc = bug_report_write(&r, zip, sizeof zip);
    if (rc) {
        free(desc);
        fprintf(stderr, "Report Bug: %s\n", zip);
        return 1;
    }
    /* For the launcher, UTF-8 and as is (no CRLF for LF): the zip's path, the
     * prefilled issue page, then the rest is the issue's text. */
    {
        WCHAR wide[MAX_PATH * 2];       /* UTF-16 (16-bit on Linux too) */
        char utf8[MAX_PATH * 6];
        char *url = NULL, *text = NULL;

        _setmode(_fileno(stdout), _O_BINARY);
        if (MultiByteToWideChar(CP_ACP, 0, zip, -1, wide, MAX_PATH * 2) > 0
            && WideCharToMultiByte(CP_UTF8, 0, wide, -1, utf8, sizeof utf8, NULL,
                                   NULL) > 0)
            printf("%s\n", utf8);
        else
            printf("%s\n", zip);
        if (bug_report_issue(desc, zip, &url, &text) == 0)
            printf("%s\n%s", url, text);
        free(url);
        free(text);
    }
    free(desc);
    return 0;
}

/* The language (settings.ini language, RECOMP_LANGUAGE; the toolkit answers
 * the game's XGetLanguage with it) needs its text on the disc, in
 * dvddata\aid\text\<Language>: the PAL disc has all six. Without it the game
 * would have no menus, so English instead. */
static void check_language(void)
{
    static const char *const folders[] = { "English", "Japanese", "German",
                                           "French", "Spanish", "Italian" };
    const char *lang = getenv("RECOMP_LANGUAGE");
    char dir[MAX_PATH];
    int i, id = 0;

    if (!lang || !*lang)
        return;
    for (i = 0; i < 6; i++)
        if (!_stricmp(lang, folders[i]))
            id = i + 1;
    if (!id)
        id = atoi(lang);
    if (id < 1 || id > 6) {
        fprintf(stderr, "[LANGUAGE] %s is not one of Conker's: English\n", lang);
        _putenv_s("RECOMP_LANGUAGE", "");
        return;
    }
    sprintf_s(dir, MAX_PATH, "%s\\dvddata\\aid\\text\\%s", s_game_dir,
              folders[id - 1]);
    if (GetFileAttributesA(dir) == INVALID_FILE_ATTRIBUTES) {
        fprintf(stderr, "[LANGUAGE] no %s text on this disc: English\n",
                folders[id - 1]);
        _putenv_s("RECOMP_LANGUAGE", "");
        return;
    }
    fprintf(stderr, "[LANGUAGE] %s\n", folders[id - 1]);
}

/* A folder name too long for the game's buffers: said in a box, not a crash. */
static BOOL path_too_long(const char *what, const char *dir)
{
    char msg[MAX_PATH * 3 + 200];

    /* Room for "\settings.ini", "\default.xbe" and the like after it. */
    if (!dir || strlen(dir) < MAX_PATH - 40)
        return FALSE;
    sprintf_s(msg, sizeof msg, "The %s folder's path is too long for the game "
              "(%u bytes as UTF-8, at most %u):\n\n%s\n\nPlease use a folder "
              "with a shorter path.", what, (unsigned)strlen(dir),
              (unsigned)(MAX_PATH - 41), dir);
    fprintf(stderr, "%s\n", msg);
    MessageBoxA(NULL, msg, APP_TITLE_A, MB_ICONERROR);
    return TRUE;
}

/* Fill s_game_dir and s_save_dir from the command line, falling back to the
 * defaults described at the top of this file. settings.ini is read in
 * between: it lives in the save folder, and its game_dir comes after
 * --game-dir but before the built-in default. Returns FALSE on a bad
 * argument. */
static BOOL parse_args(int argc, char **argv)
{
    const char *game_dir = NULL, *save_dir = NULL;
    int i;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--game-dir") == 0 && i + 1 < argc) {
            game_dir = argv[++i];
        } else if (strcmp(argv[i], "--save-dir") == 0 && i + 1 < argc) {
            save_dir = argv[++i];
        } else if (strcmp(argv[i], "--debug") == 0) {
            settings_set_debug(1);
        } else if (strcmp(argv[i], "--precompile-shaders") == 0) {
            precompile_enable();
        } else if (strcmp(argv[i], "--quick-match") == 0) {
            /* QUICK MATCH is out for 1.0.0 (to-do 240; the user 2026-12-06: "Remove Quick
             * Match. We can re-implement it when we get the server browser working"): an
             * older launcher's is ignored rather than refused (the game would not start). */
            fprintf(stderr, "[QUICK] --quick-match is no longer used (to-do 240): ignored\n");
        } else if (strcmp(argv[i], "--net-port") == 0 && i + 1 < argc
                   && atoi(argv[i + 1]) > 0 && atoi(argv[i + 1]) < 65536) {
            /* System Link's UDP port (MP-2, net_xnet.c): beats settings.ini's
             * system_link_port and the environment. */
            _putenv_s("RECOMP_NET_PORT", argv[++i]);
        } else if (strcmp(argv[i], "--join") == 0 && i + 1 < argc) {
            /* Join by address (MP-4, net_xnet.c): beats system_link_join. */
            _putenv_s("RECOMP_NET_JOIN", argv[++i]);
        } else {
            fprintf(stderr, "Unknown or incomplete argument: %s\n"
                    "Usage: conker [--game-dir <folder>] "
                    "[--save-dir <folder>] [--debug] "
                    "[--precompile-shaders] [--net-port <port>] "
                    "[--join <address>[:port]]\n", argv[i]);
            return FALSE;
        }
    }
    /* UTF-8 takes up to 3 bytes a letter (to-do 262): a long Japanese path
     * can pass MAX_PATH bytes, which strcpy_s would stop the game for. */
    if (path_too_long("save", save_dir) || path_too_long("game", game_dir))
        return FALSE;

    if (save_dir) {
        strcpy_s(s_save_dir, MAX_PATH, save_dir);
    } else {
        default_save_dir(s_save_dir);
    }
    open_log();
    /* To-do 262: folder names with any letters need the manifest's UTF-8
     * code page (src/conker.manifest; Windows 10 1903+). */
    if (GetACP() == CP_UTF8)
        fprintf(stderr, "[CODEPAGE] UTF-8 (the PC's own: %u)\n",
                conker_legacy_cp());
    else
        fprintf(stderr, "[CODEPAGE] %u: Windows older than 10 1903 ignores the "
                "UTF-8 manifest; folder names only in this code page\n",
                GetACP());

    /* Sets the runtime switches it holds, so before anything reads one. */
    settings_load(s_save_dir);
    apply_builtin_defaults();
    crash_dump_marker();
    audio_fx_init();   /* to-do 50: Processing for the APU's first frame */
    room_reverb_init();   /* to-do 232 */
    {
        /* Compiled vertex-program shaders kept between runs (the toolkit's
         * nv2a_vsh_gpu.c), in the save folder: a program then compiles once
         * per machine, not once per run. The environment wins; an off word
         * turns it off. */
        const char *v = getenv("RECOMP_VSH_GPU_CACHE");
        if (!v) {
            char dir[MAX_PATH];
            sprintf_s(dir, MAX_PATH, "%s\\shader_cache", s_save_dir);
            _putenv_s("RECOMP_VSH_GPU_CACHE", dir);
        } else if (!strcmp(v, "0") || !_stricmp(v, "off")
                   || !_stricmp(v, "false") || !_stricmp(v, "no")) {
            fprintf(stderr, "[DEFAULTS] RECOMP_VSH_GPU_CACHE=%s: off\n", v);
            _putenv_s("RECOMP_VSH_GPU_CACHE", "");
        }
        /* --precompile-shaders: its result file goes beside the cache. */
        precompile_set_cache_dir(getenv("RECOMP_VSH_GPU_CACHE"));
    }
    {
        /* Replacement textures (the toolkit's tex_replace.h), PNGs named
         * after the texture's hash, in a "textures" folder next to the .exe:
         * the "Live & Recompiled" title logo. Same rules as above. */
        const char *v = getenv("RECOMP_TEX_REPLACE");
        if (!v) {
#ifdef _WIN32
            WCHAR exe[MAX_PATH], *slash;
            char dir[MAX_PATH * 3];     /* UTF-8, as the toolkit reads it */
            GetModuleFileNameW(NULL, exe, MAX_PATH);
            slash = wcsrchr(exe, L'\\');
            if (slash)
                *slash = L'\0';
            wcscat_s(exe, MAX_PATH, L"\\textures");
            WideCharToMultiByte(CP_UTF8, 0, exe, -1, dir, sizeof dir, NULL,
                                NULL);
#else
            char dir[MAX_PATH * 3], *slash;     /* the binary's folder, UTF-8 */
            GetModuleFileNameA(NULL, dir, MAX_PATH * 2);
            slash = strrchr(dir, '/');
            if (slash)
                *slash = '\0';
            strcat_s(dir, sizeof dir, "/textures");
#endif
            _putenv_s("RECOMP_TEX_REPLACE", dir);
        } else if (!strcmp(v, "0") || !_stricmp(v, "off")
                   || !_stricmp(v, "false") || !_stricmp(v, "no")) {
            fprintf(stderr, "[DEFAULTS] RECOMP_TEX_REPLACE=%s: off\n", v);
            _putenv_s("RECOMP_TEX_REPLACE", "");
        }
    }
    if (!game_dir)
        game_dir = settings_game_dir();

    if (game_dir) {
        strcpy_s(s_game_dir, MAX_PATH, game_dir);
    } else {
        /* "game" next to the .exe, not the current directory, so the .exe
         * can be started from anywhere. */
        char exe[MAX_PATH], *slash;
        GetModuleFileNameA(NULL, exe, MAX_PATH);
        slash = strrchr(exe, '\\');
#ifndef _WIN32
        if (!slash)                     /* Linux: the path has '/' (N3.12) */
            slash = strrchr(exe, '/');
#endif
        if (slash)
            *slash = '\0';
#ifdef _WIN32
        sprintf_s(s_game_dir, MAX_PATH, "%s\\game", exe);
#else
        /* The AppImage: game/ in its data folder (data_dir.h, to-do 346). */
        if (conker_data_dir())
            snprintf(exe, MAX_PATH, "%s", conker_data_dir());
        /* Linux: a '\' would be part of the folder's name, and the kernel's
         * file paths join the guest path onto this one as it is: Play and
         * Precompile (no --game-dir) found nothing (the Deck, session 12). */
        sprintf_s(s_game_dir, MAX_PATH, "%s/game", exe);
#endif
    }

    /* A trailing separator would double up when default.xbe is joined on. */
    {
        size_t n = strlen(s_game_dir);
        while (n > 1 && (s_game_dir[n - 1] == '\\' || s_game_dir[n - 1] == '/'))
            s_game_dir[--n] = '\0';
    }
    check_language();
    return TRUE;
}

/* ── Forward declarations ──────────────────────────────────── */

static BOOL load_xbe(const char *path, void **out_data, size_t *out_size);
static BOOL xbe_supported(const void *xbe, size_t size, int quiet);

/* Recompiled entry point (generated by recomp pipeline) */
extern void xbe_entry_point(void);

/* ── VEH crash handler ─────────────────────────────────────── */

/*
 * Vectored Exception Handler for crash diagnostics.
 *
 * When the recompiled game hits an access violation, this handler prints
 * the faulting address, all Xbox register values, and a native stack trace.
 * This is your primary debugging tool during bring-up.
 *
 * Customize this for your game:
 *   - Add game-specific address checks (GPU register probes, etc.)
 *   - Add dumps of game-specific globals (heap handles, state flags)
 *   - Add SEH simulation if your game uses __try/__except
 */
/* Name the guest function a fault happened in, and recover the call chain.
 *
 * Recompiled code faults as ordinary native code, so the exception record
 * carries a host RIP and nothing else -- there is no guest program counter to
 * report, and the host address changes every build. Two things recover the
 * guest view:
 *
 *   - every generated function is a real symbol in the image (sub_005A03C0
 *     and so on), so the linker's PDB already maps host address back to guest
 *     function. dbghelp turns an anonymous RIP into that name.
 *
 *   - every lifted call pushes its guest return address onto the guest stack
 *     before jumping, so the stack still holds the chain. Scanning up from esp
 *     for values inside the code sections recovers it.
 *
 * ponytail: the stack scan is a scan, not a frame walk -- these are FPO frames
 * with no reliable ebp chain, so there is nothing to walk. It over-reports,
 * since addresses from returned-from calls linger below esp, but naming the
 * guest function is the whole question at a fault.
 *
 * Requires linking dbghelp and keeping the .pdb beside the .exe.
 */
static void print_guest_context(void *rip)
{
#ifdef _WIN32
    /* SYMBOL_INFO is variable-length: the name is written past the struct, so
     * it must be over-allocated with MaxNameLen set to the slack. */
    char buf[sizeof(SYMBOL_INFO) + 256];
    SYMBOL_INFO *sym = (SYMBOL_INFO *)buf;
    DWORD64 disp = 0;

    memset(buf, 0, sizeof(buf));
    sym->SizeOfStruct = sizeof(SYMBOL_INFO);
    sym->MaxNameLen = 255;
    if (SymFromAddr(GetCurrentProcess(), (DWORD64)(uintptr_t)rip, &disp, sym))
        fprintf(stderr, "  in %s+0x%llX\n",
                sym->Name, (unsigned long long)disp);
#else
    /* POSIX: the dynamic symbol table names exported functions; generated
     * code is static, so this is a hint at best (stackwalk.py has the rest). */
    Dl_info di;
    if (dladdr(rip, &di) && di.dli_sname)
        fprintf(stderr, "  in %s+0x%llX\n", di.dli_sname,
                (unsigned long long)((char *)rip - (char *)di.dli_saddr));
#endif

    if (g_xbox_mem_offset && g_esp) {
        const uint32_t *sp =
            (const uint32_t *)((uintptr_t)g_xbox_mem_offset + g_esp);
        int shown = 0, i;
        fprintf(stderr, "  guest stack (return addresses, innermost first):\n");
        for (i = 0; i < 256 && shown < 24; i++) {
            uint32_t v = sp[i];
            if (v > g_xbox_code_lo && v < g_xbox_code_hi) {
                fprintf(stderr, "    [esp+%-4d] 0x%08X\n", i * 4, v);
                shown++;
            }
        }
        /* When the frame is gone, say so, and fall back on what is left.
         *
         * A fault inside a block copy leaves no return address in range: the
         * copy is a host memmove and its caller's frame is further up than
         * this reaches. Worse, a copy that ran past its buffer overwrites the
         * stack itself, so the list comes out empty exactly when it is most
         * needed -- and an empty list under a promising heading reads like
         * "nothing to see" rather than "the evidence is destroyed". */
        if (!shown)
            fprintf(stderr, "    (no return addresses in range)\n");

        /* Everything below only pays for itself when the scan came back
         * empty. A crash where the chain was recovered already says what
         * happened, and burying that under another twenty lines makes the
         * common report worse to read. */
        if (!shown) {
            uint32_t k;

            /* The indirect-call history, which the stack cannot overwrite.
             * recomp_manual.c prints this too, but only from
             * recomp_icall_fail_log -- a page fault inside a block copy
             * never reaches that path, and this is the same information by
             * the route the fault actually took.
             *
             * Declared here rather than included: main.c does not pull in
             * recomp_types.h, and recomp_manual.c spells it the same way. */
            extern volatile uint32_t g_icall_trace[16];
            extern volatile uint32_t g_icall_trace_idx;

            fprintf(stderr, "  recent ICALL targets:");
            for (k = 0; k < 16; k++)
                fprintf(stderr, " %08X",
                        g_icall_trace[(g_icall_trace_idx + k) & 15]);
            fprintf(stderr, "\n");

            /* The frame unfiltered. The pointers and lengths handed to
             * whatever faulted live here and look nothing like code, so the
             * filter above drops exactly what is wanted. On the crash this
             * was written for, one of these words was the end of the mapped
             * RAM mirror -- which is what identified the fault as a copy
             * running off its buffer rather than a stray pointer. */
            for (i = 0; i < 20; i++)
                fprintf(stderr, "    raw[esp+%-4d] 0x%08X\n", i * 4, sp[i]);
        }
    }
}

/* The emulated APU.
 *
 * Two entry points that had no callers anywhere in the tree. apu_mmio_hook.c
 * documents apu_hook_handle_mmio as "called from VEH in main.c" and no main.c
 * called it; apu_decode_and_handle's first line is `if (!g_apu_state) return
 * false` and nothing assigned g_apu_state. So with RECOMP_AC97_READY set the
 * APU's registers were unmapped to be trapped, and every trap was then
 * declined and surfaced as an access violation on the first register
 * DirectSound touched.
 *
 * Declared rather than included so this does not depend on src/apu being on
 * the include path. */
typedef struct MCPXAPUState MCPXAPUState;
extern MCPXAPUState *mcpx_apu_init_standalone(uint8_t *ram_ptr);
extern MCPXAPUState *g_apu_state;
extern bool apu_hook_handle_mmio(PCONTEXT ctx, uintptr_t fault_addr,
                                 uint32_t fault_xbox_va, int is_write);

/* The emulated USB host controllers (xboxrecomp/src/usb/ohci.h), the same
 * situation as the APU: XAPI is linked into the game and drives the OHCI
 * registers itself, so the pad exists only if xbox_OhciInit runs and the VEH
 * hands it the faults. Both do nothing unless RECOMP_USB is set. */
extern void xbox_OhciInit(void);
extern int  xbox_OhciOwnsAddress(uint32_t xbox_va);
extern int  xbox_OhciHandleMmio(void *ctx, uint32_t xbox_va);

/* The trapped span, matching what MemoryLayoutInit unmaps: the APU's own
 * 512 KB, not the whole MCPX aperture. AC'97 above it stays plain memory,
 * which is what the codec-ready bit needs. */
#define APU_TRAP_BASE 0xFE800000u
#define APU_TRAP_END  0xFE880000u

/* The guest registers (g_eax ...) are thread-local. A thread that is ending
 * has no TLS block any more: Wine frees it before the heap's thread-detach,
 * and a fault there (Proton, the photo writer's exit) made this handler fault
 * reading g_eax, run again for that fault, and so on (423 [CRASH] lines, then
 * a stack overflow on a thread holding the process heap's lock: the whole game
 * froze). So: no register dump without TLS, and a fault inside a report ends
 * the process instead of reporting itself. */
#ifdef _WIN32
extern unsigned long _tls_index;            /* this module's TLS slot (CRT) */
#endif
static volatile LONG s_veh_reporting;       /* thread id writing a report */

#ifndef _WIN32
/* Native Linux: where a crash was, in a form another run can use. The program
 * and its libraries load at a new address each run, so a bare RIP names
 * nothing; module+offset does (`addr2line -fe conker 0x<offset>` or
 * `nm -n conker` on the same build, a library's offset on that library).
 * Then the thread's name (DXVK's, SDL's and PipeWire's threads name
 * themselves; the game's are "conker") and the frames as the unwinder finds
 * them through the signal frame. Below the first, frames are return
 * addresses: the call is just before. Before session 13 this printed
 * Windows' image range only, so nothing at all. */
static void posix_print_where(const char *label, uintptr_t a)
{
    Dl_info di;
    const char *mod = NULL;

    if (!dladdr((void *)a, &di) || !di.dli_fbase) {
        fprintf(stderr, "%s0x%llX (in no module)\n", label,
                (unsigned long long)a);
        return;
    }
    if (di.dli_fname && *di.dli_fname) {
        mod = strrchr(di.dli_fname, '/');
        mod = mod ? mod + 1 : di.dli_fname;
    }
    fprintf(stderr, "%s%s+0x%llX", label, mod && *mod ? mod : "conker",
            (unsigned long long)(a - (uintptr_t)di.dli_fbase));
    if (di.dli_sname && di.dli_saddr)
        fprintf(stderr, " (%s+0x%llX)", di.dli_sname,
                (unsigned long long)(a - (uintptr_t)di.dli_saddr));
    fputc('\n', stderr);
}

static void posix_crash_where(uintptr_t rip)
{
    char name[17] = "";
    void *f[40];
    int n, i, from = -1;

    prctl(PR_GET_NAME, name, 0, 0, 0);
    fprintf(stderr, "  thread \"%s\"\n", name);
    posix_print_where("  at ", rip);
    /* backtrace() was loaded at start-up (main), so this allocates nothing. */
    n = backtrace(f, 40);
    /* The handler's own frames come first (this one, veh_handler, the
     * toolkit's veh_signal, the signal return): start at the crashed one. */
    for (i = 0; i < n; i++)
        if ((uintptr_t)f[i] == rip) {
            from = i;
            break;
        }
    fprintf(stderr, "  native frames (innermost first%s):\n",
            from < 0 ? "; the crash handler's own included" : "");
    for (i = from < 0 ? 0 : from; i < n; i++) {
        char label[24];
        snprintf(label, sizeof label, "    [%d] ", i - (from < 0 ? 0 : from));
        posix_print_where(label, (uintptr_t)f[i]);
    }
}
#endif

static bool veh_thread_storage_ok(void)
{
#ifdef _WIN32
    void **slots = (void **)__readgsqword(0x58);   /* TEB ThreadLocalStoragePointer */
    return slots && slots[_tls_index];
#else
    /* POSIX: a thread's TLS block exists before its first instruction (the
     * executable's static TLS); the Wine thread-end case does not arise. */
    return true;
#endif
}

#ifdef _WIN32   /* to-do 390: Windows' crash report only (Linux: posix_crash_where above) */
/* One native code address for a crash report: printed as module+offset (and
 * its symbol when dbghelp has one) when it points into executable memory of a
 * loaded module; returns 1 then. slot < 0 = the faulting RIP itself. */
static int print_native_addr(int slot, uintptr_t v)
{
    MEMORY_BASIC_INFORMATION mbi;
    HMODULE m = NULL;
    char path[MAX_PATH], buf[sizeof(SYMBOL_INFO) + 128];
    SYMBOL_INFO *sym = (SYMBOL_INFO *)buf;
    DWORD64 disp = 0;
    const char *name;

    if (v < 0x10000u || !VirtualQuery((void *)v, &mbi, sizeof mbi)
            || !(mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE
                                | PAGE_EXECUTE_WRITECOPY))
            || !GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
                                   | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)v, &m)
            || !m)
        return 0;
    if (!GetModuleFileNameA(m, path, sizeof path))
        strcpy_s(path, sizeof path, "?");
    name = strrchr(path, '\\');
    name = name ? name + 1 : path;
    if (slot < 0)
        fprintf(stderr, "    [rip] ");
    else
        fprintf(stderr, "    [%3d] ", slot);
    memset(buf, 0, sizeof buf);
    sym->SizeOfStruct = sizeof(SYMBOL_INFO);
    sym->MaxNameLen = 127;
    if (SymFromAddr(GetCurrentProcess(), (DWORD64)v, &disp, sym))
        fprintf(stderr, "%s+0x%llX (%s+0x%llX)\n", name, (unsigned long long)(v - (uintptr_t)m),
                sym->Name, (unsigned long long)disp);
    else
        fprintf(stderr, "%s+0x%llX\n", name, (unsigned long long)(v - (uintptr_t)m));
    return 1;
}

/* The faulting thread's name, if it was given one (SetThreadDescription;
 * Windows 10 1607+, looked up so older systems and Wine still start). */
static void print_thread_name(void)
{
    typedef HRESULT (WINAPI *GetDesc)(HANDLE, PWSTR *);
    static GetDesc get = (GetDesc)-1;
    PWSTR w = NULL;

    if (get == (GetDesc)-1)
        get = (GetDesc)(void *)GetProcAddress(GetModuleHandleA("kernel32.dll"),
                                               "GetThreadDescription");
    if (get && SUCCEEDED(get(GetCurrentThread(), &w)) && w) {
        if (w[0])
            fprintf(stderr, "  thread name: %ls\n", w);
        LocalFree(w);
    }
}
#endif

static LONG CALLBACK veh_handler(PEXCEPTION_POINTERS ep)
{
    if (ep->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION) {
        uintptr_t fault_addr = ep->ExceptionRecord->ExceptionInformation[1];
        /* The guest address: the base moves (another offset under Proton,
         * RECOMP_MEM_BASE), so every range check is on this, not the host's. */
        uint32_t fault_va = (uint32_t)(fault_addr - (uintptr_t)g_xbox_mem_offset);

        /*
         * GPU register probe at 0xFD000000 range.
         * Some games probe NV2A registers directly. On real hardware this
         * returns GPU state; here we just skip the instruction.
         * TODO: Implement mini x86-64 decoder for instruction skipping,
         * or connect to the xbox_nv2a library for proper handling.
         */
        if (fault_va >= 0xFD000000 && fault_va < 0xFE000000) {
            return EXCEPTION_CONTINUE_SEARCH;
        }

        /* APU registers -> the emulated APU.
         *
         * The other half of RECOMP_AC97_READY: reporting the codec ready is
         * what lets DirectSoundCreate past its first gate, and from there it
         * drives the APU directly, so the registers have to fault to be seen.
         * "Handled" means the access was decoded and the instruction stepped
         * over, so execution resumes instead of unwinding. */
        {
            uint32_t xbox_va =
                (uint32_t)(fault_addr - (uintptr_t)g_xbox_mem_offset);

            if (xbox_va >= APU_TRAP_BASE && xbox_va < APU_TRAP_END
                    && apu_hook_handle_mmio(
                           ep->ContextRecord, fault_addr, xbox_va,
                           ep->ExceptionRecord->ExceptionInformation[0]
                               ? 1 : 0)) {
                return EXCEPTION_CONTINUE_EXECUTION;
            }

            /* USB host controller registers -> the emulated OHCI. */
            if (xbox_OhciOwnsAddress(xbox_va)
                    && xbox_OhciHandleMmio(ep->ContextRecord, xbox_va)) {
                return EXCEPTION_CONTINUE_EXECUTION;
            }
        }

        LONG tid = (LONG)GetCurrentThreadId();
        if (s_veh_reporting == tid) {
            fprintf(stderr, "[CRASH] Access violation at RIP=0x%llX while reporting a "
                    "crash: ending\n", (unsigned long long)ep->ContextRecord->Rip);
            fflush(stderr);
            TerminateProcess(GetCurrentProcess(), EXCEPTION_ACCESS_VIOLATION);
        }
        fprintf(stderr, "[CRASH] Access violation at RIP=0x%llX, fault addr=0x%llX (%s)\n",
            (unsigned long long)ep->ContextRecord->Rip,
            (unsigned long long)fault_addr,
            ep->ExceptionRecord->ExceptionInformation[0] ? "write" : "read");
        if (!veh_thread_storage_ok()) {
            fprintf(stderr, "  thread %lu has no thread storage (ending?): no guest "
                    "registers\n", (unsigned long)tid);
            fflush(stderr);
            return EXCEPTION_CONTINUE_SEARCH;
        }
        InterlockedExchange(&s_veh_reporting, tid);
        fprintf(stderr, "  Xbox regs: eax=0x%08X ecx=0x%08X edx=0x%08X esp=0x%08X\n",
            g_eax, g_ecx, g_edx, g_esp);
        fprintf(stderr, "  Xbox regs: ebx=0x%08X esi=0x%08X edi=0x%08X\n",
            g_ebx, g_esi, g_edi);
        fprintf(stderr, "  Xbox VA of fault: 0x%08X\n",
            (uint32_t)(fault_addr - (uintptr_t)g_xbox_mem_offset));
        print_guest_context((void *)ep->ContextRecord->Rip);

        /*
         * TODO: Add game-specific diagnostics here. Examples:
         *
         * Dump CRT heap handle:
         *   uint32_t heap = *(uint32_t *)((uint8_t *)g_xbox_mem_offset + HEAP_HANDLE_VA);
         *   fprintf(stderr, "  CRT heap handle: 0x%08X\n", heap);
         *
         * Dump game state:
         *   uint32_t state = *(uint32_t *)((uint8_t *)g_xbox_mem_offset + GAME_STATE_VA);
         *   fprintf(stderr, "  Game state: %u\n", state);
         */

        /* Native stack: every value in the first 512 slots that points into a
         * loaded module, as module+offset (and its symbol when dbghelp has one).
         * It scans, it does not walk: a value can be a stale return address. The
         * old list kept conker.exe's own range only and stopped at the first 0
         * slot, so a fault inside a system DLL (2026-12-04: the shader compiler on
         * a compile thread, a client in an online match) printed nothing. */
#ifdef _WIN32
        {
            uintptr_t *sp = (uintptr_t *)ep->ContextRecord->Rsp;
            uintptr_t top = (uintptr_t)((NT_TIB *)NtCurrentTeb())->StackBase;  /* this thread's */
            int shown = 0;
            print_thread_name();
            fprintf(stderr, "  thread %lu; native stack (values pointing into modules, innermost first):\n",
                    (unsigned long)tid);
            print_native_addr(-1, (uintptr_t)ep->ContextRecord->Rip);
            for (int i = 0; i < 512 && shown < 24 && (uintptr_t)&sp[i] < top; i++)
                if (print_native_addr(i, sp[i]))
                    shown++;
            if (!shown)
                fprintf(stderr, "    (none in the first 512 slots)\n");
        }
#else
        posix_crash_where(ep->ContextRecord->Rip);
#endif
        fflush(stderr);
        /* A __try may catch this one (lightmaps.c) and the thread go on. */
        InterlockedCompareExchange(&s_veh_reporting, 0, tid);
    }

    return EXCEPTION_CONTINUE_SEARCH;
}

/* ── Report Bug: crash and freeze (SPEC 9.2) ───────────────── */

/* The report window as a process of its own (src/bug_report_win.c). */
#ifndef _WIN32
#include <spawn.h>
#include <sys/wait.h>
extern char **environ;
#endif

static BOOL start_report_window(const char *flag, HANDLE *proc)
{
#ifndef _WIN32
    /* Native Linux (N3.11): the same child, started with posix_spawn from
     * this program's own file; its window is message boxes
     * (src/compat/bug_report_posix.c). A freeze waits for it here (one window
     * at a time, as on Windows), a crash does not: the game ends, the child
     * stays. So there is no handle to give back. */
    char save[MAX_PATH];
    char *args[6];
    pid_t pid;
    size_t n;

    (void)proc;
    snprintf(save, sizeof save, "%s", s_save_dir);
    n = strlen(save);
    while (n > 1 && (save[n - 1] == '\\' || save[n - 1] == '/'))
        save[--n] = '\0';
    args[0] = (char *)"conker";
    args[1] = (char *)"--bug-report";
    args[2] = (char *)flag;
    args[3] = (char *)"--save-dir";
    args[4] = save;
    args[5] = NULL;
    if (posix_spawn(&pid, "/proc/self/exe", NULL, NULL, args, environ) != 0) {
        fprintf(stderr, "[CRASH] the report window could not start\n");
        return FALSE;
    }
    fprintf(stderr, "[CRASH] report window started (process %d)\n", (int)pid);
    if (!strcmp(flag, "--freeze"))
        waitpid(pid, NULL, 0);
    return FALSE;
#else
    char exe[MAX_PATH], save[MAX_PATH], cmd[MAX_PATH * 2 + 64];
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    size_t n;

    strcpy_s(save, MAX_PATH, s_save_dir);
    n = strlen(save);
    /* A backslash before the closing quote would escape it. */
    while (n && (save[n - 1] == '\\' || save[n - 1] == '/'))
        save[--n] = '\0';
    GetModuleFileNameA(NULL, exe, MAX_PATH);
    sprintf_s(cmd, sizeof cmd, "\"%s\" --bug-report %s --save-dir \"%s\"", exe,
              flag, save);
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    if (!CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
        return FALSE;
    CloseHandle(pi.hThread);
    *proc = pi.hProcess;
    return TRUE;
#endif
}

/* Crash: this thread exists from the start and does nothing else, as the
 * crashed one may have no stack left (stack overflow). */
static HANDLE s_crash_go, s_crash_done;
static PEXCEPTION_POINTERS s_crash_ep;  /* the crash, for the dump */
static DWORD s_crash_tid;
static int s_crash_offer;               /* the question; 0 = the dump alone */

/* RECOMP_CRASH_DUMP=1 (the test kit's copies and the friends' test zips'
 * crash_dumps.txt, crash_dump_marker; off for players: a dump holds
 * pieces of memory): a minidump of every thread's stack beside the log,
 * <save>\logs\crash_<stamp>.dmp, for a crash the log cannot place (2026-12-04: a
 * fault inside the shader compiler on a compile thread, the native stack list
 * empty). Written from this thread while the crashed one waits. */
static void crash_write_dump(void)
#ifndef _WIN32
{
    /* Native Linux (to-do 390): no minidump; the log's native stack and the
     * system's core file, if it keeps one, are what there is. */
    const char *e = getenv("RECOMP_CRASH_DUMP");
    if (e && e[0] == '1' && s_crash_ep)
        fprintf(stderr, "[CRASH] no dump: RECOMP_CRASH_DUMP writes one on Windows only\n");
}
#else
{
    const char *e = getenv("RECOMP_CRASH_DUMP");
    char path[MAX_PATH];
    SYSTEMTIME t;
    HANDLE f;
    MINIDUMP_EXCEPTION_INFORMATION mei;
    BOOL ok;

    if (!e || e[0] != '1' || !s_crash_ep || !s_save_dir[0])
        return;
    GetLocalTime(&t);
    sprintf_s(path, sizeof path, "%s\\logs\\crash_%04u%02u%02u_%02u%02u%02u.dmp", s_save_dir, t.wYear,
              t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) {
        fprintf(stderr, "[CRASH] no dump: %s cannot be written (%lu)\n", path, GetLastError());
        return;
    }
    mei.ThreadId = s_crash_tid;
    mei.ExceptionPointers = s_crash_ep;
    mei.ClientPointers = FALSE;
    ok = MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), f,
                           (MINIDUMP_TYPE)(MiniDumpNormal | MiniDumpWithThreadInfo
                                           | MiniDumpWithUnloadedModules),
                           &mei, NULL, NULL);
    CloseHandle(f);
    fprintf(stderr, "[CRASH] dump %s: %s\n", ok ? "written" : "failed", path);
    fflush(stderr);
}
#endif

static DWORD WINAPI crash_offer_thread(LPVOID unused)
{
    HANDLE p;

    (void)unused;
    WaitForSingleObject(s_crash_go, INFINITE);
    if (s_crash_offer && start_report_window("--crash", &p))
        CloseHandle(p);
    crash_write_dump();
    SetEvent(s_crash_done);
    return 0;
}

/* The last chance: nothing caught this exception. The vectored handler above
 * sees every fault first, also the ones a __try here catches (lightmaps.c), so
 * the question can only be asked from here. No window of ours: the game's own
 * still covers the screen, may hold it (exclusive full screen), and waits on
 * threads that may be stuck. The report window goes up in a new process and
 * this one ends. A crash while ending, or on a second thread, waits for that. */
static LONG WINAPI crash_filter(PEXCEPTION_POINTERS ep)
{
    static volatile LONG once;
    DWORD code = ep->ExceptionRecord->ExceptionCode;

    if (!s_crash_go) {
        if (code != EXCEPTION_ACCESS_VIOLATION)
            fprintf(stderr, "[CRASH] Exception 0x%08lX at RIP=0x%llX\n", (unsigned long)code,
                    (unsigned long long)ep->ContextRecord->Rip);
        return EXCEPTION_CONTINUE_SEARCH;
    }
    if (InterlockedExchange(&once, 1)) {
        Sleep(5000);
        TerminateProcess(GetCurrentProcess(), code);
    }
    s_crash_ep = ep;
    s_crash_tid = GetCurrentThreadId();
    SetEvent(s_crash_go);
    if (code != EXCEPTION_ACCESS_VIOLATION) {
        fprintf(stderr, "[CRASH] Exception 0x%08lX at RIP=0x%llX\n", (unsigned long)code,
                (unsigned long long)ep->ContextRecord->Rip);
        print_guest_context((void *)ep->ContextRecord->Rip);
    }
    fprintf(stderr, s_crash_offer ? "[CRASH] offering a bug report\n" : "[CRASH] no question (RECOMP_CRASH_OFFER=0): the dump only\n");
    fflush(stderr);
    WaitForSingleObject(s_crash_done, 20000);   /* the window's start and the dump (test kit) */
    TerminateProcess(GetCurrentProcess(), code);
    return EXCEPTION_CONTINUE_SEARCH;
}

/* RECOMP_TEST_CRASH=<ms> (tests only): a side thread of ours faults that long
 * after the start, as the 2026-12-04 crash on a compile thread did, to check
 * the crash report (the native stack list, the dump). */
static DWORD WINAPI test_crash_thread(LPVOID arg)
{
    Sleep((DWORD)(uintptr_t)arg);
    fprintf(stderr, "[CRASH] RECOMP_TEST_CRASH: faulting on purpose now\n");
    fflush(stderr);
    *(volatile int *)(uintptr_t)0x10 = 1;
    return 0;
}
#ifndef _WIN32
static DWORD WINAPI crash_test_thread(LPVOID arg)
{
    Sleep((DWORD)(uintptr_t)arg * 1000);
    fprintf(stderr, "[CRASH] RECOMP_CRASH_TEST: writing to address 0\n");
    fflush(stderr);
    *(volatile int *)(uintptr_t)0 = 1;
    return 0;
}
#endif

/* A player's run only: a script at a crash wants the old exit, and its log is
 * not in the folder a report reads. RECOMP_CRASH_OFFER=0 turns it off. The
 * dump (RECOMP_CRASH_DUMP=1) needs no question: with the offer off it is
 * written alone (a test copy's crash then puts no window on the user's screen;
 * the user, 2026-12-04, pressed a key into dump_check's question by accident). */
static void crash_offer_init(void)
{
    const char *e = getenv("RECOMP_CRASH_OFFER");
    const char *tc = getenv("RECOMP_TEST_CRASH");
    const char *d = getenv("RECOMP_CRASH_DUMP");
    int dump = d && d[0] == '1';

    if (tc && atoi(tc) > 0) {
        HANDLE t = CreateThread(NULL, 0, test_crash_thread, (LPVOID)(uintptr_t)atoi(tc), 0, NULL);
        if (t)
            CloseHandle(t);
    }
    SetUnhandledExceptionFilter(crash_filter);
    s_crash_offer = s_own_log && !(e && e[0] == '0');
    if (!s_crash_offer && !(dump && s_save_dir[0]))
        return;
    s_crash_done = CreateEventA(NULL, TRUE, FALSE, NULL);
    s_crash_go = CreateEventA(NULL, TRUE, FALSE, NULL);
    if (!s_crash_go || !s_crash_done) {
        s_crash_go = NULL;
        return;
    }
    {
        HANDLE t = CreateThread(NULL, 0, crash_offer_thread, NULL, 0, NULL);
        if (t)
            CloseHandle(t);
        else
            s_crash_go = NULL;
    }
}

/* Freeze: Report Bug's key with no new picture (overlay.cpp's window hook; its
 * thread still gets keys). The log gets where every thread is, then the same
 * window. The game stays as it is. Threads of their own, as stuck threads may
 * hold what they need: the dump gets 3 s, then the window goes up anyway. */
static volatile LONG s_freeze_busy;

static DWORD WINAPI freeze_dump_thread(LPVOID arg)
{
    extern void sample_profiler_dump_threads(void);

    fprintf(stderr, "[FREEZE] Report Bug's key with no new picture for %u ms: "
            "where the threads are\n", (unsigned)(uintptr_t)arg);
    xbox_WatchdogDump();
    sample_profiler_dump_threads();
    fprintf(stderr, "[FREEZE] dump done\n");
    fflush(stderr);
    return 0;
}

static DWORD WINAPI freeze_thread(LPVOID arg)
{
    HANDLE d = CreateThread(NULL, 0, freeze_dump_thread, arg, 0, NULL), p;

    if (d) {
        WaitForSingleObject(d, 3000);
        CloseHandle(d);
    }
    /* The game has the player's last key press, so it may hand on the front. */
    AllowSetForegroundWindow(ASFW_ANY);
    if (start_report_window("--freeze", &p)) {
        WaitForSingleObject(p, INFINITE);       /* one window at a time */
        CloseHandle(p);
    }
    InterlockedExchange(&s_freeze_busy, 0);
    return 0;
}

void conker_freeze_report(unsigned stale_ms)
{
    HANDLE t;

    if (InterlockedCompareExchange(&s_freeze_busy, 1, 0))
        return;
    t = CreateThread(NULL, 0, freeze_thread, (LPVOID)(uintptr_t)stale_ms, 0, NULL);
    if (t)
        CloseHandle(t);
    else
        InterlockedExchange(&s_freeze_busy, 0);
}

/* conker.exe --edit-save <1|2|3> <word><number> [--save-dir <folder>]
 * [--game-dir <folder>] (to-do 147): no window and no game; the game's tables
 * are read from default.xbe. What it did on stdout; a reason on stderr and
 * exit code 1 when it can't, 2 for a bad argument. */
static int edit_save_cmd(int argc, char **argv)
{
    char save[MAX_PATH] = "", game[MAX_PATH] = "", xbe[MAX_PATH], err[256];
    int slot = 0, chapter = -1, part = 0, i, rc;
    void *data = NULL;
    size_t size = 0;
    EsXbe x;
    EsResult res;

    for (i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "--save-dir") && i + 1 < argc) {
            strcpy_s(save, MAX_PATH, argv[++i]);
        } else if (!strcmp(argv[i], "--game-dir") && i + 1 < argc) {
            strcpy_s(game, MAX_PATH, argv[++i]);
        } else if (!slot && argv[i][0] >= '1' && argv[i][0] <= '3' && !argv[i][1]) {
            slot = argv[i][0] - '0';
        } else if (chapter < 0 && edit_save_parse(argv[i], &chapter, &part)) {
        } else {
            fprintf(stderr, "Unknown or incomplete argument: %s\n"
                    "Usage: conker --edit-save <1|2|3> <word><number> "
                    "[--save-dir <folder>] [--game-dir <folder>]\n", argv[i]);
            return 2;
        }
    }
    if (!slot || chapter < 0) {
        fprintf(stderr, "Usage: conker --edit-save <1|2|3> <word><number> "
                "[--save-dir <folder>] [--game-dir <folder>]\n");
        return 2;
    }
    if (!save[0])
        default_save_dir(save);
    if (!game[0]) {
        char *slash;
        GetModuleFileNameA(NULL, game, MAX_PATH);
        slash = strrchr(game, '\\');
#ifndef _WIN32
        if (!slash)                     /* Linux: '/' and "/game", as above */
            slash = strrchr(game, '/');
#endif
        if (slash)
            *slash = '\0';
#ifdef _WIN32
        strcat_s(game, MAX_PATH, "\\game");
#else
        if (conker_data_dir())          /* the AppImage (data_dir.h) */
            snprintf(game, MAX_PATH, "%s", conker_data_dir());
        strcat_s(game, MAX_PATH, "/game");
#endif
    }
    sprintf_s(xbe, MAX_PATH, "%s\\default.xbe", game);
    if (!load_xbe(xbe, &data, &size)) {
        fprintf(stderr, "Edit Save: no default.xbe in %s\n", game);
        return 1;
    }
    x.data = (const uint8_t *)data;
    x.size = size;
    rc = edit_save_file(save, slot, chapter, part, edit_save_xbe_read, &x, &res,
                        err, sizeof err);
    free(data);
    if (rc) {
        fprintf(stderr, "Edit Save: %s\n", err);
        return 1;
    }
    printf("Game %d: %s %d, %s (level 0x%02X, start %d, $%d); the old save is in %s\n",
           slot, edit_save_chapter_name(chapter), part,
           edit_save_part_name(chapter, part), res.level, res.spawn, res.money,
           res.backup);
    return 0;
}

/* ── WinMain ───────────────────────────────────────────────── */

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance,
                   LPSTR lpCmdLine, int nCmdShow)
{
    void *xbe_data = NULL;
    size_t xbe_size = 0;
    char xbe_path[MAX_PATH];

    (void)hInstance;
    (void)hPrevInstance;
    (void)lpCmdLine;
    (void)nCmdShow;

    /* Unbuffered output for immediate visibility during debugging */
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
    /* The C library's own text conversions in UTF-8 too (to-do 262): a wide
     * path printed with %S stopped at its first letter past ASCII in the
     * "C" locale. Only LC_CTYPE: numbers keep their dot. Byte case and
     * classes stay as they were (tested 2026-11-18: all 256 bytes the same
     * but isprint('\t')); towupper now upcases past ASCII. */
    setlocale(LC_CTYPE, ".UTF8");

    if (__argc == 2 && strcmp(__argv[1], "--dump-settings") == 0) {
        extern void chords_apply(void);
        settings_use_defaults(".");
        chords_apply();         /* the photo rows' buttons name the chords */
        overlay_dump_settings(stdout);
        return 0;
    }
    if (__argc == 2 && strcmp(__argv[1], "--dump-rows") == 0) {
        extern void chords_apply(void);
        extern void overlay_dump_rows(FILE *f);
        settings_use_defaults(".");
        chords_apply();
        overlay_dump_rows(stdout);
        return 0;
    }
    if (__argc == 2 && strcmp(__argv[1], "--list-pads") == 0) {
        overlay_list_pads(stdout);
        return 0;
    }
    if (__argc == 2 && strcmp(__argv[1], "--pad-feed") == 0)
        return pad_feed_run();
#ifndef _WIN32
    /* Native Linux (N3.14, session 13): can DXVK use a graphics card here?
     * One line for the launcher (src/gpu_check.c). */
    if (__argc == 2 && strcmp(__argv[1], "--gpu-check") == 0)
        return gpu_check_cli();
    /* The game's own message boxes, each in a process of its own (an SDL
     * box inside the running game broke its X connection). */
    if (__argc >= 5 && strcmp(__argv[1], "--message-box") == 0)
        return gpu_check_box_cli(__argc, __argv);
#endif
    if (__argc >= 2 && strcmp(__argv[1], "--bug-report") == 0)
        return bug_report_cmd(__argc, __argv);
    if (__argc >= 2 && strcmp(__argv[1], "--edit-save") == 0)
        return edit_save_cmd(__argc, __argv);
    if (__argc >= 2 && (strcmp(__argv[1], "--list-package") == 0
                        || strcmp(__argv[1], "--extract") == 0
                        || strcmp(__argv[1], "--unpack-all") == 0
                        || strcmp(__argv[1], "--carve") == 0
                        || strcmp(__argv[1], "--texture-list") == 0
                        || strcmp(__argv[1], "--texture-export") == 0)) {
        extern int caff_tool_cmd(void);
        return caff_tool_cmd();
    }

    printf("=== Conker: Live & Reloaded - Static Recompilation ===\n");

    /* __argc/__argv: the MSVC CRT's parsed command line, the same whether
     * the process came in through WinMain or main. */
    if (!parse_args(__argc, __argv))
        return 1;
    xbox_HostLogLine();
    /* The window's title; --debug adds the toolkit's FPS and draw count. RECOMP_TITLE_TAG (test kit only,
     * mp_copies.ps1: "-h" for the host, "-j" for a joiner; the user 2026-12-04: "add -h and -j to their names so
     * its easier to differentiate") goes after the name, up to 8 characters. */
    {
        const char *tag = getenv("RECOMP_TITLE_TAG");
        /* 96: "... - Precompiling Shaders" alone is 49 with its end; at 48 swprintf_s stopped
         * the program at once (0xC0000409), so Precompile Shaders never started (2026-12-05) */
        wchar_t title[96];
        int n = 0;
        swprintf_s(title, _countof(title), L"%ls",
                   precompile_on() ? APP_TITLE L" - Precompiling Shaders" : APP_TITLE);
        if (tag && *tag) {
            size_t len = wcslen(title);
            if (len + 2 < _countof(title))
                title[len++] = L' ';
            for (; tag[n] && n < 8 && len + 1 < _countof(title); n++)
                title[len++] = (wchar_t)(unsigned char)tag[n];
            title[len] = 0;
        }
        xbox_FramebufferWindowSetAppTitle(title, settings_debug());
    }
#ifndef _WIN32
    /* N3.14: when the GPU renderer does not start, say why (an old driver,
     * no Vulkan, no graphics card) instead of drawing on the CPU in silence
     * (src/gpu_check.c, on the window thread). */
    xbox_FramebufferWindowOnGpuFail(gpu_check_on_fail);
#endif
    sprintf_s(xbe_path, MAX_PATH, "%s\\default.xbe", s_game_dir);
    printf("Game dir: %s\n", s_game_dir);
    printf("Save dir: %s\n", s_save_dir);
    printf("Loading XBE...\n");

    /* Install VEH handler (first handler in chain) */
    /* Load symbols up front rather than from inside the handler: at fault
     * time the process is already in a bad way, and SymInitialize
     * allocates. Failure is not fatal -- the handler prints no name. */
#ifdef _WIN32
    SymSetOptions(SYMOPT_DEFERRED_LOADS | SYMOPT_UNDNAME);
    SymInitialize(GetCurrentProcess(), NULL, TRUE);
#else
    {
        /* The same for the crash line's frames (posix_crash_where):
         * backtrace() loads libgcc's unwinder on its first call. */
        void *f[2];
        backtrace(f, 2);
    }
#endif
    AddVectoredExceptionHandler(1, veh_handler);
    crash_offer_init();
#ifndef _WIN32
    /* RECOMP_CRASH_TEST=<s> (native Linux, N3.11's check): a thread of its own
     * writes to address 0 after s seconds, so the crash path and its report
     * window can be seen without a real crash. */
    if (getenv("RECOMP_CRASH_TEST") && atoi(getenv("RECOMP_CRASH_TEST")) > 0) {
        HANDLE t = CreateThread(NULL, 0, crash_test_thread,
                                (LPVOID)(uintptr_t)atoi(getenv("RECOMP_CRASH_TEST")),
                                0, NULL);
        if (t)
            CloseHandle(t);
    }
#endif

    /* RECOMP_SAMPLE_PROFILE: which functions each thread spends its time in
     * (src/sample_profiler.c). */
    {
        extern void sample_profiler_start(void);
        sample_profiler_start();
    }

    /* The F2 settings menu: hooks into the window and the GPU back end,
     * which only call them once they exist. */
    overlay_init();
    /* Sharper shadows (src/shadows.c): the shadow pictures drawn bigger. */
    {
        extern void shadows_init(void);
        shadows_init();
    }
    /* Smoother world shadows (src/lightmaps.c): light maps as a B-spline. */
    {
        extern void lightmaps_init(void);
        lightmaps_init();
    }
    /* Per-pixel character lighting (src/char_lighting.c, to-do 51): the
     * light registers of Conker's lit vertex programs, for the toolkit. */
    {
        extern void char_lighting_init(void);
        char_lighting_init();
    }
    /* Sound channels (src/recomp_manual.c, to-do 13): the master volume
     * before the first sound. */
    {
        extern void conker_SoundInit(void);
        conker_SoundInit();
    }
    /* Keyboard and mouse (src/controls.c): settings.ini's keys to the
     * toolkit's pad, which then also holds the mouse in the window. */
    {
        extern void controls_apply(void);
        controls_apply();
    }

    /* Step 1: Load XBE. The launcher imports the disc (SPEC 9.3); without
     * it, say so rather than which file is missing. */
    if (GetFileAttributesA(xbe_path) == INVALID_FILE_ATTRIBUTES) {
        printf("No default.xbe in the game folder\n");
        MessageBoxW(NULL, L"Conker Live & Reloaded game files not imported "
                    L"yet. Please use the launcher to set up the game.",
                    APP_TITLE, MB_OK | MB_ICONINFORMATION);
        return 1;
    }
    if (!load_xbe(xbe_path, &xbe_data, &xbe_size)) {
        char msg[MAX_PATH + 128];
        sprintf_s(msg, sizeof(msg), "Failed to load default.xbe from:\n%s\n\n"
                  "Re-import the game files with the launcher.", xbe_path);
        MessageBoxA(NULL, msg, APP_TITLE_A, MB_ICONERROR);
        return 1;
    }
    printf("XBE loaded: %zu bytes\n", xbe_size);
    if (!xbe_supported(xbe_data, xbe_size, 0)) {
        MessageBoxW(NULL, L"These Conker: Live & Reloaded game files are a "
                    L"version this port doesn't support. It runs the PAL "
                    L"(Europe) and USA discs: please re-import one of those "
                    L"with the launcher.",
                    APP_TITLE, MB_OK | MB_ICONERROR);
        free(xbe_data);
        return 1;
    }

    /* Step 2: Initialize Xbox memory layout */
    printf("Initializing Xbox memory layout...\n");
    if (!xbox_MemoryLayoutInit(xbe_data, xbe_size)) {
        MessageBoxA(NULL, "Failed to initialize Xbox memory layout.\n"
                    "The required virtual address range may be unavailable.",
                    APP_TITLE_A, MB_ICONERROR);
        free(xbe_data);
        return 1;
    }

    g_xbox_mem_offset = xbox_GetMemoryOffset();
    printf("Xbox memory mapped. Offset: 0x%llX\n", (unsigned long long)g_xbox_mem_offset);

    old_copy_wait();

    /* The carved-asset cache (src/caff_cache.c, to-do 43): carved now only
     * when a feature that is on needs a file it lacks (the launcher carves
     * after an import). The game's unpacker needs guest memory and a stack,
     * nothing else; before the redirect reads the cache below. */
    {
        extern void caff_cache_start(const char *game_dir, const char *save_dir,
                                     int (*feature_on)(const char *feature));
        uint32_t esp = g_esp;
        g_esp = XBOX_STACK_TOP;
        caff_cache_start(s_game_dir, s_save_dir, cache_feature_on);
        g_esp = esp;
    }

    /* Texture packs (src/tex_packs.c, to-do 288): the pack folders and the
     * name table for the toolkit's tex_replace, which lists its folders at
     * the first texture. */
    tex_packs_start(s_save_dir);
    berri_start();              /* pictures inside .berri packages (src/berri_pack.c) */

    /* D3D's GPU-time fence (docs/conker-notes.md, D3D table).
     *
     * D3D_BlockOnTime spins until the dword at [D3D_g_pDevice+0x30] (a block
     * the device init allocates) reaches the last fence time it submitted,
     * [D3D_g_pDevice+0x2C]. On hardware the GPU writes it when it passes the
     * fence; nothing here executes the push buffer, so the runtime copies the
     * submitted time across instead. Without it the first fence after device
     * creation never completes. */
    xbox_Nv2aMirrorFence(0x005499E8u /* D3D_g_pDevice */,
                         0x2Cu /* last fence time */,
                         0x30u /* -> GPU-time dword */);

    /* Bring up the emulated APU.
     *
     * Gated on the same variable that unmaps its registers, because the two
     * halves are useless apart: a trap with no model declines every access,
     * and a model nothing traps into never sees a register. The APU walks
     * Xbox physical RAM to find voice buffers, so it gets the guest RAM
     * base. It lives in xemu_apu.dll next to the .exe (SPEC 9.5; Linux:
     * libxemu_apu.so next to the program): without it the title's first
     * sound register access would crash, so a missing or wrong DLL stops
     * here with a message instead. */
    if (getenv("RECOMP_AC97_READY")) {
        g_apu_state = mcpx_apu_init_standalone((uint8_t *)xbox_GetMemoryBase());
        fprintf(stderr, "[BOOT] emulated APU %s\n",
                g_apu_state ? "up" : "FAILED to initialise");
        if (!g_apu_state) {
            MessageBoxW(NULL, L"The sound emulation ("
#ifdef _WIN32
                        L"xemu_apu.dll"
#else
                        L"libxemu_apu.so"
#endif
                        L") is missing "
                        L"from the game's folder or doesn't fit this version. "
                        L"Please install the game again from its zip.",
                        APP_TITLE, MB_OK | MB_ICONERROR);
            free(xbe_data);
            return 1;
        }
    }

    /* The USB host controllers, for the gamepad (RECOMP_USB). After the
     * memory layout, because it protects the register blocks in guest
     * memory so XAPI's accesses fault into the VEH above. */
    xbox_OhciInit();

    /* Step 3: Initialize Xbox kernel */
    printf("Initializing Xbox kernel replacement...\n");
    xbox_kernel_init();

    /* Step 4: Set game directory for file I/O path translation */
    {
        extern void xbox_path_init(const char *game_dir, const char *save_dir);
        xbox_path_init(s_game_dir, s_save_dir);
    }
    disk_full_init(s_save_dir);     /* to-do 560: a message instead of a load without end */
    /* The decensor patch's redirect (src/decensor.c), before any open. */
    decensor_init(s_save_dir);
    voice_pitch_init(s_save_dir);   /* to-dos 212, 216: Conker the Mouse / Bear */
    speaker_test_init(s_game_dir);  /* to-do 231: the cash register's wave bank */
    /* To-do 320 (src/first_setup.c): whether the first-time setup runs at this
     * start and whether the player is returning (saves\ counted before any). */
    first_setup_init(s_save_dir);
    /* Save folders named after their saves (src/save_names.c); after the
     * decensor redirect, which it passes other paths on to. */
    save_names_init(s_save_dir);
    /* Carved assets (src/caff_redirect.c, to-do 43): aid\ opens the cache
     * in <save dir>\assets holds; in front of the two above. */
    {
        extern void caff_redirect_init(const char *game_dir, const char *save_dir);
        caff_redirect_init(s_game_dir, s_save_dir);
    }

    /* Step 5: Initialize kernel bridge (thunk table in Xbox memory) */
    printf("Initializing kernel bridge...\n");
    xbox_kernel_bridge_init();

    /* Step 6: Initialize stack */
    g_esp = XBOX_STACK_TOP;

    /*
     * TODO: Pre-initialize CRT globals if needed.
     *
     * Many Xbox games use the MSVC CRT. The CRT's __heap_init sets up a
     * heap descriptor at a game-specific address. You may need to
     * pre-initialize __active_heap to avoid small-block heap issues:
     *
     *   uint32_t *active_heap = (uint32_t *)((uint8_t *)g_xbox_mem_offset + ACTIVE_HEAP_VA);
     *   *active_heap = 1;  // 1 = system heap (HeapAlloc), avoids SBH init
     *
     * Find ACTIVE_HEAP_VA by searching the disassembly for __heap_init
     * or by looking for the CRT's __active_heap global in the data section.
     */

    printf("\n=== Initialization complete ===\n");
    printf("Entry point: 0x%08X\n", CONKER_ENTRY_POINT);
    printf("ESP: 0x%08X\n", g_esp);

    /* Build the flat dispatch table before the guest runs.
     *
     * Without this recomp_lookup falls back to a binary search over the
     * whole function table -- roughly log2(n) branches on *every*
     * indirect call, which for a 45,000-function C++ title is about 16
     * every time the game goes through a vtable. Half-Life 2 spent most
     * of its static initialisation inside recomp_lookup for exactly this
     * reason, and it read as a hang.
     *
     * Optional by design: if the allocation fails the search still works,
     * so a failure is worth one line and not a fatal error. */
    if (!recomp_dispatch_init())
        fprintf(stderr, "[BOOT] flat dispatch unavailable; "
                        "indirect calls will use the binary search\n");

    /* Arm the hang watchdog. Does nothing unless RECOMP_WATCHDOG_SECS is set,
     * and must be called from this thread -- the guest registers it samples are
     * thread-local, so it has to be handed the copies belonging to the thread
     * that runs guest code.
     *
     * Not optional boilerplate: without this call RECOMP_WATCHDOG_SECS is
     * silently inert, and the one diagnostic that tells a hang from slowness
     * does nothing while appearing to be set. */
    xbox_WatchdogStart();

    /* Step 7: Call the recompiled entry point */
    printf("\nStarting game...\n");
    fflush(stdout);

    xbe_entry_point();

    printf("\nGame returned. Cleaning up...\n");

    /* Cleanup */
    xbox_kernel_shutdown();
    xbox_MemoryLayoutShutdown();
    free(xbe_data);

    return 0;
}

/* ── Xbox Dashboard hand-off ───────────────────────────────── */

extern void xbox_FramebufferWindowSetFullscreen(int on);

/* The game is about to launch the Dashboard (or another image), which ends
 * the process (recomp_manual.c, sub_0042E562_enter): say so instead of the
 * window just vanishing. Out of full screen first, so the box is seen. */
void conker_dashboard_notice(void)
{
    static LONG shown;

    fprintf(stderr, "[LIVE] the game is launching the Xbox Dashboard: closing\n");
    fflush(stderr);
    if (InterlockedExchange(&shown, 1))
        return;
    xbox_FramebufferWindowSetFullscreen(0);
    MessageBoxW(NULL,
        L"The game wants to open the Xbox Dashboard (for Xbox Live or to free "
        L"up save space). The PC version has no Dashboard, so the game will "
        L"close now.",
        APP_TITLE, MB_OK | MB_ICONINFORMATION | MB_TOPMOST
        | MB_SETFOREGROUND);
}

/* The game folder (the one holding dvddata\), for code that reads a game file
 * itself: Bat mode's lip sync reads a voice line's wave (recomp_manual.c). */
const char *conker_GameDir(void)
{
    return s_game_dir;
}

/* ── The package reader's no-game commands (src/caff_tool.c) ── */

/* The XBE in guest memory and a guest stack, nothing else started: enough
 * for the game's own unpacker (src/caff_guest.c). 0 when the XBE is not one
 * we support or the memory can't be set up. */
int conker_tool_guest_up(const void *xbe, size_t size)
{
    if (!xbe_supported(xbe, size, 1) || !xbox_MemoryLayoutInit(xbe, size))
        return 0;
    g_xbox_mem_offset = xbox_GetMemoryOffset();
    g_esp = XBOX_STACK_TOP;
    return 1;
}

void conker_tool_guest_down(void)
{
    xbox_MemoryLayoutShutdown();
}

/* default_save_dir as UTF-8 (the package reader's paths). */
void conker_default_save_dir_utf8(char *out, size_t cap)
{
    char ansi[MAX_PATH];
    WCHAR wide[MAX_PATH];

    default_save_dir(ansi);
    if (!MultiByteToWideChar(CP_ACP, 0, ansi, -1, wide, MAX_PATH)
        || !WideCharToMultiByte(CP_UTF8, 0, wide, -1, out, (int)cap, NULL, NULL))
        snprintf(out, cap, "%s", ansi);
}

/* ── XBE Loading ───────────────────────────────────────────── */

/* default.xbe SHA-1s the recompiled code was made from (PAL) or matches
 * byte for byte outside the header (USA; docs/conker-notes.md 2026-10-30). */
static const char *const s_xbe_sha1[] = {
    "68A37F0D03D73DABC86A848DF5EC1820DD551254",     /* PAL */
    "2232A1B3874D67B4BB4CF53A940420D2DAB59535",     /* USA */
};

static BOOL xbe_supported(const void *xbe, size_t size, int quiet)
{
#ifdef _WIN32
    BCRYPT_ALG_HANDLE alg;
#endif
    UCHAR digest[20];
    char hex[41];
    int i;

#ifdef _WIN32
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA1_ALGORITHM, NULL, 0))
        return TRUE;                    /* can't tell: let it run */
    i = BCryptHash(alg, NULL, 0, (PUCHAR)xbe, (ULONG)size, digest, 20);
    BCryptCloseAlgorithmProvider(alg, 0);
    if (i)
        return TRUE;
#else
    compat_sha1(xbe, size, digest);
#endif
    for (i = 0; i < 20; i++)
        sprintf_s(hex + i * 2, 3, "%02X", digest[i]);
    if (!quiet)
        printf("default.xbe SHA-1 %s\n", hex);
    for (i = 0; i < (int)(sizeof s_xbe_sha1 / sizeof *s_xbe_sha1); i++)
        if (!strcmp(hex, s_xbe_sha1[i])) {
            bug_report_set_release(i == 0 ? "PAL" : "USA", hex);
            return TRUE;
        }
    return FALSE;
}

static BOOL load_xbe(const char *path, void **out_data, size_t *out_size)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "Cannot open XBE: %s\n", path);
        return FALSE;
    }

    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);

    if (size <= 0) {
        fclose(f);
        return FALSE;
    }

    void *data = malloc((size_t)size);
    if (!data) {
        fclose(f);
        return FALSE;
    }

    if (fread(data, 1, (size_t)size, f) != (size_t)size) {
        free(data);
        fclose(f);
        return FALSE;
    }

    fclose(f);
    *out_data = data;
    *out_size = (size_t)size;
    return TRUE;
}

/* Console entry point (for debugging -- lets you see printf output) */
/* The game started again while the last one still closes: for some seconds after its window is gone the old copy holds its
 * sound banks (<save>\\Cache\\Audio, the uncensored ones in CacheUncensored\\Audio), the new one could not copy them there and halted on the loading picture for good.
 * So wait until nobody holds one, at most OLD_COPY_MS (a copy that plays on with the same saves). Linux has no share modes. */
#define OLD_COPY_MS 30000u
static void old_copy_wait(void)
{
#ifdef _WIN32
    static const char *const caches[2] = { "Cache", "CacheUncensored" };
    char dir[MAX_PATH], path[MAX_PATH];
    const DWORD t0 = GetTickCount();
    int said = 0;

    for (;;) {
        WIN32_FIND_DATAA f;
        HANDLE find;
        int held = 0;

        for (int i = 0; i < 2 && !held; i++) {
            if (snprintf(dir, sizeof dir, "%s\\%s\\Audio\\", s_save_dir, caches[i]) >= (int)sizeof dir
                || snprintf(path, sizeof path, "%s*.xwb", dir) >= (int)sizeof path)
                return;
            find = FindFirstFileA(path, &f);
            if (find != INVALID_HANDLE_VALUE) {
                do {
                    HANDLE h;
                    if (snprintf(path, sizeof path, "%s%s", dir, f.cFileName) >= (int)sizeof path)
                        continue;
                    h = CreateFileA(path, GENERIC_READ, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
                    if (h != INVALID_HANDLE_VALUE)
                        CloseHandle(h);
                    else if (GetLastError() == ERROR_SHARING_VIOLATION)
                        held = 1;
                } while (!held && FindNextFileA(find, &f));
                FindClose(find);
            }
        }
        if (!held) {
            if (said)
                fprintf(stderr, "[START] the other copy is gone after %lu ms\n", GetTickCount() - t0);
            return;
        }
        if (!said) {
            said = 1;
            fprintf(stderr, "[START] another copy still holds %s: waiting for it to close\n", path);
            fflush(stderr);
        }
        if (GetTickCount() - t0 >= OLD_COPY_MS) {
            fprintf(stderr, "[START] still held after %u ms: going on\n", OLD_COPY_MS);
            return;
        }
        Sleep(100);
    }
#endif
}

int main(int argc, char **argv)
{
#ifndef _WIN32
    /* MSVC's CRT fills these; the switches below WinMain read them. */
    __argc = argc;
    __argv = argv;
#endif
    (void)argc;
    (void)argv;
    return WinMain(GetModuleHandle(NULL), NULL, GetCommandLineA(), SW_SHOW);
}
