/*
 * A custom map's own sky, fog and music (the Berri Editor's map Properties; docs/berri-exe.md 7h).
 *
 *   sky <Level>                            the sky of that level of the game (its package has the pictures), "sky none" = black
 *   fog <near> <far> <RRGGBB> <most>       from where it starts to where it is full, its colour, the most of it there is (0 to 1; 0 = no fog)
 *   music <tune>                           that tune of the game's (its number, as the console's "tune") the whole match
 *   noise <tune>                           the background noise: that tune instead of the rules map's, "noise none" = quiet
 *
 * Without these lines a map has its story world's own (custom_maps.c, "The story world's sky and lighting").
 *
 * The sky. The game's sky box is six pictures, aid\texture\backdrop\<folder>\<name>, by name: sky type 4 with a set of six name
 * pointers. Set 10 is the one a multiplayer map's own task fills in (message 35, sky_box_set_names 0x00063FF0: 0x00847170 on, in the
 * order left, front, right, back, top, bottom), before sky_box_load 0x000637B0 reads it. We put the wanted level's names there. Its
 * pictures aren't in this match's packages, so they come as loose files, which the game asks for by itself when no package has a name:
 * cut once out of the player's own package of that level into <save>\assets\skies\ and served by caff_redirect.c. Loading, sharing
 * and freeing them stay the game's.
 * Every level with a box has one set of five or six pictures in its package, their names ending in the face's; without a bottom the
 * game shows the top there.
 *
 * The fog. lighting_setup_apply 0x0012B2B0 copies the setup's fog block (the record [0x008493BC]) to where the drawing reads it: at the
 * load and each time the camera goes in or out of water. We change the record before it does. "No fog" is an amount of 0 with the
 * fog left on: switched off, the game's own fall-back is full fog.
 *
 * The music. What plays in a match is the rules map's task script's business: at the level's load it makes a sound set with commands
 * (0x003674B0): 41 make it (args +8 tunes, +0xC wave banks), 44 add a tune, 45 add a bank, 46 done, and the game loads the banks, waits for
 * them, starts the tunes with the match, loops, pauses and ends them. Fortress Deux has one tune, its background noise (223, bank
 * multi_fortress), and no music at all. So we ask for a set with one tune and one bank more and put ours into the last places before the
 * script says it is done; another noise takes the script's place. An empty place or a bank twice in a set hangs or crashes the game: both
 * lists are closed up at the end.
 *
 * The level's own sounds (no line, every map on a story level). A story level has places that make a sound (zones of action 31: fires,
 * waterfalls, fans), and no multiplayer set has their recordings. They were silent, and each try, 2,360 a minute for one fire, held one of
 * the 60 voices for a while: with 15 bots in the HauntedHouse none was left in a third of the time, and guns and shouts were cut off. The
 * banks they need go into the set as ours do (map_look_zones finds which; the Windmill has no such places: its set stays as it is).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "caff.h"
#include "caff_cache.h"
#include "custom_maps.h"
#include "custom_maps_int.h"
#include "host_path.h"
#include "map_files.h"
#include "map_look.h"
#include "recomp_types.h"

extern const char *caff_redirect_dirs(const char **save_dir);                   /* caff_redirect.c */
int caff_redirect_extra(const char *rel, const char *host);

#define CAP  1024
#define NAME 64

static const char *const FACE[6] = { "left", "front", "right", "back", "top", "bottom" };

typedef struct { char level[40], name[6][NAME]; } Sky;      /* name: "Horror\w3_horror_left", "" none */

static char s_sky[40];                          /* this map's "sky" line, "" none */
static Sky s_now;                               /* its pictures, name[0][0] = 0: not there */
static int s_scaled;                            /* the setup's distances are the bigger level's already (this load) */
static int s_fog;                               /* this map has a "fog" line: */
static float s_near, s_far, s_most;
static unsigned s_rgb;
static int s_music, s_noise;                    /* this map's tunes, 0 = no line, s_noise -1 = none at all */
#define PLACE_BANKS 4
static int s_place[PLACE_BANKS], s_nplace;      /* the wave banks the level's own sounds need */

/* ── The files ───────────────────────────────────────────────────────────────────────────────────────────────────── */

static int package_of(const char *game, const char *level, char *path, size_t cap, unsigned long long id[2])
{
    WIN32_FILE_ATTRIBUTE_DATA a;
    HOST_CHAR w[CAP];
    char name[64];
    snprintf(name, sizeof name, "Level\\%s", level);
    if (!caff_resolve_package(game, name, path, cap) || host_from_narrow(CP_UTF8, 0, path, -1, w, CAP) <= 0
        || !host_attributes_ex(w, GetFileExInfoStandard, &a))
        return 0;
    id[0] = (unsigned long long)a.nFileSizeHigh << 32 | a.nFileSizeLow;
    id[1] = (unsigned long long)a.ftLastWriteTime.dwHighDateTime << 32 | a.ftLastWriteTime.dwLowDateTime;
    return 1;
}

static void sky_file(const char *save, const char *level, const char *end, char *out, size_t cap)
{
    snprintf(out, cap, "%s\\assets\\skies\\%s%s", save, level, end);
}

/* The sky's list file ("berrisky 1", the package's size and date, then a face and its name a line) and its pictures: 1 = all there. */
static int sky_read(const char *game, const char *save, const char *level, Sky *o)
{
    char path[CAP], pkg[CAP], line[200], face[16], name[NAME];
    unsigned long long id[2], had[2];
    uint8_t *b;
    size_t n, at = 0;
    int k, faces = 0;
    memset(o, 0, sizeof *o);
    snprintf(o->level, sizeof o->level, "%s", level);
    sky_file(save, level, ".sky", path, sizeof path);
    if (!package_of(game, level, pkg, sizeof pkg, id) || !caff_file_exists(path) || caff_read_file(path, &b, &n))
        return 0;
    while (at < n) {
        size_t e = at;
        while (e < n && b[e] != '\n')
            e++;
        snprintf(line, sizeof line, "%.*s", (int)(e - at < 199 ? e - at : 199), (const char *)b + at);
        at = e + 1;
        if (sscanf(line, "berrisky 1 %llx %llx", &had[0], &had[1]) == 2) {
            if (had[0] != id[0] || had[1] != id[1])
                break;
        } else if (sscanf(line, "%15s %63s", face, name) == 2) {
            for (k = 0; k < 6; k++)
                if (!strcmp(face, FACE[k])) {
                    char end[24];
                    snprintf(end, sizeof end, "_%s.rba", FACE[k]);
                    sky_file(save, level, end, path, sizeof path);
                    if (caff_file_exists(path)) {
                        memcpy(o->name[k], name, NAME);
                        faces++;
                    }
                }
        }
    }
    free(b);
    if (faces < 5 || !o->name[0][0] || !o->name[1][0] || !o->name[2][0] || !o->name[3][0] || !o->name[4][0])
        memset(o->name, 0, sizeof o->name);
    return o->name[0][0] != 0;
}

/* Cut out of the level's package. `begin`: the game's unpacker for this moment (caff.h). */
static int sky_make(const char *game, const char *save, const char *level, int (*begin)(void))
{
    char path[CAP], text[1024], why[200] = "the game has no level of that name";
    unsigned long long id[2];
    CaffPkg *pkg = NULL;
    int rc = -1, i, k, n = 0, faces = 0;
    if (package_of(game, level, path, sizeof path, id)) {
        rc = begin();
        if (rc == CAFF_OK) {
            rc = caff_open(path, caff_guest_unpack, &pkg);
            caff_guest_end();
        }
        if (rc)
            snprintf(why, sizeof why, "%s", caff_strerror(rc));
    }
    if (rc) {
        fprintf(stderr, "[LOOK] the sky of %s can't be made: %s\n", level, why);
        return 0;
    }
    n = snprintf(text, sizeof text, "berrisky 1 %llx %llx\n", id[0], id[1]);
    for (i = 0; i < caff_dir_count(pkg); i++) {
        static const char head[] = "aid\\texture\\backdrop\\", tail[] = "\\default.rba";
        CaffDirEntry e;
        size_t len;
        if (caff_dir_entry(pkg, i, &e) || _strnicmp(e.name, head, sizeof head - 1))
            continue;
        len = strlen(e.name) - (sizeof head - 1);
        if (len <= sizeof tail - 1 || _stricmp(e.name + sizeof head - 1 + len - (sizeof tail - 1), tail))
            continue;
        len -= sizeof tail - 1;
        for (k = 0; k < 6; k++) {
            const size_t f = strlen(FACE[k]);
            const char *name = e.name + sizeof head - 1;
            uint8_t *b;
            size_t nb;
            char end[24];
            if (len >= NAME || len <= f || _strnicmp(name + len - f, FACE[k], f) || memchr(name, ' ', len))
                continue;
            snprintf(end, sizeof end, "_%s.rba", FACE[k]);
            sky_file(save, level, end, path, sizeof path);
            if (caff_write_loose(pkg, i, &b, &nb))
                break;
            if (!caff_make_parent_dirs(path) && !caff_write_file(path, b, nb)) {
                n += snprintf(text + n, sizeof text - (size_t)n, "%s %.*s\n", FACE[k], (int)len, name);
                faces++;
            }
            free(b);
            break;
        }
    }
    caff_close(pkg);
    if (faces < 5) {
        fprintf(stderr, "[LOOK] %s has no sky of its own (%d pictures)\n", level, faces);
        return 0;
    }
    sky_file(save, level, ".sky", path, sizeof path);
    if (caff_write_file(path, (const uint8_t *)text, (size_t)n)) {
        fprintf(stderr, "[LOOK] can't write %s\n", path);
        return 0;
    }
    fprintf(stderr, "[LOOK] the sky of %s made for the custom maps: %d pictures\n", level, faces);
    return 1;
}

static int good_name(const char *level) { return level[0] && _stricmp(level, "none") && !strpbrk(level, "\\/:.*?"); }

void map_look_start(const char *game, const char *save)
{
    const char *p;
    int i;
    map_files_scan();
    for (i = 0; (p = map_files_path(i)) != NULL; i++) {
        char s[512], level[40];
        MapText t;
        Sky o;
        if (!map_text_open(&t, p))
            continue;
        while (map_text_gets(s, sizeof s, &t))
            if ((sscanf(s, "sky %39s", level) == 1 || (sscanf(s, "world %39s", level) == 1 && !_strnicmp(level, "MP", 2))) && good_name(level) && !sky_read(game, save, level, &o))
                sky_make(game, save, level, caff_guest_begin);
        map_text_close(&t);
    }
}

/* ── The map's text ──────────────────────────────────────────────────────────────────────────────────────────────── */

static void tunes_keep_end(void);

void map_look_reset(void)
{
    tunes_keep_end();
    s_sky[0] = 0;
    s_now.name[0][0] = 0;
    s_fog = 0;
    s_scaled = 0;
    s_music = s_noise = 0;
    s_nplace = 0;
}

int map_look_line(const char *kw, const char *line)
{
    if (!strcmp(kw, "sky")) {
        if (sscanf(line, "%*s %39s", s_sky) != 1)
            s_sky[0] = 0;
        return 1;
    }
    if (!strcmp(kw, "fog")) {
        s_fog = sscanf(line, "%*s %f %f %x %f", &s_near, &s_far, &s_rgb, &s_most) == 4 && s_far > s_near + 1.0f && s_most >= 0.0f && s_most <= 1.0f;
        if (!s_fog)
            fprintf(stderr, "[LOOK] can't read: %s\n", line);
        return 1;
    }
    if (!strcmp(kw, "music") || !strcmp(kw, "noise")) {
        char w[16] = "";
        const int noise = kw[0] == 'n', t = sscanf(line, "%*s %15s", w) == 1 ? atoi(w) : 0;
        if (noise)
            s_noise = !_stricmp(w, "none") ? -1 : t > 0 && t < 512 ? t : 0;
        else
            s_music = t > 0 && t < 512 ? t : 0;
        return 1;
    }
    return 0;
}

/* A map on a multiplayer level without a "sky" line has that level's own pictures. */
void map_look_own_sky(const char *level)
{
    if (!s_sky[0])
        snprintf(s_sky, sizeof s_sky, "%s", level);
}

void map_look_ready(void)
{
    const char *save, *game = caff_redirect_dirs(&save);
    int k;
    if (!good_name(s_sky) || !game || !save)
        return;
    if (!sky_read(game, save, s_sky, &s_now) && (!sky_make(game, save, s_sky, caff_guest_begin_running) || !sky_read(game, save, s_sky, &s_now)))
        return;
    for (k = 0; k < 6; k++) {
        char rel[96], end[24], host[CAP];
        if (!s_now.name[k][0])
            continue;
        snprintf(rel, sizeof rel, "texture\\backdrop\\%s\\default.rba", s_now.name[k]);
        snprintf(end, sizeof end, "_%s.rba", FACE[k]);
        sky_file(save, s_sky, end, host, sizeof host);
        if (!caff_redirect_extra(rel, host)) {
            fprintf(stderr, "[LOOK] no room for the sky's pictures\n");
            s_now.name[0][0] = 0;
            return;
        }
    }
}

/* ── In the level's load ─────────────────────────────────────────────────────────────────────────────────────────── */

void map_look_sky(uint32_t rec)
{
    uint32_t at;
    int k;
    if (!s_sky[0])
        return;
    if (!_stricmp(s_sky, "none")) {
        MEM8(rec + 3u) = 3;                     /* (types 0 to 3 draw nothing) */
        fprintf(stderr, "[LOOK] sky: none\n");
        return;
    }
    if (!s_now.name[0][0] || !(at = cm_blk_alloc(6u * NAME))) {
        fprintf(stderr, "[LOOK] the sky of %s isn't there: the level's own\n", s_sky);
        return;
    }
    for (k = 0; k < 6; k++) {
        const char *n = s_now.name[k][0] ? s_now.name[k] : s_now.name[4];
        memcpy((void *)XBOX_PTR(at + (uint32_t)k * NAME), n, NAME);
        MEM32(0x00847170u + 4u * (uint32_t)k) = at + (uint32_t)k * NAME;
    }
    MEM8(rec + 3u) = 4;
    MEM8(rec + 4u) = 10;
    fprintf(stderr, "[LOOK] sky: %s's (%s ...)\n", s_sky, s_now.name[0]);
}

void map_look_fog(void)
{
    const uint32_t p = MEM32(0x008493BCu);
    const float big = cmap_big();
    if (!va_ok(p))
        return;
    if (big != 1.0f && !s_scaled) {             /* the level is bigger ("scale"): so are the fog's distances, in and out of water, and the */
        static const uint8_t at[] = { 0x04, 0x08, 0x18, 0x1C, 0x20, 0x8C, 0x90, 0x94, 0x98 };    /* low fog's heights, light map the players are lit by (middle, size) */
        int i;
        for (i = 0; i < (int)sizeof at; i++)
            MEMF(p + at[i]) *= big;
        MEMF(p + 0x110u) *= big;
        MEMF(p + 0x114u) *= big;
        MEMF(p + 0x124u) *= big;
        MEMF(p + 0x128u) *= big;
        MEMF(p + 0x12Cu) *= big;
        s_scaled = 1;
    }
    if (!s_fog)
        return;
    MEM8(p) = 1;
    MEMF(p + 4u) = s_near;
    MEMF(p + 8u) = s_far;
    MEM8(p + 0xCu) = 0xFF;
    MEM8(p + 0xDu) = (uint8_t)s_rgb;            /* A B G R */
    MEM8(p + 0xEu) = (uint8_t)(s_rgb >> 8);
    MEM8(p + 0xFu) = (uint8_t)(s_rgb >> 16);
    MEMF(p + 0x10u) = 1.0f - s_most;
    MEM8(p + 0x14u) = 0;                        /* (a second fog by height six levels have: theirs) */
}

/* ── The music ───────────────────────────────────────────────────────────────────────────────────────────────────── */

#define SOUND_SET     0x0084702Cu               /* -> the set being made: +0 tunes (0x14 each: tune, volume, channels, condition, its data), */
#define DONOR_NOISE   223u                      /* +4 how many, +0x18 the banks' numbers, +0x1C how many */
#define DONOR_BANK    73u

int conker_TuneBank(int tune);                  /* debug_tools.c: the wave bank with the tune's recording, -1 = none that loads here */
int conker_BankLoads(int bank);                 /* 1 = a level's set can load that one here */

/* The wave bank of every sound a story level's places play (read out of the 61 levels' files and the sound banks, 2026-12-21). */
static const struct { uint16_t sound; uint8_t bank; } PLACE_SOUND[] = {
    { 2944, 3 }, { 3055, 6 },                   /* BeachRunup: burning boats, flares */
    { 3104, 14 },                               /* BrontoCavern: Rock Solid's music through the wall */
    { 3081, 3 }, { 3082, 3 },                   /* DogFish: waterfalls */
    { 3051, 6 }, { 3016, 41 },                  /* FlameTunnel, LiftTunnel: braziers; the lift (only in a cutscene's bank) */
    { 3518, 3 },                                /* HauntedHouse: the fire */
    { 3268, 3 }, { 3269, 3 }, { 3270, 3 },      /* HorrorIntro: waterfalls */
    { 3063, 6 },                                /* Lab: sparks */
    { 3068, 11 }, { 3070, 11 },                 /* TrainingLevel: lanterns, a waterfall */
    { 3382, 3 }, { 3383, 3 },                   /* UBend: fans, blades */
    { 3294, 3 },                                /* WindmillExploded: burning wreckage */
};

/* The level's zones are about to be set up (0x78 bytes each: +0x15 the action over its shape's two bits, +0x17 how it is played, +0x18 the
 * sound). A place whose bank can't load here gets no sound: asked for in vain it only takes voices. */
void map_look_zones(uint32_t rec, uint32_t n)
{
    uint32_t i;
    int k, b, off = 0;
    for (i = 0; i < n && i < 4096u; i++) {
        const uint32_t z = rec + i * 0x78u, how = MEM8(z + 0x17u);
        if (MEM8(z + 0x15u) >> 2 != 31u || (how != 0 && how != 1u && how != 5u))
            continue;
        for (k = 0; k < (int)(sizeof PLACE_SOUND / sizeof PLACE_SOUND[0]) && PLACE_SOUND[k].sound != MEM32(z + 0x18u); k++)
            ;
        if (k == (int)(sizeof PLACE_SOUND / sizeof PLACE_SOUND[0]))
            continue;
        for (b = 0; b < s_nplace && s_place[b] != PLACE_SOUND[k].bank; b++)
            ;
        if (b == s_nplace && (b == PLACE_BANKS || !conker_BankLoads(PLACE_SOUND[k].bank))) {
            MEM32(z + 0x18u) = 0;
            off++;
        } else if (b == s_nplace) {
            s_place[s_nplace++] = PLACE_SOUND[k].bank;
        }
    }
    if (off)
        fprintf(stderr, "[LOOK] sound: %d of the level's places have a sound that can't load in a match: quiet\n", off);
}

/* The game's streamed sounds share 60 voices. In a busy match none is left, and then XACT stops for good the one with the highest number in its
 * sound's record (+0xE, 0x0054B9E9): nearly every tune has 255, first to go (15 bots: noise and music gone after 48 s, 2026-12-21). A custom
 * map's get 0, last to go, as long as it is played. The way to the record: the tune's row (0x2C bytes: its sound bank, its cue) -> the
 * bank's data ("SDBK") -> the cue's sound. A cue without one (an interactive tune) is never stopped that way. */
#define KEPT 4
static struct { uint32_t at; uint8_t was; } s_kept[KEPT];
static int s_nkept;

static void tunes_keep_end(void)
{
    while (s_nkept)
        s_nkept--, MEM8(s_kept[s_nkept].at) = s_kept[s_nkept].was;
}

static void tune_keep(int tune)
{
    const uint32_t row = 0x00658FC8u + 0x2Cu * (uint32_t)tune, m = MEM32(0x00847024u);
    uint32_t a, base, snd;
    if (tune <= 0 || s_nkept >= KEPT || !va_ok(m) || !va_ok(a = MEM32(m)) || !va_ok(a = MEM32(a + 4u * MEM32(row))) || !va_ok(a = MEM32(a + 0x1Cu))
        || !va_ok(a = MEM32(a + 0x18u)) || !va_ok(base = MEM32(a + 4u)) || memcmp((const void *)XBOX_PTR(base), "SDBK", 4))
        return;
    snd = MEM16(base + 0x38u + 20u * MEM32(0x0065C018u + 4u * MEM32(row + 4u)) + 2u);
    if (snd == 0xFFFFu)
        return;
    a = base + 0x38u + 20u * MEM16(base + 0x1Eu) + 20u * snd + 0xEu;
    s_kept[s_nkept].at = a;
    s_kept[s_nkept++].was = MEM8(a);
    MEM8(a) = 0;
}

static struct { uint32_t at, was; } s_arg[2];   /* the script's own arguments, put back after the command */
static int s_narg;
static int s_music_bank, s_noise_bank;

static void arg_set(uint32_t at, uint32_t v)
{
    s_arg[s_narg].at = at;
    s_arg[s_narg++].was = MEM32(at);
    MEM32(at) = v;
}

int map_music_cmd_begin(uint32_t cmd, uint32_t args)
{
    s_narg = 0;
    if ((!cm_wm_on && !s_music && !s_noise) || cmd < 41u || cmd > 46u || !va_ok(args))
        return 0;
    if (cmd == 41u) {
        s_music_bank = s_music ? conker_TuneBank(s_music) : -1;
        s_noise_bank = s_noise > 0 ? conker_TuneBank(s_noise) : -1;
        if (s_music && s_music_bank < 0)
            fprintf(stderr, "[LOOK] music: tune %d can't play here\n", s_music);
        if (s_music_bank >= 0)
            arg_set(args + 8u, MEM32(args + 8u) + 1u);
        if (s_music_bank >= 0 || s_nplace)
            arg_set(args + 0xCu, MEM32(args + 0xCu) + (s_music_bank >= 0) + (uint32_t)s_nplace);
    } else if (cmd == 44u && s_noise && MEM32(args + 8u) == DONOR_NOISE) {
        if (s_noise < 0)
            return 1;
        if (s_noise_bank >= 0)
            arg_set(args + 8u, (uint32_t)s_noise);
    } else if (cmd == 45u && s_noise && MEM32(args + 8u) == DONOR_BANK) {
        if (s_noise < 0)
            return 1;
        if (s_noise_bank >= 0)
            arg_set(args + 8u, (uint32_t)s_noise_bank);
    } else if (cmd == 46u) {
        const uint32_t set = MEM32(SOUND_SET);
        uint32_t t, b, nt, nb, i, j, n;
        int k;
        if (!va_ok(set) || !va_ok(t = MEM32(set)) || !va_ok(b = MEM32(set + 0x18u)) || (nt = MEM32(set + 4u)) > 32u || (nb = MEM32(set + 0x1Cu)) > 64u)
            return 0;
        for (i = 0; i < nt && MEM32(t + 0x14u * i) != 0xFFFFFFFFu; i++)
            ;
        if (s_music_bank >= 0 && i < nt) {
            MEM32(t + 0x14u * i) = (uint32_t)s_music;
            for (j = 1; j < 5u; j++)
                MEM32(t + 0x14u * i + 4u * j) = 0;
            i++;
        }
        MEM32(set + 4u) = nt = i;
        for (n = i = 0; i < nb; i++) {          /* the banks once each, then ours */
            const uint32_t v = MEM32(b + 4u * i);
            for (j = 0; j < n && MEM32(b + 4u * j) != v; j++)
                ;
            if (v != 0xFFFFFFFFu && j == n)
                MEM32(b + 4u * n++) = v;
        }
        for (k = -1; k < s_nplace; k++) {
            const int v = k < 0 ? s_music_bank : s_place[k];
            for (j = 0; v >= 0 && j < n && MEM32(b + 4u * j) != (uint32_t)v; j++)
                ;
            if (v >= 0 && j == n && n < nb)
                MEM32(b + 4u * n++) = (uint32_t)v;
        }
        MEM32(set + 0x1Cu) = n;
        tunes_keep_end();
        for (j = 0; j < nt; j++)                /* the rules map's own noise too, on a map without a line */
            tune_keep((int)MEM32(t + 0x14u * j));
        fprintf(stderr, "[LOOK] sound: music %d (bank %d), noise %d (bank %d), the level's own places %d banks (%d); the match's set has %u tunes, %u banks; "
                "%d kept from being cut off\n", s_music, s_music_bank, s_noise, s_noise_bank, s_nplace, s_nplace ? s_place[0] : -1, MEM32(set + 4u), n, s_nkept);
    }
    return 0;
}

void map_music_cmd_end(void)
{
    while (s_narg)
        s_narg--, MEM32(s_arg[s_narg].at) = s_arg[s_narg].was;
}
