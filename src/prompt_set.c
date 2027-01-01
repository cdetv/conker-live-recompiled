/*
 * Button prompts per controller (to-do 292, its first layer): the game's
 * button pictures show the buttons of the controller player 1 used last.
 *
 * The sets are texture packs of PNGs named by hash, one folder per kind of
 * controller (scripts/make_prompt_pack.py, from the user's pictures):
 * Xbox, PlayStation, Switch, Generic. The release ships them as one package,
 * <textures>/buttons.berri (its textures/ folder; berri_pack.c,
 * scripts/make_berri.py); a build folder may have them loose in
 * <textures>/prompts, and RECOMP_PROMPTS_DIR names another folder (or a
 * package's textures/). The set's folder goes above the sharper text and
 * buttons and under the player's texture packs (tex_packs_prompts).
 *
 * The kind is the host pad's on player 1's port (the toolkit: Xbox-style,
 * PlayStation, Switch), taken when that pad was the device used last and
 * kept while the keyboard or mouse is used: until the keyboard shows the
 * player's own keys (the second layer), a press on the keyboard would only
 * change the pictures back and forth, each change a texture reload. The
 * Xbox set is the game's own buttons redrawn, so it follows the F2 switch
 * "Sharper Text and Buttons"; the other kinds show whatever that says, or
 * a PlayStation pad would show Xbox buttons. Generic: the Steam Deck and a
 * controller that is none of the three (pad_set). The player may pick a
 * set in the menus instead ("Button Prompts", button_prompts).
 *
 * The second layer (2026-12-24; the user: "the blank key pictures with the
 * letter on them"): with the keyboard and mouse used last, and the keyboard
 * on player 1's port, the set is "Keyboard": the sets' folder Keyboard/keys
 * holds one picture per key (scripts/make_key_pack.py), and prompt_keys.c
 * says which key each button picture stands for on the screen that is up
 * (the same A is Q on the story's pause screen and Space in a jump lesson).
 * Those pictures are copied under the buttons' names into a folder of their
 * own, <save>/prompt_keys/<the list's hash>, made once per list, and that
 * folder is the set. A screen with no list shows the last controller's set.
 * RECOMP_PROMPT_KEYS=0: no keys (also mp_prompt_key.c's).
 */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "controls.h"
#include "photo_mode.h"         /* overlay_pad_last */
#include "tex_packs.h"
#include "berri_pack.h"
#include "prompt_set.h"
#include "prompt_keys.h"
#include "ui_text.h"
#include "settings.h"
#include "miniz.h"          /* a PNG writer (the key badges' layers) */

extern int xbox_InputHostPadKind(DWORD slot);  /* the toolkit: 0 Xbox-style, 1 PlayStation, 2 Switch, 3 another kind */
extern int xbox_HostIsSteamDeck(void);

#define PROMPT_CHECK_MS  200u
#define PROMPT_SETTLE_MS 1500u          /* between two changes: each is a texture reload */

enum { SET_NONE = -1, SET_XBOX, SET_PS, SET_SWITCH, SET_GENERIC, SET_KEYS, SET_COUNT };
static const char *const k_set[SET_COUNT] = { "Xbox", "PlayStation", "Switch", "Generic", "Keyboard" };

static char s_dir[MAX_PATH * 3];        /* the sets' folder; "" = none found: off */
static int s_looked;
static volatile LONG s_forced = -2;     /* the console's: -2 auto, SET_NONE off, else a set */
static int s_kind;                      /* the last pad's kind (0 until one is used) */
static int s_shown = SET_NONE;
static volatile LONG s_generation;       /* one more after every change of set (prompt_set_generation) */
static int s_keys;                      /* the Keyboard set is there */
static size_t s_keys_stamp;             /* its E picture's size: new pictures, new folders */
static uint64_t s_keys_sig;             /* the key list shown */

/* A set's folder is there when its A button is (a file: the same test on Windows and Linux). */
static int is_set(const char *dir)
{
    char path[sizeof s_dir + 64];

    snprintf(path, sizeof path, "%s/C6BBCBD6733AA0EE_A_BUTT.png", dir);
    return berri_has(path);             /* on the disk or inside a package */
}

static void look(void)
{
    const char *e = getenv("RECOMP_PROMPTS_DIR"), *root = tex_packs_root();
    char probe[sizeof s_dir + 16];

    s_looked = 1;
    if (e && *e && strlen(e) < sizeof s_dir) {
        strcpy(s_dir, e);
    } else if (root && *root && strlen(root) + sizeof "/buttons.berri/textures" <= sizeof s_dir) {
        /* The release's package: beside the game (RECOMP_TEX_REPLACE; in the AppImage the textures folder is the
         * data folder's and the package stays inside), then a build folder's loose sets. */
        const char *in = getenv("RECOMP_TEX_REPLACE");
        sprintf(s_dir, "%s/buttons.berri/textures", root);
        snprintf(probe, sizeof probe, "%s/%s", s_dir, k_set[SET_XBOX]);
        if (!is_set(probe) && in && *in && strlen(in) + sizeof "/buttons.berri/textures" <= sizeof s_dir) {
            sprintf(s_dir, "%s/buttons.berri/textures", in);
            snprintf(probe, sizeof probe, "%s/%s", s_dir, k_set[SET_XBOX]);
        }
        if (!is_set(probe))
            sprintf(s_dir, "%s/prompts", root);
    }
    snprintf(probe, sizeof probe, "%s/%s", s_dir, k_set[SET_XBOX]);
    if (!s_dir[0] || !is_set(probe)) {
        if (e && *e)
            fprintf(stderr, "[PROMPTS] no button sets in %s (no folder %s): off\n", s_dir, k_set[SET_XBOX]);
        s_dir[0] = 0;
        return;
    }
    fprintf(stderr, "[PROMPTS] button prompts per controller: the sets in %s\n", s_dir);
    {
        const char *off = getenv("RECOMP_PROMPT_KEYS");
        void *e_pic;

        snprintf(probe, sizeof probe, "%s/Keyboard/keys/e.png", s_dir);
        if (!(off && *off == '0') && (e_pic = berri_slurp(probe, &s_keys_stamp)) != NULL) {
            free(e_pic);
            s_keys = 1;
            fprintf(stderr, "[PROMPTS] the keyboard's key pictures are there\n");
        }
    }
}

/* The weapon panel's X and Y badges are painted into the panel pictures, so a set changes them with a layer: a
 * see-through picture 4 times the panel's size with only the badge on it (scripts/make_prompt_pack.py PANELS:
 * <sets>/layers/<set>/<file>). The keyboard's are made here, a key's small picture
 * (<sets>/Keyboard/badges/<key>.rgba, 92 x 92 RGBA rows) laid on an empty layer, since any key may be bound. */
#define LAYER_K 4
#define BADGE   92
typedef struct {
    uint64_t hash;
    const char *file;
    int w, h;
    float cx, cy;
    int whole;                          /* not a layer: the whole picture (the fire-mode trigger, below) */
} Panel;
/* The fire-mode trigger's badge (LT_HUD, a picture of its own in each language) takes a bit over half its
 * picture: a key picture whole in its place is far too big (seen 2026-12-24), so it is made as the layers are,
 * the small key in the middle of an empty picture. */
#define HUD_L(hash, name) { hash, name, 41, 41, 20.5f, 20.5f, 1 }
static const Panel k_panel[] = {
    HUD_L(0x190993FBE8B23D29ull, "190993FBE8B23D29_trigger.png"),
    HUD_L(0x094E4D6C21EABB58ull, "094E4D6C21EABB58_trigger.png"),
    HUD_L(0xD959B940422DA879ull, "D959B940422DA879_trigger.png"),
    HUD_L(0x9C9384C2BA8BC6FEull, "9C9384C2BA8BC6FE_trigger.png"),
    { 0x49A60840DA2E809Eull, "49A60840DA2E809E_invSelectL.png", 128, 128, 102.7f, 56.1f },
    { 0x3EE6A5B81CD18C26ull, "3EE6A5B81CD18C26_invSelectMultiL.png", 128, 64, 57.0f, 12.0f },
    { 0xBC075C2B35F019D0ull, "BC075C2B35F019D0_invSelectR.png", 128, 128, 68.4f, 31.1f },
    { 0x9ED21CE53A249576ull, "9ED21CE53A249576_invSelectMultiU.png", 128, 128, 48.0f, 33.0f },
};
#define PANELS ((int)(sizeof k_panel / sizeof k_panel[0]))

static const Panel *panel_of(const char *file)
{
    int i;
    for (i = 0; i < PANELS; i++)
        if (!strcmp(k_panel[i].file, file))
            return &k_panel[i];
    return NULL;
}

/* A key's badge on a panel's layer, as a PNG at path. */
static void key_layer(const Panel *p, const char *key, const char *path)
{
    const int w = p->w * LAYER_K, h = p->h * LAYER_K;
    const int x0 = (int)(p->cx * LAYER_K + 0.5f) - BADGE / 2, y0 = (int)(p->cy * LAYER_K + 0.5f) - BADGE / 2;
    char src[sizeof s_dir + 96];
    size_t size = 0, len = 0;
    unsigned char *badge, *px;
    void *png;
    FILE *f;
    int y;

    snprintf(src, sizeof src, "%s/Keyboard/badges/%s.rgba", s_dir, key);
    badge = (unsigned char *)berri_slurp(src, &size);
    if (!badge || size != (size_t)BADGE * BADGE * 4 || x0 < 0 || y0 < 0 || x0 + BADGE > w || y0 + BADGE > h
        || !(px = (unsigned char *)calloc((size_t)w * h, 4))) {
        fprintf(stderr, "[PROMPTS] no key badge %s: %s keeps its badge\n", src, p->file);
        free(badge);
        return;
    }
    for (y = 0; y < BADGE; y++)
        memcpy(px + ((size_t)(y0 + y) * w + x0) * 4, badge + (size_t)y * BADGE * 4, (size_t)BADGE * 4);
    png = tdefl_write_image_to_png_file_in_memory_ex(px, w, h, 4, &len, 6, MZ_FALSE);
    if (png && (f = fopen(path, "wb")) != NULL) {
        fwrite(png, 1, len, f);
        fclose(f);
    }
    mz_free(png);
    free(px);
    free(badge);
}

/* The panels' layers of what shows now: a controller set's (set: its name), the keys' (keys: their layer
 * folder), or none (both NULL). */
static void badge_layers(const char *set, const char *keys)
{
    static char path[sizeof k_panel / sizeof k_panel[0]][MAX_PATH * 3 + 128];
    uint64_t hash[PANELS];
    const char *file[PANELS];
    int i, n = 0;

    for (i = 0; (set || keys) && i < PANELS; i++) {
        if (k_panel[i].whole)
            continue;
        if (set)
            snprintf(path[n], sizeof path[0], "%s/layers/%s/%s", s_dir, set, k_panel[i].file);
        else
            snprintf(path[n], sizeof path[0], "%s/%s", keys, k_panel[i].file);
        if (!berri_has(path[n]))
            continue;
        hash[n] = k_panel[i].hash;
        file[n] = path[n];
        n++;
    }
    tex_packs_layers(1, hash, file, n);
}

/* The folder of a key list: the keys' pictures under the buttons' names. Made once; "" when it can't be. */
static void keys_folder(const PromptKey *map, int n, uint64_t sig, char *dir, size_t dir_size)
{
    char path[sizeof s_dir + 96], to[MAX_PATH * 3];
    const char *save = settings_save_dir();
    FILE *f;
    int i;

    dir[0] = 0;
    if (!save || !*save || strlen(save) + 64 > sizeof to)
        return;
    snprintf(to, sizeof to, "%s/prompt_keys", save);
    CreateDirectoryA(to, NULL);
    snprintf(to, sizeof to, "%s/prompt_keys/%016llX_%X", save, (unsigned long long)sig, (unsigned)s_keys_stamp);
    snprintf(path, sizeof path, "%s/done", to);
    if ((f = fopen(path, "rb")) != NULL) {
        fclose(f);
        snprintf(dir, dir_size, "%s", to);
        return;
    }
    CreateDirectoryA(to, NULL);
    snprintf(path, sizeof path, "%s_layers", to);       /* beside it: a pack's subfolders are replacements too */
    CreateDirectoryA(path, NULL);
    for (i = 0; i < n; i++) {
        size_t size;
        void *png;
        char out[MAX_PATH * 3 + 64];
        const Panel *panel = panel_of(map[i].file);

        if (panel) {
            snprintf(out, sizeof out, panel->whole ? "%s/%s" : "%s_layers/%s", to, map[i].file);
            key_layer(panel, map[i].key, out);
            continue;
        }
        snprintf(path, sizeof path, "%s/Keyboard/keys/%s.png", s_dir, map[i].key);
        if (!(png = berri_slurp(path, &size))) {
            fprintf(stderr, "[PROMPTS] no key picture %s: %s keeps its button\n", path, map[i].file);
            continue;
        }
        snprintf(out, sizeof out, "%s/%s", to, map[i].file);
        if ((f = fopen(out, "wb")) != NULL) {
            fwrite(png, 1, size, f);
            fclose(f);
        }
        free(png);
    }
    snprintf(path, sizeof path, "%s/done", to);
    if ((f = fopen(path, "wb")) != NULL)
        fclose(f);
    snprintf(dir, dir_size, "%s", to);
}

static void poll_locked(ULONGLONG now, ULONGLONG *changed_at);
static int picked(void);

/* The set of the controller used last. Generic: "on the steam deck and when a player is using a controller that is
 * not an xbox, playstation, or switch controller" (the user 2026-12-23, again 2026-12-25): the toolkit's kind 3 (a
 * pad SDL knows as none of the three), and the Deck's own controls (an Xbox-style pad to the game). */
static int pad_set(void)
{
    if (s_kind == 1)
        return SET_PS;
    if (s_kind == 2)
        return SET_SWITCH;
    if (s_kind == 3 || xbox_HostIsSteamDeck())
        return SET_GENERIC;
    return sharp_gui_on() ? SET_XBOX : SET_NONE;
}

const char *prompt_words(const char *text, int english)
{
    static const char *const names[4][10] = {
        { "A", "B", "X", "Y", "LB", "RB", "LT", "RT", "Start", "Back" },
        { N_("Cross"), N_("Circle"), N_("Square"), N_("Triangle"), "L1", "R1", "L2", "R2", "Options", "Create" },
        { "B", "A", "Y", "X", "L", "R", "ZL", "ZR", "+", "-" },     /* by their place: its B is the bottom one */
        { "A", "B", "X", "Y", "LB", "RB", "LT", "RT", "Start", "Back" },
    };
    static char ring[32][1400];
    static int at;
    char *out, word[40];
    size_t o = 0, n, i;
    int set = 0, k;

    if (!text || !strchr(text, '{'))
        return text;
    if (!english) {
        k = picked();
        if (k < 0 || k == SET_NONE)     /* automatic, or the keyboard's pictures picked: the controller's own kind */
            k = pad_set();
        set = k == SET_PS ? 1 : k == SET_SWITCH ? 2 : k == SET_GENERIC ? 3 : 0;
    }
    out = ring[at++ & 31];
    while (*text && o + 48 < sizeof ring[0]) {
        const char *const end = *text == '{' ? strchr(text, '}') : NULL, *put = NULL;
        n = end ? (size_t)(end - text - 1) : 0;
        if (n && n < sizeof word) {
            memcpy(word, text + 1, n);
            word[n] = 0;
            for (i = 0; i < 10 && !put; i++)
                if (!strcmp(word, names[0][i]))
                    put = set == 1 && i < 4 ? T(names[1][i]) : names[set][i];
            if (!put)
                put = controls_row_label(word);
        }
        if (put) {
            o += (size_t)snprintf(out + o, sizeof ring[0] - o, "%s", put);
            if (o >= sizeof ring[0])
                o = sizeof ring[0] - 1;
            text = end + 1;
        } else {
            out[o++] = *text++;
        }
    }
    out[o] = 0;
    return out;
}

static int wanted(void)
{
    const LONG f = s_forced;
    int pad;

    int i;

    if (f != -2)
        return (int)f;
    /* The player's pick (settings.ini button_prompts, the menus' "Button Prompts"; the user 2026-12-25: "add a
     * settings to have it change automatically, or let players select which shows manually"): a set's name, or
     * auto. */
    i = picked();
    if (i >= SET_NONE)
        return i;
    if (s_keys && !overlay_pad_last() && controls_keyboard_port() == 0)
        return SET_KEYS;
    if (overlay_pad_last() && (pad = controls_pad_of_port(0)) >= 0)
        s_kind = xbox_InputHostPadKind((DWORD)pad);
    return pad_set();
}

static ULONGLONG s_checked, s_changed;
static volatile LONG s_busy;

void prompt_set_poll(void)
{
    const ULONGLONG now = GetTickCount64();

    if (now - s_checked < PROMPT_CHECK_MS || InterlockedCompareExchange(&s_busy, 1, 0))
        return;                         /* called from the game's thread and the executor's: one at a time */
    s_checked = now;
    poll_locked(now, &s_changed);
    InterlockedExchange(&s_busy, 0);
}

void prompt_set_now(void)
{
    ULONGLONG none = 0;                 /* no wait after the last change */
    int tries;

    for (tries = 0; InterlockedCompareExchange(&s_busy, 1, 0); tries++) {
        if (tries > 200)
            return;
        Sleep(1);
    }
    s_checked = GetTickCount64();
    poll_locked(s_checked, &none);
    if (none)
        s_changed = none;
    InterlockedExchange(&s_busy, 0);
}

static void poll_locked(ULONGLONG now, ULONGLONG *changed_at)
{
    char dir[MAX_PATH * 3 + 64];
    PromptKey map[PROMPT_KEYS_MAX];
    uint64_t sig = 0;
    int want, n = 0, i;
    ULONGLONG changed = *changed_at;

    if (!s_looked)
        look();
    if (!s_dir[0])
        return;
    want = wanted();
    prompt_keys_showing(want == SET_KEYS && s_keys);
    if (want == SET_KEYS) {
        /* The keys of the screen that is up; none: the last controller's set (or the game's own). */
        n = s_keys ? prompt_keys_now(map, PROMPT_KEYS_MAX) : 0;
        if (n <= 0) {
            want = pad_set();
        } else {
            const char *p;
            sig = 0xCBF29CE484222325ull;
            for (i = 0; i < n; i++) {
                for (p = map[i].file; *p; p++)
                    sig = (sig ^ (unsigned char)*p) * 0x100000001B3ull;
                for (p = map[i].key; *p; p++)
                    sig = (sig ^ (unsigned char)*p) * 0x100000001B3ull;
                sig = (sig ^ 0xFFu) * 0x100000001B3ull;
            }
        }
    }
    if (want == s_shown && (want != SET_KEYS || sig == s_keys_sig))
        return;
    /* A change of device waits (a press on each in turn would reload the pictures each time); the keys of another
     * screen don't. */
    if (!(want == SET_KEYS && s_shown == SET_KEYS) && changed && now - changed < PROMPT_SETTLE_MS)
        return;
    *changed_at = now;
    if (want == SET_NONE) {
        tex_packs_prompts(NULL);
        badge_layers(NULL, NULL);
    } else if (want == SET_KEYS) {
        char layers[MAX_PATH * 3 + 80];
        keys_folder(map, n, sig, dir, sizeof dir);
        if (!dir[0])
            return;
        tex_packs_prompts(dir);
        snprintf(layers, sizeof layers, "%s_layers", dir);
        badge_layers(NULL, layers);
        if (s_shown == SET_KEYS) {      /* another screen's keys: one short line */
            fprintf(stderr, "[PROMPTS] the keys of another screen (%d pictures, %016llX)\n", n, (unsigned long long)sig);
            s_keys_sig = sig;
            return;
        }
        s_keys_sig = sig;
    } else {
        snprintf(dir, sizeof dir, "%s/%s", s_dir, k_set[want]);
        if (!is_set(dir)) {
            fprintf(stderr, "[PROMPTS] no folder %s: the buttons stay as they are\n", dir);
            s_shown = want;             /* said once */
            return;
        }
        tex_packs_prompts(dir);
        badge_layers(k_set[want], NULL);
    }
    fprintf(stderr, "[PROMPTS] the button pictures: %s (was %s)\n", want == SET_NONE ? "the game's own" : k_set[want],
            s_shown == SET_NONE ? "the game's own" : k_set[s_shown]);
    s_shown = want;
    InterlockedIncrement(&s_generation);        /* our own menus read their pictures again */
}

int prompt_set_generation(void)
{
    return (int)s_generation;
}

int prompt_set_file(const char *name, char *out, size_t size)
{
    const int set = s_shown;
    const char *save = settings_save_dir();
    char src[sizeof s_dir + 128], to[MAX_PATH * 3];
    size_t n = 0;
    void *png;
    FILE *f;

    if (size)
        out[0] = 0;
    if (set < SET_XBOX || set > SET_GENERIC || !s_dir[0])
        return 0;
    snprintf(src, sizeof src, "%s/%s/%s.png", s_dir, k_set[set], name);
    if (!berri_inside(src)) {           /* a loose folder: the file itself */
        if (!berri_has(src))
            return 0;
        snprintf(out, size, "%s", src);
        return 1;
    }
    /* Inside a package: copied out (the menus read pictures from files). Again when its size is another. */
    if (!save || !*save || strlen(save) + 96 > sizeof to || !(png = berri_slurp(src, &n)))
        return 0;
    snprintf(to, sizeof to, "%s/prompt_keys", save);
    CreateDirectoryA(to, NULL);
    snprintf(to, sizeof to, "%s/prompt_keys/set_%s", save, k_set[set]);
    CreateDirectoryA(to, NULL);
    snprintf(to, sizeof to, "%s/prompt_keys/set_%s/%s.png", save, k_set[set], name);
    if ((f = fopen(to, "rb")) != NULL) {
        long have;
        fseek(f, 0, SEEK_END);
        have = ftell(f);
        fclose(f);
        if (have != (long)n)
            f = NULL;
    }
    if (!f && (f = fopen(to, "wb")) != NULL) {
        fwrite(png, 1, n, f);
        fclose(f);
    }
    free(png);
    snprintf(out, size, "%s", to);
    return 1;
}

/* The set the player picked (settings.ini button_prompts), SET_NONE - 1 for auto. */
static int picked(void)
{
    const char *pick = settings_get("button_prompts");
    int i;

    if (pick && *pick && _stricmp(pick, "auto"))
        for (i = 0; i < SET_COUNT; i++)
            if (!_stricmp(pick, k_set[i]) && (i != SET_KEYS || s_keys))
                return i;
    return SET_NONE - 1;
}

int prompt_set_pick(void)
{
    const LONG f = s_forced;
    const int set = f != -2 ? (int)f : picked();

    return set == SET_KEYS ? 0 : set >= SET_XBOX && set <= SET_GENERIC ? 1 : -1;
}

int prompt_set_pad_prompts(void)
{
    const int pick = prompt_set_pick();

    return pick >= 0 ? pick : overlay_pad_last() ? 1 : 0;
}

int prompt_set_shown(void)
{
    return s_shown != SET_NONE;
}

int prompt_set_force(const char *word)
{
    int i;

    if (!_stricmp(word, "auto")) {
        InterlockedExchange(&s_forced, -2);
        return 1;
    }
    if (!_stricmp(word, "off")) {
        InterlockedExchange(&s_forced, SET_NONE);
        return 1;
    }
    for (i = 0; i < SET_COUNT; i++)
        if (!_stricmp(word, k_set[i])) {
            InterlockedExchange(&s_forced, i);
            return 1;
        }
    return 0;
}

const char *prompt_set_state(void)
{
    static char line[200];
    const LONG f = s_forced;

    if (!s_looked)
        look();
    if (!s_dir[0])
        return "off (no sets: <textures>\\buttons.berri or RECOMP_PROMPTS_DIR)";
    snprintf(line, sizeof line, "%s%s%s, showing %s", f == -2 ? "auto" : f == SET_NONE ? "off" : k_set[f],
             f == -2 && picked() >= SET_NONE ? ", the Button Prompts setting: " : "",
             f == -2 && picked() >= SET_NONE ? k_set[picked()] : "",
             s_shown == SET_NONE ? "the game's own" : k_set[s_shown]);
    return line;
}
