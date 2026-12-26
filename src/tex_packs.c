/*
 * Texture packs (to-do 288, SPEC 9.3 "Texture packs"): folders in
 * <textures>\packs\<name>\ (the textures folder next to the .exe,
 * RECOMP_TEX_REPLACE), each read with all its subfolders by the toolkit's
 * tex_replace.c, the top pack first: it wins on a texture two packs change.
 * The PNGs right in <textures> (our title logo) stay on underneath.
 *
 * A PNG in a pack goes by the texture pack kit's name: its path inside the
 * pack as the export lays it out (zpackage\Level\BarnInside\
 * BarnInside_texturefile34.png), which the name table
 * <save>\assets\texnames.tsv (texkit.h; made by the launcher's game-assets
 * step from the player's own files) turns into the texture's hash; or, as in
 * <textures> itself, by a hash at the start of its name.
 *
 * Packs are named, never given as paths: a name with a folder separator,
 * "." / "..", or a character Windows refuses in a folder name is left out,
 * so nothing outside packs\ is read (above all textures\dump, the kit's
 * export: read as a pack it would load all 9,624 of its PNGs).
 *
 * Which packs: RECOMP_TEX_PACKS at start (a developer switch, to-do 288 part
 * 2a), then tex_packs_set while the game runs (the console's texpacks, part
 * 2b): the toolkit lists the folders again between two frames and draws
 * every texture again. The setting, the F2 list and the launcher's come
 * next.
 *
 * Under every pack: the sharper text and buttons (to-do 53, sharp_gui.c),
 * <save>\assets\sharp\, made by the carve, when the stamp says they were made
 * and F2 Display "Sharper Text and Buttons" is on (sharp_gui,
 * RECOMP_SHARP_GUI). A pack the player turns on still wins over them.
 */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "caff_cache.h"
#include "data_dir.h"
#include "host_path.h"
#include "settings.h"
#include "sharp_gui.h"
#include "tex_packs.h"

/* The toolkit's tex_replace.h (src/kernel, not on our include path). */
typedef uint64_t (*TexReplaceNamer)(const char *path_in_pack, void *ctx);
extern void tex_replace_set_namer(TexReplaceNamer namer, void *ctx);
extern int  tex_replace_set_packs(const char *const *dirs, int n);
extern void tex_replace_prefetch(const uint64_t *hashes, int n);
typedef void (*TexReplaceEditor)(uint64_t hash, uint32_t *px, uint32_t w, uint32_t h, void *ctx);
extern void tex_replace_set_editor(const uint64_t *hashes, int n, TexReplaceEditor fn, void *ctx);
static void fixes_start(void);

#define NAME_SLOTS (1u << 16)           /* over twice the disc's 20,073 pictures */
#define MAX_PACKS  64                   /* the toolkit's limit too */
#define MAX_CANT   5                    /* "can't be replaced" lines said */

typedef struct {
    const char *path;                   /* lower case, '\' separators; into s_text */
    uint64_t    hash;                   /* 0: the kit says nothing can replace it */
} NameSlot;

static char     *s_text;                /* the table's text, kept for the slots */
static NameSlot *s_slot;
static int       s_names, s_cant;
static int       s_names_tried;         /* the table read (or tried) once */

static char      s_root[MAX_PATH * 3];  /* the textures folder, '\' separators; "" = off */
static char      s_save[MAX_PATH * 3];  /* the save folder (the name table's) */
static char      s_on[4096];            /* the packs on now, "A|B" */
static char      s_sharp_dir[MAX_PATH * 3]; /* <save>\assets\sharp when made; "" = none */
static int       s_sharp = -1;          /* F2 "Sharper Text and Buttons"; -1 = not read yet */
static char      s_prompt_dir[MAX_PATH * 3];    /* the button set of the controller used last (prompt_set.c); "" = none */

int sharp_gui_on(void)
{
    if (s_sharp < 0) {
        const char *e = getenv("RECOMP_SHARP_GUI");
        s_sharp = !(e && (!strcmp(e, "0") || !_stricmp(e, "off")));
    }
    return s_sharp;
}

void conker_SetSharpGui(int on)
{
    s_sharp = on != 0;
    fprintf(stderr, "[TEXPACK] sharper text and buttons %s\n", s_sharp ? "on" : "off");
    if (s_root[0])
        tex_packs_set(s_on);
}

static uint32_t fnv(const char *s)
{
    uint32_t h = 2166136261u;
    for (; *s; s++)
        h = (h ^ (uint8_t)*s) * 16777619u;
    return h;
}

/* Windows file names don't mind case; '/' as '\'. (Every name on the disc
 * is ASCII.) */
static void fold(char *s)
{
    for (; *s; s++) {
        if (*s >= 'A' && *s <= 'Z')
            *s = (char)(*s + 32);
        else if (*s == '/')
            *s = '\\';
    }
}

static int hex16(const char *s, uint64_t *out)
{
    uint64_t h = 0;
    int i;

    for (i = 0; i < 16; i++) {
        char c = s[i];
        int v = c >= '0' && c <= '9' ? c - '0'
              : c >= 'a' && c <= 'f' ? c - 'a' + 10
              : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (v < 0)
            return 0;
        h = h << 4 | (uint64_t)v;
    }
    *out = h;
    return !s[16];
}

static void insert(const char *path, uint64_t hash)
{
    uint32_t i = fnv(path) & (NAME_SLOTS - 1);

    if (s_names >= (int)(NAME_SLOTS / 2))
        return;
    for (; s_slot[i].path; i = (i + 1) & (NAME_SLOTS - 1))
        if (!strcmp(s_slot[i].path, path))
            return;                     /* the first line wins (none twice on the disc) */
    s_slot[i].path = path;
    s_slot[i].hash = hash;
    s_names++;
}

/* The table's lines "<hash or ->\t<path>" into the slots, in place. */
static int load_names(const char *save)
{
    size_t n;
    char *t = caff_cache_names(save, &n), *line, *next;

    if (!t)
        return 0;
    if (!(s_slot = calloc(NAME_SLOTS, sizeof *s_slot))) {
        free(t);
        return 0;
    }
    line = strchr(t, '\n');             /* past "texnames\t1" */
    for (line = line ? line + 1 : t + n; *line; line = next) {
        char *end = strchr(line, '\n'), *tab;
        uint64_t h = 0;

        next = end ? end + 1 : line + strlen(line);
        if (end) {
            *end = 0;
            if (end > line && end[-1] == '\r')
                end[-1] = 0;
        }
        if (!(tab = strchr(line, '\t')))
            continue;
        *tab = 0;
        if (strcmp(line, "-") && !hex16(line, &h))
            continue;
        fold(tab + 1);
        insert(tab + 1, h);
    }
    s_text = t;
    return 1;
}

/* The toolkit's namer: a PNG's path inside a pack -> the hash it replaces. */
static uint64_t namer(const char *path_in_pack, void *ctx)
{
    char k[1024];
    uint32_t i;

    (void)ctx;
    if (!s_slot || strlen(path_in_pack) >= sizeof k)
        return 0;
    strcpy(k, path_in_pack);
    fold(k);
    for (i = fnv(k) & (NAME_SLOTS - 1); s_slot[i].path; i = (i + 1) & (NAME_SLOTS - 1))
        if (!strcmp(s_slot[i].path, k)) {
            if (!s_slot[i].hash && s_cant++ < MAX_CANT)
                fprintf(stderr, "[TEXPACK] %s: the game can't replace that texture (a cube map, a "
                        "volume texture or a frame it reads elsewhere: the replace column of "
                        "textures.tsv)\n", path_in_pack);
            return s_slot[i].hash;
        }
    return 0;
}

static char *trim(char *s)
{
    char *e;

    while (*s == ' ' || *s == '\t')
        s++;
    e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t'))
        *--e = 0;
    return s;
}

/* A folder right in packs\: no separator, no "." / "..", nothing Windows
 * refuses in a folder name (which also can't end in a dot). */
static int good_name(const char *s)
{
    size_t n = strlen(s);

    if (!n || n > 120 || s[n - 1] == '.')
        return 0;
    for (; *s; s++)
        if ((unsigned char)*s < 0x20 || strchr("\\/:*?\"<>|", *s))
            return 0;
    return 1;
}

void tex_packs_start(const char *save_dir)
{
    const char *v = getenv("RECOMP_TEX_PACKS"), *base = getenv("RECOMP_TEX_REPLACE");
    char *p;
    size_t r;

    fixes_start();
    if (save_dir && strlen(save_dir) < sizeof s_save)
        strcpy(s_save, save_dir);
    if (!base || !*base || strlen(base) >= sizeof s_root) {
        if (v && *v)
            fprintf(stderr, "[TEXPACK] the textures folder is off (RECOMP_TEX_REPLACE) or its "
                    "name too long: no packs\n");
        return;
    }
#ifndef _WIN32
    /* The AppImage (to-do 346): the packs are in its data folder's
     * textures/, which the launcher makes them in; our title logo stays in
     * the textures/ inside it (RECOMP_TEX_REPLACE, main.c). */
    if (conker_data_dir() && strlen(conker_data_dir()) + sizeof "/textures" <= sizeof s_root)
        sprintf(s_root, "%s/textures", conker_data_dir());
    else
#endif
    strcpy(s_root, base);
    for (p = s_root; *p; p++)           /* as the toolkit writes it in its lines */
        if (*p == '/')
            *p = '\\';
    r = strlen(s_root);
    while (r > 1 && s_root[r - 1] == '\\')
        s_root[--r] = 0;
    /* The sharper text and buttons, when the carve made them (to-do 53). */
    if (s_save[0] && caff_cache_sharp(s_save)
        && snprintf(s_sharp_dir, sizeof s_sharp_dir, "%s\\assets\\" SHARP_DIR, s_save)
           >= (int)sizeof s_sharp_dir)
        s_sharp_dir[0] = 0;
    if (!s_sharp_dir[0])
        fprintf(stderr, "[TEXPACK] no sharper text and buttons in %s\\assets (the launcher's "
                "\"Preparing game assets\" makes them)\n", s_save);
    if (v && *v) {
        if (settings_pack_count())
            fprintf(stderr, "[TEXPACK] RECOMP_TEX_PACKS is set: settings.ini's [texture_packs] "
                    "not used at start\n");
        tex_packs_set(v);
        return;
    }
    {
        /* settings.ini's on packs, in its order (the menu writes them). */
        char list[sizeof s_on];
        int i, n = settings_pack_count();
        size_t at = 0;

        list[0] = 0;
        for (i = 0; i < n; i++) {
            const char *name = settings_pack_name(i);
            size_t len = strlen(name);
            if (!settings_pack_on(i))
                continue;
            if (at + len + 2 > sizeof list)
                break;                  /* 64 names of 127 bytes fit; never reached */
            if (at)
                list[at++] = '|';
            memcpy(list + at, name, len + 1);
            at += len;
        }
        if (at || (s_sharp_dir[0] && sharp_gui_on()))
            tex_packs_set(list);
    }
}

/* The context pads' picture folders (to-do 464), above every pack. */
#define MAX_PADS 8
static char    s_pad_dir[MAX_PADS][MAX_PATH * 3];
static int     s_pad_dirs;
static SRWLOCK s_set_lock = SRWLOCK_INIT;       /* the list is set by the menus' thread and the game's */

static int packs_set(const char *v);

int tex_packs_set(const char *v)
{
    int n;

    AcquireSRWLockExclusive(&s_set_lock);
    n = packs_set(v);
    ReleaseSRWLockExclusive(&s_set_lock);
    return n;
}

void tex_packs_pads(const char *const *dirs, int n)
{
    char on[sizeof s_on];
    int i;

    AcquireSRWLockExclusive(&s_set_lock);
    for (i = 0, s_pad_dirs = 0; i < n && s_pad_dirs < MAX_PADS; i++)
        if (dirs[i] && strlen(dirs[i]) < sizeof s_pad_dir[0])
            strcpy(s_pad_dir[s_pad_dirs++], dirs[i]);
    if (s_root[0]) {
        strcpy(on, s_on);
        packs_set(on);
    } else {
        const char *d[MAX_PADS + 1];
        int k = 0;
        for (i = 0; i < s_pad_dirs; i++)
            d[k++] = s_pad_dir[i];
        if (s_prompt_dir[0])
            d[k++] = s_prompt_dir;
        tex_replace_set_packs(d, k);
    }
    if (s_pad_dirs)
        fprintf(stderr, "[TEXPACK] context pad pictures: %d folders above the packs (%s ...)\n", s_pad_dirs, s_pad_dir[0]);
    else
        fprintf(stderr, "[TEXPACK] context pad pictures: none\n");
    ReleaseSRWLockExclusive(&s_set_lock);
}

const char *tex_packs_root(void)
{
    return s_root;
}

static int packs_set(const char *v);

/* The Barn's pad (the user 2026-12-23, "I see the rectangle. Yes, fix it please"): the pad inside the barn is two
 * pieces of the level, a middle quad and a ring round it, each with its own island in the level's baked light map
 * (BarnInside_texturefile79). The quad's island is about a fifth darker than the ring's texels round its hole, and
 * two island edges read dark gutter texels, so a faint rectangle shows round the letter (the original game's own
 * look). The light map is changed as it goes up, by rule, nothing of it shipped: the quad's island takes the ring's
 * brightness, its gutter takes its edge texels, the ring's hole is filled from its rim. Texel places as in the 256
 * picture (docs/research/button-prompts.md, the trace's report). */
#define BARN_LM 0x56B067B7A304F5AEull

static void barn_lightmap(uint64_t hash, uint32_t *px, uint32_t w, uint32_t h, void *ctx)
{
    const uint32_t k = w / 256u;                /* a pack's bigger picture: the same places, k times as big */
    double in[3] = { 0, 0, 0 }, rim[3] = { 0, 0, 0 }, f[3];
    uint32_t x, y, c, n = 0, m = 0, pass;

    (void)hash; (void)ctx;
    if (!k || w != h || w != 256u * k)
        return;
#define AT(X, Y) px[(size_t)(Y) * w + (X)]
    for (y = 102u * k; y < 123u * k; y++)       /* the quad's island */
        for (x = 213u * k; x < 244u * k; x++, n++)
            for (c = 0; c < 3; c++)
                in[c] += (AT(x, y) >> (8 * c)) & 0xFFu;
    for (x = 204u * k; x < 215u * k; x++, m += 2)       /* the ring's texels round its hole */
        for (c = 0; c < 3; c++)
            rim[c] += ((AT(x, 186u * k) >> (8 * c)) & 0xFFu) + ((AT(x, 194u * k - 1u) >> (8 * c)) & 0xFFu);
    for (y = 186u * k; y < 194u * k; y++, m += 2)
        for (c = 0; c < 3; c++)
            rim[c] += ((AT(204u * k, y) >> (8 * c)) & 0xFFu) + ((AT(215u * k - 1u, y) >> (8 * c)) & 0xFFu);
    for (c = 0; c < 3; c++) {
        f[c] = in[c] > 0 ? (rim[c] / m) / (in[c] / n) : 1.0;
        if (f[c] < 1.0 || f[c] > 1.6)
            return;                             /* not the picture this rule is for */
    }
    for (y = 102u * k; y < 123u * k; y++)
        for (x = 213u * k; x < 244u * k; x++) {
            uint32_t v = AT(x, y) & 0xFF000000u;
            for (c = 0; c < 3; c++) {
                double q = ((AT(x, y) >> (8 * c)) & 0xFFu) * f[c] + 0.5;
                v |= (uint32_t)(q > 255.0 ? 255.0 : q) << (8 * c);
            }
            AT(x, y) = v;
        }
    for (y = 100u * k; y < 102u * k; y++)       /* its gutter: the edge texels one texel outward */
        for (x = 213u * k; x < 244u * k; x++)
            AT(x, y) = AT(x, 102u * k);
    for (y = 100u * k; y < 123u * k; y++) {
        for (x = 212u * k; x < 213u * k; x++)
            AT(x, y) = AT(213u * k, y);
        for (x = 244u * k; x < 245u * k; x++)
            AT(x, y) = AT(244u * k - 1u, y);
    }
    for (pass = 0; pass < 200u * k; pass++)     /* the ring's hole: filled from its rim, averaged in */
        for (y = 187u * k; y < 193u * k; y++)
            for (x = 205u * k; x < 214u * k; x++) {
                uint32_t v = AT(x, y) & 0xFF000000u;
                for (c = 0; c < 3; c++)
                    v |= ((((AT(x - 1, y) >> (8 * c)) & 0xFFu) + ((AT(x + 1, y) >> (8 * c)) & 0xFFu)
                           + ((AT(x, y - 1) >> (8 * c)) & 0xFFu) + ((AT(x, y + 1) >> (8 * c)) & 0xFFu) + 2u) / 4u) << (8 * c);
                AT(x, y) = v;
            }
#undef AT
}

static void fixes_start(void)
{
    static const uint64_t hashes[] = { BARN_LM };
    const char *e = getenv("RECOMP_BARN_PAD_FIX");

    if (e && !strcmp(e, "0")) {
        fprintf(stderr, "[TEXPACK] the Barn pad's light map is left as the game has it (RECOMP_BARN_PAD_FIX=0)\n");
        return;
    }
    tex_replace_set_editor(hashes, 1, barn_lightmap, NULL);
}

extern void tex_replace_set_layers(const uint64_t *hashes, const char *const *paths, int n);

#define LAYERS_MAX 64                   /* the toolkit's most */
static SRWLOCK s_layer_lock = SRWLOCK_INIT;
static struct { uint64_t hash; char path[MAX_PATH * 3 + 128]; } s_layer[2][LAYERS_MAX];
static int s_layers[2];

void tex_packs_layers(int owner, const uint64_t *hashes, const char *const *paths, int n)
{
    static uint64_t hash[LAYERS_MAX];
    static const char *path[LAYERS_MAX];
    int o, i, k = 0;

    if (owner < 0 || owner > 1)
        return;
    AcquireSRWLockExclusive(&s_layer_lock);
    s_layers[owner] = 0;
    for (i = 0; i < n && s_layers[owner] < LAYERS_MAX; i++) {
        if (!paths[i] || strlen(paths[i]) >= sizeof s_layer[0][0].path)
            continue;
        s_layer[owner][s_layers[owner]].hash = hashes[i];
        strcpy(s_layer[owner][s_layers[owner]].path, paths[i]);
        s_layers[owner]++;
    }
    for (o = 0; o < 2; o++)
        for (i = 0; i < s_layers[o]; i++) {
            if (k == LAYERS_MAX) {
                fprintf(stderr, "[TEXPACK] more than %d layers: the last ones are left out\n", LAYERS_MAX);
                o = 2;
                break;
            }
            hash[k] = s_layer[o][i].hash;
            path[k++] = s_layer[o][i].path;
        }
    tex_replace_set_layers(hash, path, k);
    ReleaseSRWLockExclusive(&s_layer_lock);
}

void tex_packs_prompts(const char *dir)
{
    char on[sizeof s_on];

    AcquireSRWLockExclusive(&s_set_lock);
    if (dir && strlen(dir) < sizeof s_prompt_dir)
        strcpy(s_prompt_dir, dir);
    else
        s_prompt_dir[0] = 0;
    if (s_root[0]) {
        strcpy(on, s_on);
        packs_set(on);
    } else {                                    /* the textures folder is off: the pads' folders and this one only */
        const char *d[MAX_PADS + 1];
        int i, k = 0;
        for (i = 0; i < s_pad_dirs; i++)
            d[k++] = s_pad_dir[i];
        if (s_prompt_dir[0])
            d[k++] = s_prompt_dir;
        tex_replace_set_packs(d, k);
    }
    ReleaseSRWLockExclusive(&s_set_lock);
}

static int packs_set(const char *v)
{
    char list[sizeof s_on], on[sizeof s_on], *p, *dirs[MAX_PACKS], *names[MAX_PACKS];
    const char *all[MAX_PACKS];
    int n = 0, i, j, ndirs, ok, nall = 0;

    if (!s_root[0]) {
        fprintf(stderr, "[TEXPACK] the textures folder is off (RECOMP_TEX_REPLACE): no packs\n");
        return -1;
    }
    if (strlen(v) >= sizeof list) {
        fprintf(stderr, "[TEXPACK] the pack list is too long (%u bytes): the packs stay as "
                "they were\n", (unsigned)strlen(v));
        return -1;
    }
    strcpy(list, v);
    on[0] = 0;
    for (p = list; p && n < MAX_PACKS - 1;) {   /* one place left for the sharper set */
        char *bar = strchr(p, '|'), *name = p;

        if (bar)
            *bar = 0;
        p = bar ? bar + 1 : NULL;
        name = trim(name);
        if (!*name)
            continue;
        if (!good_name(name)) {
            fprintf(stderr, "[TEXPACK] \"%s\" left out: a pack is named by its folder in "
                    "%s\\packs, nothing else\n", name, s_root);
            continue;
        }
        for (j = 0; j < n && _stricmp(names[j], name); j++)
            ;
        if (j < n)
            continue;                   /* named twice: the higher place counts */
        if (!(dirs[n] = malloc(strlen(s_root) + strlen(name) + 8))) {
            for (i = 0; i < n; i++)
                free(dirs[i]);
            fprintf(stderr, "[TEXPACK] out of memory: the packs stay as they were\n");
            return -1;
        }
        sprintf(dirs[n], "%s\\packs\\%s", s_root, name);
        names[n++] = name;
        if (on[0])
            strcat(on, "|");
        strcat(on, name);               /* never longer than the list it came from */
    }
    /* The table once, the first time a pack is on (none at start: nothing
     * read). The namer is in place before the toolkit lists the folders. */
    if (n && !s_names_tried) {
        s_names_tried = 1;
        if (load_names(s_save)) {
            tex_replace_set_namer(namer, NULL);
            fprintf(stderr, "[TEXPACK] texture name table: %d names\n", s_names);
        } else {
            fprintf(stderr, "[TEXPACK] no texture name table in %s\\assets (made with the game "
                    "assets the launcher prepares): only PNGs named by hash work in packs\n",
                    s_save);
        }
    }
    /* The sharper text and buttons under every pack (to-do 53). */
    ndirs = n;
    if (s_sharp_dir[0] && sharp_gui_on() && (dirs[ndirs] = _strdup(s_sharp_dir)) != NULL)
        ndirs++;
    /* The controller's button set above the sharper one, under every pack (to-do 292). */
    if (s_prompt_dir[0] && ndirs < MAX_PACKS) {
        if (ndirs > n) {                        /* the sharper folder moves one down */
            dirs[ndirs] = dirs[ndirs - 1];
            dirs[ndirs - 1] = _strdup(s_prompt_dir);
        } else {
            dirs[ndirs] = _strdup(s_prompt_dir);
        }
        if (dirs[ndirs > n ? ndirs - 1 : ndirs])
            ndirs++;
        else if (ndirs > n)
            dirs[ndirs - 1] = dirs[ndirs];      /* out of memory: as it was */
    }
    for (i = 0; i < s_pad_dirs; i++)            /* the context pads' pictures above them all */
        all[nall++] = s_pad_dir[i];
    for (i = 0; i < ndirs && nall < MAX_PACKS; i++)
        all[nall++] = dirs[i];
    ok = tex_replace_set_packs(all, nall);
    if (!ok) {
        fprintf(stderr, "[TEXPACK] out of memory: the packs stay as they were\n");
    } else {
        strcpy(s_on, on);
        if (!n)
            fprintf(stderr, "[TEXPACK] no packs on\n");
        for (i = 0; i < n; i++)
            fprintf(stderr, "[TEXPACK] %d. %s\n", i + 1, dirs[i]);
        fprintf(stderr, "[TEXPACK] sharper text and buttons: %s; the controller's button set: %s\n",
                s_sharp_dir[0] ? (sharp_gui_on() ? s_sharp_dir : "off") : "not made",
                s_prompt_dir[0] ? s_prompt_dir : "none");
    }
    for (i = 0; i < ndirs; i++)
        free(dirs[i]);
    return ok ? n : -1;
}

/* A level starts to load (the game's thread): the pictures the packs have for it are decoded ahead, on threads of the
 * toolkit's, while the loading screen is up. Before, the renderer read them one by one as each was first drawn: with a
 * pack of the whole game's textures the first frames froze for 2 to 5 s at every level change (the user 2026-12-26).
 * The kit's name table says which: a level's own folder names every picture in its package, the shared ones too (98 %
 * of what twelve level loads drew, with the general ones). A multiplayer map's players and guns are in folders of their
 * own, by era. */
void tex_packs_level(const char *folder, int kind)
{
    const int mp = kind != TEX_LEVEL_STORY, map = kind == TEX_LEVEL_MP_WWII || kind == TEX_LEVEL_MP_FUTURE;
    char dir[4][160];
    uint64_t *hash;
    int d, n = 0;
    uint32_t i;

    if (!s_slot || !s_on[0] || !folder || strlen(folder) > 100 || !(hash = malloc((size_t)s_names * sizeof *hash)))
        return;
    snprintf(dir[0], sizeof dir[0], "zpackage\\level\\%s\\", folder);
    snprintf(dir[1], sizeof dir[1], "zpackage\\general\\%s\\", mp ? "multiplayer" : "singleplayer");
    snprintf(dir[2], sizeof dir[2], "zpackage\\timezone\\%s\\", kind == TEX_LEVEL_MP_FUTURE ? "future" : "wwii");
    snprintf(dir[3], sizeof dir[3], "zpackage\\characters\\multi");
    for (d = 0; d < (map ? 4 : 2); d++) {       /* what is seen first, first */
        size_t len;
        fold(dir[d]);
        len = strlen(dir[d]);
        for (i = 0; i < NAME_SLOTS && n < s_names; i++) {
            const char *p = s_slot[i].path;
            if (!p || !s_slot[i].hash || strncmp(p, dir[d], len))
                continue;
            if (d == 3 && (!strncmp(p + len, "frontend", 8)     /* the menus' copies */
                           || (strstr(p, "wwii") != NULL) == (kind == TEX_LEVEL_MP_FUTURE)))
                continue;
            hash[n++] = s_slot[i].hash;
        }
    }
    tex_replace_prefetch(hash, n);
    free(hash);
}

const char *tex_packs_on(void)
{
    return s_on;
}

static int cmp_name(const void *a, const void *b)
{
    return _stricmp((const char *)a, (const char *)b);
}

int tex_packs_found(char (*names)[TEX_PACK_NAME], int max)
{
    char pat8[MAX_PATH * 3];
    HOST_CHAR pat[MAX_PATH];
    HOST_FIND_DATA fd;
    HANDLE f;
    int n = 0;

    if (!s_root[0])
        return -1;
    if (snprintf(pat8, sizeof pat8, "%s\\packs\\*", s_root) >= (int)sizeof pat8
        || !host_from_narrow(CP_UTF8, 0, pat8, -1, pat, MAX_PATH))
        return 0;
    f = host_find_first(pat, &fd);
    if (f == INVALID_HANDLE_VALUE)
        return 0;                       /* no packs folder yet */
    do {
        char u[TEX_PACK_NAME];
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            || !host_to_narrow(CP_UTF8, 0, fd.cFileName, -1, u, (int)sizeof u, NULL, NULL)
            || !good_name(u))           /* also "." and "..": they end in a dot */
            continue;
        if (n < max)
            strcpy(names[n++], u);
    } while (host_find_next(f, &fd));
    FindClose(f);
    qsort(names, (size_t)n, TEX_PACK_NAME, cmp_name);
    return n;
}

int tex_packs_list(TexPack *list, int max)
{
    static char found[MAX_PACKS][TEX_PACK_NAME];
    char used[MAX_PACKS] = { 0 };
    int nf = tex_packs_found(found, MAX_PACKS), n = 0, i, j;

    if (nf < 0)
        return -1;
    /* settings.ini's lines first, for the folders that are there. */
    for (i = 0; i < settings_pack_count() && n < max; i++) {
        for (j = 0; j < nf && _stricmp(found[j], settings_pack_name(i)); j++)
            ;
        if (j == nf || used[j])
            continue;
        used[j] = 1;
        strcpy(list[n].name, found[j]); /* the folder's own spelling */
        list[n++].on = settings_pack_on(i);
    }
    /* Then the new folders, off, by name (found is sorted). */
    for (j = 0; j < nf && n < max; j++)
        if (!used[j]) {
            strcpy(list[n].name, found[j]);
            list[n++].on = 0;
        }
    return n;
}

int tex_packs_save(const TexPack *list, int n)
{
    const char *names[MAX_PACKS];
    int on[MAX_PACKS], i, ok;
    char want[sizeof s_on];
    size_t at = 0;

    if (n > MAX_PACKS)
        n = MAX_PACKS;
    want[0] = 0;
    for (i = 0; i < n; i++) {
        size_t len = strlen(list[i].name);
        names[i] = list[i].name;
        on[i] = list[i].on;
        if (!on[i] || at + len + 2 > sizeof want)
            continue;
        if (at)
            want[at++] = '|';
        memcpy(want + at, list[i].name, len + 1);
        at += len;
    }
    ok = settings_packs_set(n, names, on);
    if (!ok)
        fprintf(stderr, "[TEXPACK] settings.ini could not be written: the packs are not saved\n");
    if (strcmp(want, s_on))             /* an off pack moved changes nothing drawn */
        ok = tex_packs_set(want) >= 0 && ok;
    return ok;
}
