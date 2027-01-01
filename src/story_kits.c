/*
 * Characters of any level on any single-player map (the user, 2026-12-29: "A major goal of the editor as a whole it to be able to use every maps
 * item across every map"). Also what a multiplayer map takes from another level by a "levelbit <thing>@<Level>" line
 * (story_kit_model): this file goes into the released game with the map code (to-do 444). The facts: _work\n1229\prep\cross.md 2.
 *
 * A character's record (what he is, his energy, how he moves) and his path are the program's own data and always there. What another level lacks
 * is his model, its pictures, his movements and what he holds: those stand in his own level's package. The game asks for each by name, first in
 * the packages it has loaded and then as a loose file; so they are cut once out of the player's own package into <save>\assets\kits\<Level>\ and
 * served from there (caff_redirect_extra). Only what a map that is started asks for is cut, in about 0.2 s a level.
 *
 *   the model      aid\bfdmodel\characters\<Name>\default.rbm, <Name> = [0x006A58F0 + 4 x type]
 *   its pictures   those it only names ("<name>.tga"): the game looks for them as texture\shared_background\<name>
 *   his clips      definition [0x00742388 + 4 x type] + 0x50: rows of 12 bytes, the first a name, ended by 999
 *   what he holds  the record's +0x3A, an attachment type: its parts [0x0059BBD0 + 8 x (type - 1)], 0x20 each, the first dword a model, its name
 *                  [0x006A6108 + 4 x model], aid\bfdmodel\attach\<name>\default.rbm
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "caff.h"
#include "caff_cache.h"
#include "host_path.h"
#include "recomp_types.h"
#include "story_kits.h"

extern const char *caff_redirect_dirs(const char **save_dir);                   /* caff_redirect.c */
int caff_redirect_extra(const char *rel, const char *host);
int caff_redirect_kit(const char *rel, const char *host);
void caff_redirect_kits(int on);

#define CAP 1024

static int va(uint32_t p) { return p >= 0x10000u && p < 0x84000000u; }
static const char *word_at(uint32_t at)
{
    const uint32_t p = va(at) ? MEM32(at) : 0;
    return va(p) ? (const char *)XBOX_PTR(p) : NULL;
}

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

/* A kit's list: "berrikit 6 <the package's size and date>", then a line a file: its name in the game without "aid\". The file lies under the same
 * name in the level's kit folder. */
static void kit_file(const char *save, const char *level, const char *rel, char *out, size_t cap)
{
    snprintf(out, cap, "%s\\assets\\kits\\%s\\%s", save, level, rel);
}

static char s_extras_had[0x4B][32], s_own_had[64][72];       /* looked at for this map */
static int s_nown;

static int kit_serve(const char *save, const char *level, const char *list, const unsigned long long id[2])
{
    char path[CAP], line[300];
    uint8_t *b;
    size_t n, at = 0;
    int files = 0, good = 0;
    kit_file(save, level, list, path, sizeof path);
    if (!caff_file_exists(path) || caff_read_file(path, &b, &n))
        return 0;
    while (at < n) {
        size_t e = at;
        unsigned long long had[2];
        while (e < n && b[e] != '\n')
            e++;
        snprintf(line, sizeof line, "%.*s", (int)(e - at < 299 ? e - at : 299), (const char *)b + at);
        at = e + 1;
        if (!good) {
            good = sscanf(line, "berrikit 6 %llx %llx", &had[0], &had[1]) == 2 && had[0] == id[0] && had[1] == id[1];
            if (!good)
                break;
            continue;
        }
        if (!line[0])
            continue;
        kit_file(save, level, line, path, sizeof path);
        if (!caff_file_exists(path)) {
            files = 0;
            break;
        }
        if (!(list[0] == 'm' ? caff_redirect_extra(line, path) : caff_redirect_kit(line, path))) {        /* ("m": an object's model, for matches too) */
            fprintf(stderr, "[STORY] no room for the files of other levels: %s\n", line);
            break;
        }
        files++;
    }
    free(b);
    return files;
}

typedef struct { char *text; size_t n, cap; int files, bad; } List;      /* bad: one couldn't be written (disk full, too long a folder): the list isn't kept */

static int list_has(const List *l, const char *rel)
{
    const size_t k = strlen(rel);
    const char *p = l->text;
    while (p && (p = strchr(p, '\n')) != NULL) {
        p++;
        if (!_strnicmp(p, rel, k) && p[k] == '\n')
            return 1;
    }
    return 0;
}

static void list_add(List *l, const char *s)
{
    const size_t k = strlen(s) + 1;
    if (l->n + k + 1 > l->cap) {
        char *t = (char *)realloc(l->text, l->cap = (l->cap + k) * 2);
        if (!t)
            return;
        l->text = t;
    }
    memcpy(l->text + l->n, s, k - 1);
    l->n += k - 1;
    l->text[l->n++] = '\n';
    l->text[l->n] = 0;
}

/* Resource i of the package written as aid\<rel>; its bytes stay in *keep when asked for. */
static int cut(const CaffPkg *pkg, int i, const char *save, const char *level, const char *rel, List *l, uint8_t **keep, size_t *nkeep)
{
    char path[CAP];
    uint8_t *b;
    size_t n;
    int ok;
    if (list_has(l, rel) || strlen(rel) >= 96 || caff_write_loose(pkg, i, &b, &n))
        return 0;
    kit_file(save, level, rel, path, sizeof path);
    ok = !caff_make_parent_dirs(path) && !caff_write_file(path, b, n);
    if (ok) {
        list_add(l, rel);
        l->files++;
    } else if (!l->bad++)
        fprintf(stderr, "[STORY] can't write %s: is the disk full?\n", path);
    if (ok && keep) {
        *keep = b;
        *nkeep = n;
    } else
        free(b);
    return ok;
}

/* The pictures a model only names: "...<name>.tga" in its bytes. In whatever texture folder the package has one, it is asked for as shared_background. */
static void cut_pictures(const CaffPkg *pkg, const char *save, const char *level, const uint8_t *b, size_t n, List *l)
{
    size_t at;
    for (at = 4; at + 4 <= n; at++) {
        static const char head[] = "aid\\texture\\", tail[] = "\\default.rba";
        char name[80];
        size_t s = at;
        int i;
        if (_strnicmp((const char *)b + at, ".tga", 4) && _strnicmp((const char *)b + at, ".psd", 4) && _strnicmp((const char *)b + at, ".bmp", 4)
            && _strnicmp((const char *)b + at, ".iff", 4))
            continue;
        while (s > 0 && at - s < 78 && b[s - 1] >= 0x20 && b[s - 1] < 0x7F && b[s - 1] != '\\' && b[s - 1] != '/')
            s--;
        if (s == at)
            continue;
        snprintf(name, sizeof name, "%.*s", (int)(at - s), (const char *)b + s);
        for (i = 0; i < caff_dir_count(pkg); i++) {
            CaffDirEntry e;
            size_t k;
            const char *cutp;
            char rel[140], own[80];
            if (caff_dir_entry(pkg, i, &e) || _strnicmp(e.name, head, sizeof head - 1) || (k = strlen(e.name)) < sizeof tail || _stricmp(e.name + k - (sizeof tail - 1), tail))
                continue;
            for (cutp = e.name + k - (sizeof tail - 1); cutp > e.name && cutp[-1] != '\\'; cutp--)
                ;
            k = (size_t)(e.name + k - (sizeof tail - 1) - cutp);
            if (k != strlen(name) || _strnicmp(cutp, name, k) || k >= sizeof own)
                continue;
            memcpy(own, cutp, k);
            own[k] = 0;
            snprintf(rel, sizeof rel, "texture\\shared_background\\%s\\default.rba", own);
            cut(pkg, i, save, level, rel, l, NULL, NULL);
            break;
        }
    }
}

static int cut_model(const CaffPkg *pkg, const char *save, const char *level, const char *rel, List *l)
{
    char full[200];
    uint8_t *b = NULL;
    size_t n = 0;
    int i;
    snprintf(full, sizeof full, "aid\\%s", rel);
    if ((i = caff_find(pkg, full)) < 0 || !cut(pkg, i, save, level, rel, l, &b, &n))
        return 0;
    cut_pictures(pkg, save, level, b, n, l);
    free(b);
    return 1;
}

static CaffPkg *package_open(const char *path, char *why, size_t nwhy)
{
    CaffPkg *pkg = NULL;
    int rc = caff_guest_begin_running();
    if (rc == CAFF_OK) {
        rc = caff_open(path, caff_guest_unpack, &pkg);
        caff_guest_end();
    }
    if (rc) {
        snprintf(why, nwhy, "%s", caff_strerror(rc));
        return NULL;
    }
    return pkg;
}

int story_kit_model(const char *level, const char *rel)
{
    const char *save, *game = caff_redirect_dirs(&save), *p;
    char list[48], path[CAP], id_line[80], why[160] = "";
    unsigned long long id[2];
    uint32_t h = 2166136261u;
    CaffPkg *pkg;
    List l = { NULL, 0, 0, 0, 0 };
    int n;
    if (!game || !save || strpbrk(level, "\\/:.*?") || strstr(rel, "..") || !package_of(game, level, path, sizeof path, id))
        return 0;
    for (p = rel; *p; p++)
        h = (h ^ (uint32_t)(*p >= 'A' && *p <= 'Z' ? *p + 32 : *p)) * 16777619u;
    snprintf(list, sizeof list, "m%08X.kit", h);
    if ((n = kit_serve(save, level, list, id)) > 0)
        return n;
    if (!(pkg = package_open(path, why, sizeof why))) {
        fprintf(stderr, "[STORY] %s of %s can't be brought: %s\n", rel, level, why);
        return 0;
    }
    snprintf(id_line, sizeof id_line, "berrikit 6 %llx %llx", id[0], id[1]);
    list_add(&l, id_line);
    if (cut_model(pkg, save, level, rel, &l)) {
        kit_file(save, level, list, path, sizeof path);
        n = l.text && !l.bad && !caff_make_parent_dirs(path) && !caff_write_file(path, (const uint8_t *)l.text, l.n);
        fprintf(stderr, "[STORY] %s brought from %s: %d files\n", rel, level, l.files);
    } else
        fprintf(stderr, "[STORY] %s has no %s\n", level, rel);
    caff_close(pkg);
    free(l.text);
    return n ? kit_serve(save, level, list, id) : 0;
}

/* Not every level a character is in has all of him: a scene there needed four of his movements, or a night's package has only his record. The level that has
 * the most of him gives the rest (counted over all packages and tables, 2026-12-30). */
static const struct { uint16_t type; const char *level; } MORE_AT[] = {
    { 94, "EndArena" },         /* Alien */
    { 80, "BarnInside" },       /* Bat */
    { 415, "Windmill" }, { 35, "Windmill" }, { 7, "Windmill" }, { 120, "Windmill" }, { 62, "Windmill" },    /* Bee, BeeHiveGun, QueenBee, Grub, Worm */
    { 413, "MachineGunNest" },  /* BeeHiveTurret */
    { 151, "Bank" }, { 114, "Frontend" },                       /* BeriMatrix, Berri */
    { 77, "Canyon" }, { 92, "Canyon" },                         /* Bomb, CombatParachute */
    { 56, "RockSolid" }, { 16, "RockSolid" }, { 144, "RockSolid" },     /* Bouncer, RockMonster, UggaBrat */
    { 32, "PooBoss" },          /* Cheese */
    { 156, "HauntedHouse" }, { 160, "HauntedHouse" }, { 159, "HauntedHouse" },      /* CivilianMale, the zombies */
    { 41, "Windmill" }, { 405, "Windmill" },                    /* Clang, SafetyClang */
    { 15, "CogLand" }, { 70, "CogLand" }, { 76, "CogLand" },    /* the cogs */
    { 135, "Harbour" }, { 88, "Harbour" },                      /* CombatGeneral, CombatSquirrel */
    { 91, "TankFactory" }, { 90, "TankFactory" }, { 141, "Lab" },       /* Rodent, CombatTediz, SurgeonTediz */
    { 404, "BarnOutside" }, { 179, "BarnOutside" },             /* Evil_Doll, RatBrownStitched */
    { 75, "BarnArena" },        /* HaystackRobot */
    { 118, "ThroneRoom" }, { 153, "ThroneRoom" },               /* KingBoss, WeaselScientist */
    { 165, "DinoArena" }, { 22, "DinoArena" },                  /* RaptorChick, Ugga */
    { 139, "Windmill" },        /* Scarecrow */
    { 63, "BrontoThroat" },     /* Tonsil */
    { 17, "UBend" }, { 20, "UBend" }, { 134, "BladeBoardroom" },        /* the King's weasels, WeaselSuit */
    { 166, "HauntedHouseOutside" },     /* WormSkel */
    { 412, "Windmill" }, { 64, "Windmill" },                    /* ArmouredClang (24 of 30 lacking in the safe), CashHeld */
    { 71, "Harbour" }, { 137, "BrontoCavern" }, { 40, "TankFactory" },  /* Mine, CarryBomb, WormTank */
    { 12, "BarnInside" }, { 44, "BarnInside" }, { 45, "BarnInside" }, { 49, "BarnInside" }, { 109, "BarnInside" },      /* Fork, PaintPot, PaintBrush, Slabguy, BeeKing */
    { 112, "HorrorIntro" },     /* Death */
};

static const char *more_at(unsigned type)
{
    size_t i;
    for (i = 0; i < sizeof MORE_AT / sizeof *MORE_AT; i++)
        if (MORE_AT[i].type == type)
            return MORE_AT[i].level;
    return NULL;
}

/* What `pkg` has of him goes into the kit of `level`, but for what `not_of` has too: 1 = his model is among it. */
static int cut_character(const CaffPkg *pkg, const CaffPkg *not_of, const char *save, const char *level, unsigned type, unsigned held, List *l)
{
    const char *name = word_at(0x006A58F0u + 4u * type);
    uint32_t def = MEM32(0x00742388u + 4u * type), rows, k;
    char rel[200], full[220];
    int i, model;
#define WANTED(r) (snprintf(full, sizeof full, "aid\\%s", r), !not_of || caff_find(not_of, full) < 0)
    snprintf(rel, sizeof rel, "bfdmodel\\characters\\%s\\default.rbm", name);
    model = WANTED(rel) && cut_model(pkg, save, level, rel, l);
    if (type > 0x1D4u && type <= 0x204u)                /* (the table's end: these share one, as the game's own look-up) */
        def = MEM32(0x0074255Cu);
    else if (type >= 0x1A1u)
        def = MEM32(0x00742588u);
    rows = va(def) ? MEM32(def + 0x50u) : 0;
    for (k = 0; va(rows) && k < 4000u; k++) {          /* (Conker's own has 2,229 rows; the evil doll, the weasels, the zombies share it: the doll's are the 2,110th on) */
        const uint32_t nm = MEM32(rows + 12u * k), w = MEM32(rows + 12u * k + 4u);
        if (nm == 999u || w == 999u || nm == 0xFFFFFFFFu)
            break;
        if (!va(nm))
            continue;
        snprintf(rel, sizeof rel, "anim\\%s\\default.rba", (const char *)XBOX_PTR(nm));
        if (WANTED(rel) && (i = caff_find(pkg, full)) >= 0)
            cut(pkg, i, save, level, rel, l, NULL, NULL);
    }
    if (held > 0 && held < 0x200u) {
        const uint32_t p = MEM32(0x0059BBD0u + 8u * (held - 1u)), c = MEM32(0x0059BBD4u + 8u * (held - 1u));
        for (k = 0; va(p) && k < c && k < 16u; k++) {
            const uint32_t m = MEM32(p + 0x20u * k);
            const int body = (MEM32(p + 0x20u * k + 8u) & 0x10000u) != 0;       /* the Slab Guy's slab: a character's model, not a held thing's */
            const char *hn = m < (body ? 0x205u : 0x400u) ? word_at((body ? 0x006A58F0u : 0x006A6108u) + 4u * m) : NULL;
            if (!hn)
                continue;
            snprintf(rel, sizeof rel, "bfdmodel\\%s\\%s\\default.rbm", body ? "characters" : "attach", hn);
            if (WANTED(rel))
                cut_model(pkg, save, level, rel, l);
        }
    }
#undef WANTED
    return model;
}

/* own: he belongs to the world itself, only what its package lacks. */
static int kit_make(const char *game, const char *save, const char *level, unsigned type, unsigned held, const char *list, int own)
{
    char path[CAP], id_line[80], why[160] = "the game has no level of that name";
    const char *name = word_at(0x006A58F0u + 4u * type), *more = more_at(type);
    unsigned long long id[2], id2[2];
    CaffPkg *pkg = NULL, *pkg2 = NULL;
    List l = { NULL, 0, 0, 0, 0 };
    int ok = 0, model = 0;
    if (!name)
        return 0;
    if (!package_of(game, level, path, sizeof path, id) || !(pkg = package_open(path, why, sizeof why))) {
        fprintf(stderr, "[STORY] %s of %s can't be brought: %s\n", name, level, why);
        return 0;
    }
    snprintf(id_line, sizeof id_line, "berrikit 6 %llx %llx", id[0], id[1]);
    list_add(&l, id_line);
    if (!own)
        model = cut_character(pkg, NULL, save, level, type, held, &l);
    if (more && _stricmp(more, level) && package_of(game, more, path, sizeof path, id2) && (pkg2 = package_open(path, why, sizeof why)) != NULL)
        model |= cut_character(pkg2, pkg, save, level, type, held, &l);
    kit_file(save, level, list, path, sizeof path);
    ok = l.files && !l.bad && !caff_make_parent_dirs(path) && !caff_write_file(path, (const uint8_t *)l.text, l.n);
    if (l.files || !own)
        fprintf(stderr, "[STORY] %s brought from %s%s%s: %d files%s\n", name, level, pkg2 ? " and " : "", pkg2 ? more : "", l.files, model || own ? "" : ", no model of his own");
    caff_close(pkg);
    if (pkg2)
        caff_close(pkg2);
    free(l.text);
    return ok;
}

/* The movements of the character whose model that is, `rest` = "<Name>\default.rbm", when he has only a few of them. */
static void cut_few_clips(const CaffPkg *pkg, const char *save, const char *level, const char *rest, List *l)
{
    const size_t n = strlen(rest) > 12 ? strlen(rest) - 12 : 0;         /* "<Name>\\default.rbm" */
    unsigned t;
    for (t = 0; n && t < 0x1A1u; t++) {
        const char *name = word_at(0x006A58F0u + 4u * t);
        const uint32_t def = MEM32(0x00742388u + 4u * t), rows = va(def) ? MEM32(def + 0x50u) : 0;
        uint32_t k = 0;
        if (!name || strlen(name) != n || _strnicmp(name, rest, n) || !va(rows))
            continue;
        while (k <= 12u && MEM32(rows + 12u * k) != 999u && MEM32(rows + 12u * k + 4u) != 999u && MEM32(rows + 12u * k) != 0xFFFFFFFFu)
            k++;
        if (k <= 12u)
            cut_character(pkg, NULL, save, level, t, 0, l);
        return;
    }
}

/* What only the program names: what a character throws, bursts into or sprays (the surgeons' syringes, a beetle's wings, the Great Mighty Poo's spit), how
 * Conker moves in a zombie's arms or a raptor's teeth, the sparks and holes of a gun, how a turret is
 * handled (without that file the game halts). Nobody's record lists them, so a level's small effect files come as a whole, once: 0.3 to 6 MB,
 * 30 to 350 files. So do the models of all its characters: some make another one (a grenade that is thrown is a character too, and without its model the game
 * halts), with the movements of those that have only a few. They only lie there: the game loads one when it asks for it. */
static void kit_extras(const char *game, const char *save, const char *level)
{
    static const char *const PART[] = { "bfdmodel\\characters\\", "bfdmodel\\effects\\", "bfdmodel\\attach\\", "particle\\character\\", "particle\\generic\\", "texture\\globaleffects\\", "texture\\development\\decals\\",
                                        "anim\\attach\\", "anim\\characters\\BeeHiveTurret\\", "anim\\characters\\TurretFuture\\", "anim\\characters\\conker\\Class\\Tediz\\Grunt\\Vehicle\\Turret\\", "anim\\characters\\conker\\Zombie\\",
                                        "anim\\characters\\conker\\Single\\", "anim\\characters\\conker\\Class\\MiscActions\\", "actions\\GenericSinglePlayerCharacter", "xmldata\\multiVehicleControl\\",
                                        "xmldata\\mpControl\\vehicles\\", "xmldata\\mpCamera\\vehicles\\", "xmldata\\mpControl\\singleplayer\\EnvironmentSuit\\",
                                        "xmldata\\mpCamera\\singleplayer\\EnvironmentSuit\\", "xmldata\\mpCamera\\singleplayer\\tank\\" };
    static const char list[] = "extras.kit";
    char path[CAP], id_line[80], why[160] = "";
    unsigned long long id[2];
    CaffPkg *pkg;
    List l = { NULL, 0, 0, 0, 0 };
    int i;
    for (i = 0; i < 0x4B && s_extras_had[i][0]; i++)
        if (!_stricmp(s_extras_had[i], level))
            return;
    if (i < 0x4B)
        snprintf(s_extras_had[i], sizeof s_extras_had[i], "%s", level);
    if (!package_of(game, level, path, sizeof path, id) || kit_serve(save, level, list, id) > 0)
        return;
    if (!(pkg = package_open(path, why, sizeof why))) {
        fprintf(stderr, "[STORY] the effects of %s can't be brought: %s\n", level, why);
        return;
    }
    snprintf(id_line, sizeof id_line, "berrikit 6 %llx %llx", id[0], id[1]);
    list_add(&l, id_line);
    for (i = 0; i < caff_dir_count(pkg); i++) {
        CaffDirEntry e;
        size_t k, n;
        if (caff_dir_entry(pkg, i, &e) || _strnicmp(e.name, "aid\\", 4))
            continue;
        for (k = 0; k < sizeof PART / sizeof *PART && _strnicmp(e.name + 4, PART[k], strlen(PART[k])); k++)
            ;
        if (k == sizeof PART / sizeof *PART)
            continue;
        n = strlen(e.name);
        if (n > 4 && !_stricmp(e.name + n - 4, ".rbm")) {
            if (cut_model(pkg, save, level, e.name + 4, &l) && !k)
                cut_few_clips(pkg, save, level, e.name + 4 + strlen(PART[0]), &l);
        } else
            cut(pkg, i, save, level, e.name + 4, &l, NULL, NULL);
    }
    kit_file(save, level, list, path, sizeof path);
    if (l.text && !l.bad && !caff_make_parent_dirs(path))
        caff_write_file(path, (const uint8_t *)l.text, l.n);
    fprintf(stderr, "[STORY] the effects of %s brought: %d files\n", level, l.files);
    caff_close(pkg);
    free(l.text);
    kit_serve(save, level, list, id);
}

int story_kit(const char *level, unsigned type, unsigned held)
{
    const char *save, *game = caff_redirect_dirs(&save);
    char list[48], pkg[CAP];
    unsigned long long id[2];
    int n;
    if (!game || !save || type >= 0x205u || strpbrk(level, "\\/:.*?") || !package_of(game, level, pkg, sizeof pkg, id))
        return 0;
    kit_extras(game, save, level);
    if (more_at(type))
        kit_extras(game, save, more_at(type));
    snprintf(list, sizeof list, "%u_%u.kit", type, held);
    if ((n = kit_serve(save, level, list, id)) > 0)
        return n;
    return kit_make(game, save, level, type, held, list, 0) ? kit_serve(save, level, list, id) : 0;
}

void story_kit_own(const char *level, unsigned type, unsigned held)
{
    const char *save, *game = caff_redirect_dirs(&save);
    char list[48], pkg[CAP], key[72];
    unsigned long long id[2];
    int i;
    if (!game || !save || type >= 0x205u || !more_at(type) || !_stricmp(more_at(type), level) || !package_of(game, level, pkg, sizeof pkg, id))
        return;
    snprintf(key, sizeof key, "%u_%u_%.40s", type, held, level);
    for (i = 0; i < s_nown; i++)
        if (!strcmp(s_own_had[i], key))
            return;                     /* (looked at for this map, there may be nothing) */
    if (s_nown < 64)
        memcpy(s_own_had[s_nown++], key, sizeof key);
    snprintf(list, sizeof list, "%u_%u_own.kit", type, held);
    if (kit_serve(save, level, list, id) > 0 || (kit_make(game, save, level, type, held, list, 1) && kit_serve(save, level, list, id)))
        kit_extras(game, save, more_at(type));
}

/* ── Their sounds ────────────────────────────────────────────────────────────────────────────────────────────────── */

/* A level's record [0x0069D240 + 4 x level] names its sound set at +0x18: 0x4C bytes, +0x18 the numbers of its wave banks, +0x1C how many. The load
 * (0x002AAFD0) hands it to 0x00018560: every bank's count - 1, the set's + 1, and it waits until they are in. So a longer list is all it takes.
 * The Windmill and the bank's entrance have a second record for the night. */
#define SETS_OF 0x0069D240u
extern uint32_t xbox_ContiguousAlloc(uint32_t size, uint32_t alignment);
static const struct { uint8_t bank; const char *name; } CHAPTER_BANK[] = {      /* (of the 76, docs/conker-notes.md 2026-11-10) */
    { 6, "It's War" }, { 9, "Sloprano" }, { 11, "Hungover" }, { 12, "Heist" }, { 13, "Spooky" }, { 14, "Uga Buga" },
};
#define NCHAPTER (sizeof CHAPTER_BANK / sizeof *CHAPTER_BANK)
static unsigned s_want;
static struct { uint32_t at, was; } s_set[2];
static int s_nset;

static uint32_t set_of(uint32_t rec, uint32_t *n)
{
    const uint32_t set = va(rec) ? MEM32(rec + 0x18u) : 0;
    *n = va(set) && va(MEM32(set + 0x18u)) ? MEM32(set + 0x1Cu) : 0;
    if (*n > 40u)
        *n = 0;
    return va(set) ? set : 0;
}

static int set_has(uint32_t set, uint32_t n, unsigned bank)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        if (MEM32(MEM32(set + 0x18u) + 4u * i) == bank)
            return 1;
    return 0;
}

void story_kit_sounds_begin(void)
{
    while (s_nset > 0) {
        s_nset--;
        MEM32(s_set[s_nset].at) = s_set[s_nset].was;
    }
    s_want = 0;
}

void story_kit_sounds_of(int level)
{
    uint32_t n;
    const uint32_t set = level >= 0 && level < 0x4B ? set_of(MEM32(SETS_OF + 4u * (uint32_t)level), &n) : 0;
    unsigned i;
    for (i = 0; set && i < NCHAPTER; i++)
        if (set_has(set, n, CHAPTER_BANK[i].bank))
            s_want |= 1u << i;
}

void story_kit_sounds_weapon(const char *pad)
{
    static const struct { const char *pad; unsigned bank; } OF[] = { { "smg", 6 }, { "bazooka", 6 }, { "shotgun", 13 }, { "crossbow", 13 }, { "paper", 9 } };
    unsigned i, k;
    for (i = 0; i < sizeof OF / sizeof *OF; i++)
        for (k = 0; !_stricmp(OF[i].pad, pad) && k < NCHAPTER; k++)
            if (CHAPTER_BANK[k].bank == OF[i].bank)
                s_want |= 1u << k;
}

void story_kit_sounds_end(int level)
{
    static uint32_t room;
    uint32_t rec[2];
    int r, nr = 0;
    if (!s_want || level < 0 || level >= 0x4B || (!room && !(room = xbox_ContiguousAlloc(4096, 4096))))
        return;
    rec[nr++] = MEM32(SETS_OF + 4u * (uint32_t)level);
    if (level == 6 || level == 0x39)
        rec[nr++] = MEM32(level == 6 ? 0x0069D364u : 0x0069D368u);
    for (r = 0; r < nr; r++) {
        uint32_t n, k, to = room + 0x400u * (uint32_t)r;
        const uint32_t set = set_of(rec[r], &n);
        unsigned i;
        char names[96] = "";
        if (!set || (r && rec[1] == rec[0]))
            continue;
        memcpy((void *)XBOX_PTR(to), (const void *)XBOX_PTR(set), 0x4C);
        for (k = 0; k < n; k++)
            MEM32(to + 0x80u + 4u * k) = MEM32(MEM32(set + 0x18u) + 4u * k);
        for (i = 0; i < NCHAPTER; i++)
            if ((s_want & 1u << i) && !set_has(set, n, CHAPTER_BANK[i].bank)) {
                MEM32(to + 0x80u + 4u * k++) = CHAPTER_BANK[i].bank;
                snprintf(names + strlen(names), sizeof names - strlen(names), "%s%s", names[0] ? ", " : "", CHAPTER_BANK[i].name);
            }
        if (k == n)
            continue;
        MEM32(to + 0x18u) = to + 0x80u;
        MEM32(to + 0x1Cu) = k;
        s_set[s_nset].at = rec[r] + 0x18u;
        s_set[s_nset++].was = set;
        MEM32(rec[r] + 0x18u) = to;
        if (!r)
            fprintf(stderr, "[STORY] the sounds of %s come too\n", names);
    }
}

/* ── What they do ────────────────────────────────────────────────────────────────────────────────────────────────── */

/* A character's doings are small programs of the game's, by number: definition + 0x54, rows of 8 bytes {the program, its number}, ended by a program 0; two more
 * for everybody at 0x0059C994 (1 and 250, "nothing"). One character can give another a number (what burns, bites or bumps him), and the game stops for good when
 * the other hasn't got it (0x002CAA20 ends in an empty loop): the story never puts such two together, a map of one's own does (the Tediz soldiers have no 9). So
 * while a map is on every list goes on after its own rows with all the numbers it hasn't: they do the first thing of his own. */
#define LISTS 160            /* 119 there are, 191 kinds use them */
#define KINDS 256
static struct { uint32_t at, was; } s_does[KINDS];
static int s_ndoes;

static void does_back(void)
{
    while (s_ndoes > 0) {
        s_ndoes--;
        MEM32(s_does[s_ndoes].at) = s_does[s_ndoes].was;
    }
}

static void does_fill(void)
{
    static uint32_t room;
    static uint32_t from[LISTS];
    unsigned t;
    int i, n = 0;
    does_back();
    if (!room && !(room = xbox_ContiguousAlloc(LISTS * 264u * 8u, 4096)))
        return;
    memset(from, 0, sizeof from);
    for (t = 0; t < 0x1A1u; t++) {
        const uint32_t def = MEM32(0x00742388u + 4u * t), list = va(def) ? MEM32(def + 0x54u) : 0;
        uint8_t has[256] = { 0 };
        uint32_t k, r, to, first = 0;
        if (!va(list) || list - room < LISTS * 264u * 8u)
            continue;
        for (i = 0; i < n && from[i] != list; i++)
            ;
        if (i == LISTS || s_ndoes == KINDS)
            break;
        to = room + (uint32_t)i * 264u * 8u;
        if (i == n) {
            for (k = 0; k < 250u && MEM32(list + 8u * k); k++)
                has[MEM8(list + 8u * k + 4u)] = 1;
            if (k == 250u)
                continue;
            from[n++] = list;
            memcpy((void *)XBOX_PTR(to), (const void *)XBOX_PTR(list), k * 8u);
            for (r = 0; r < k; r++)
                if (!first && MEM8(list + 8u * r + 4u) != 1u)
                    first = MEM32(list + 8u * r);
            for (r = 0; r < 256u && k < 263u; r++)
                if (!has[r]) {
                    MEM32(to + 8u * k) = r == 1u || r == 250u || !first ? 0x0059C978u : first;
                    MEM32(to + 8u * k++ + 4u) = r;
                }
            MEM32(to + 8u * k) = MEM32(to + 8u * k + 4u) = 0;
        }
        s_does[s_ndoes].at = def + 0x54u;
        s_does[s_ndoes++].was = list;
        MEM32(def + 0x54u) = to;
    }
}

/* ── One map's files ─────────────────────────────────────────────────────────────────────────────────────────────── */

void story_kits_begin(void)
{
    memset(s_extras_had, 0, sizeof s_extras_had);
    s_nown = 0;
    caff_redirect_kits(1);
    story_kit_sounds_begin();
    does_fill();
}

void story_kits_loading(void) { caff_redirect_kits(2); }

void story_kits_end(void)
{
    caff_redirect_kits(0);
    story_kit_sounds_begin();
    does_back();
}

void story_path_point(uint32_t rec, const float p[3], uint32_t k, uint32_t n, float out[3])
{
    const unsigned type = MEM16(rec + 0x10u), does = MEM8(rec + 0x1Bu);
    out[0] = p[0];
    out[1] = p[1];
    out[2] = p[2];
    if (k && n > 1u && ((type == 412u && does == 24u) || (type == 404u && does == 48u))) {
        const float a = 6.2831853f * (float)(k - 1u) / (float)(n > 2u ? n - 1u : 1u);
        out[0] += sinf(a) * 100.0f;
        out[2] += cosf(a) * 100.0f;
    }
}
