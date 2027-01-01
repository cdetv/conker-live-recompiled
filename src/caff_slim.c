/*
 * A level package with some of its resources left out (to-do 444, the first custom map).
 *
 * A custom multiplayer map plays a story level's world under a multiplayer map's rules, so its match loads two
 * level packages, and the game reads a package's .gpu section whole into its fixed 32 MB physical heap: the two
 * don't fit as they are on the disc. This writes a smaller copy in the same CAFF28 format: the directory entries
 * not dropped, and every file they reach through relocations. Made on the player's PC from their own game files
 * by the asset cache (src/caff_cache.c, recipe kind "slim"), never shipped (SPEC 3.3).
 *
 * Plain memory in and out, only the reader's own functions (src/caff.h). Test: tests/caff ("slim").
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "caff.h"
#include "caff_slim.h"

#define DIR_COUNT 0x20u                 /* part 1, a zpackage's directory: how many entries, */
#define DIR_FIRST 0x24u                 /* then {u32 name offset, u32 pointer} each, both relocated */

static uint32_t get32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static void put32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }

/* ── A growing buffer ──────────────────────────────────────────────────── */

typedef struct { uint8_t *b; size_t len, cap; int bad; } Buf;

static void buf_add(Buf *b, const void *p, size_t n)
{
    if (b->bad || !n)
        return;
    if (b->len + n > b->cap) {
        size_t c = b->cap ? b->cap : 65536;
        uint8_t *nb;
        while (c < b->len + n)
            c *= 2;
        if (!(nb = realloc(b->b, c))) {
            b->bad = 1;
            return;
        }
        b->b = nb;
        b->cap = c;
    }
    if (p)
        memcpy(b->b + b->len, p, n);
    else
        memset(b->b + b->len, 0, n);
    b->len += n;
}

static void buf_u32(Buf *b, uint32_t v)
{
    buf_add(b, &v, 4);
}

static void buf_pad(Buf *b, size_t al)
{
    const size_t at = (b->len + al - 1) & ~(al - 1);
    if (at > b->len)
        buf_add(b, NULL, at - b->len);
}

/* ── Which entries stay ────────────────────────────────────────────────── */

static int starts(const char *s, const char *prefix)
{
    for (; *prefix; s++, prefix++) {
        const int a = *s >= 'A' && *s <= 'Z' ? *s + 32 : *s, b = *prefix >= 'A' && *prefix <= 'Z' ? *prefix + 32 : *prefix;
        if (a != b)
            return 0;
    }
    return 1;
}

static int dropped(const char *name, const char *const *drop)
{
    for (; *drop; drop++)
        if (starts(name, *drop + (**drop == '+')))
            return **drop != '+';
    return 0;
}

typedef struct { uint32_t src, dst, off; } Rel;

static int cmp_rel(const void *a, const void *b)
{
    const Rel *x = a, *y = b;
    if (x->src != y->src) return x->src < y->src ? -1 : 1;
    if (x->dst != y->dst) return x->dst < y->dst ? -1 : 1;
    return x->off < y->off ? -1 : x->off > y->off;
}

int caff_write_slim(const CaffPkg *k, const char *const *drop, uint8_t **out, size_t *n_out)
{
    CaffInfo info;
    CaffPart p, dir;
    const uint8_t *raw;
    size_t raw_n;
    uint8_t hdr[CAFF_HEADER_SIZE];
    uint32_t np, nf, n_old, i, j, nkept = 0, nsrc = 0, nrels = 0, nparts = 0, nfiles = 0, toc, nrec = 0;
    uint32_t *slot = NULL, *todo = NULL, ntodo = 0;             /* slot: an entry's new place + 1, 0 = dropped */
    uint32_t *pnew = NULL, *fnew = NULL, *newoff = NULL;        /* part / file: its new number, 0 = left out */
    uint32_t *f_first = NULL, *f_parts = NULL, *r_first = NULL; /* a file's parts; a part's relocations in r */
    uint8_t *seen = NULL, *dirb = NULL;
    Rel *r = NULL, *keep_r = NULL;
    Buf sec[CAFF_MAX_SECTIONS], names, offs;
    int rc = CAFF_E_TOC, s;

    *out = NULL;
    *n_out = 0;
    memset(sec, 0, sizeof sec);
    memset(&names, 0, sizeof names);
    memset(&offs, 0, sizeof offs);
    caff_info(k, &info);
    raw = caff_bytes(k, &raw_n);
    np = info.parts;
    nf = info.files;
    if (!np || strcmp(info.tag, "package") || get32(raw + 0x20) || get32(raw + 0x24)
        || get32(raw + 0x38) != CAFF_HEADER_SIZE || caff_part(k, 1, &dir) || dir.section != 1)
        return CAFF_E_TOC;              /* not a zpackage, or its two other tables hold something */
    n_old = (uint32_t)caff_dir_count(k);
    if (dir.size < DIR_FIRST + 8u * n_old)
        return CAFF_E_TOC;

    rc = CAFF_E_NOMEM;
    slot = calloc((size_t)n_old + 1, sizeof *slot);
    pnew = calloc((size_t)np + 1, sizeof *pnew);
    fnew = calloc((size_t)nf + 2, sizeof *fnew);
    newoff = calloc((size_t)np + 1, sizeof *newoff);
    f_first = calloc((size_t)nf + 2, sizeof *f_first);
    f_parts = calloc((size_t)np + 1, sizeof *f_parts);
    r_first = calloc((size_t)np + 2, sizeof *r_first);
    seen = calloc((size_t)np + 1, 1);
    r = malloc(((size_t)info.reloc_offsets + 1) * sizeof *r);
    dirb = malloc(dir.size ? dir.size : 1);
    /* parts waiting: each relocation and each file's parts push at most once per part seen */
    todo = malloc(((size_t)info.reloc_offsets + 2u * (size_t)np + 2u * (size_t)n_old + 8u) * sizeof *todo);
    if (!slot || !pnew || !fnew || !newoff || !f_first || !f_parts || !r_first || !seen || !r || !dirb || !todo)
        goto done;

    rc = CAFF_E_TOC;
    for (i = 1; i <= np; i++) {         /* the files' parts, in order */
        if (caff_part(k, i, &p) || p.file < 1 || p.file > nf || p.section < 1 || (int)p.section > info.sections)
            goto done;
        f_first[p.file + 1]++;
    }
    for (i = 1; i <= nf + 1; i++)
        f_first[i] += f_first[i - 1];
    for (i = 1; i <= np; i++) {
        caff_part(k, i, &p);
        f_parts[f_first[p.file] + fnew[p.file]++] = i;
    }
    memset(fnew, 0, ((size_t)nf + 2) * sizeof *fnew);
    for (i = 0; i < info.relocs; i++) { /* every relocated dword, by source part */
        uint32_t src, dst, cnt;
        const uint8_t *o;

        if (caff_reloc(k, i, &src, &dst, &cnt, &o) || src < 1 || src > np || dst < 1 || dst > np
            || cnt > info.reloc_offsets - nsrc)
            goto done;
        for (j = 0; j < cnt; j++) {
            r[nsrc].src = src;
            r[nsrc].dst = dst;
            r[nsrc++].off = get32(o + 4u * j);
        }
    }
    qsort(r, nsrc, sizeof *r, cmp_rel);
    for (i = 0; i < nsrc; i++)
        r_first[r[i].src + 1]++;
    for (i = 1; i <= np + 1; i++)
        r_first[i] += r_first[i - 1];

    /* The entries that stay, and every part they reach: whole files, and what their parts point at. The dropped
     * entries' own slots in the directory are not followed. */
    for (i = 0; i < n_old; i++) {
        CaffDirEntry e;
        uint32_t name_part;

        if (caff_dir_entry(k, (int)i, &e))
            goto done;
        if (dropped(e.name, drop))
            continue;
        slot[i] = ++nkept;
        name_part = caff_reloc_target(k, 1, DIR_FIRST + 8u * i);
        if (name_part)
            todo[ntodo++] = name_part;
        if (e.part)
            todo[ntodo++] = e.part;
    }
    todo[ntodo++] = 1;
    while (ntodo) {
        const uint32_t at = todo[--ntodo];

        if (at < 1 || at > np || seen[at])
            continue;
        seen[at] = 1;
        caff_part(k, at, &p);
        if (!fnew[p.file]) {
            fnew[p.file] = 1;
            for (j = f_first[p.file]; j < f_first[p.file + 1]; j++)
                if (!seen[f_parts[j]])
                    todo[ntodo++] = f_parts[j];
        }
        for (j = r_first[at]; j < r_first[at + 1]; j++) {
            if (at == 1 && r[j].off >= DIR_FIRST && r[j].off < DIR_FIRST + 8u * n_old
                && !slot[(r[j].off - DIR_FIRST) / 8u])
                continue;
            if (!seen[r[j].dst])
                todo[ntodo++] = r[j].dst;
        }
    }
    for (i = 1; i <= nf; i++)
        if (fnew[i])
            fnew[i] = ++nfiles;
    for (i = 1; i <= np; i++) {
        caff_part(k, i, &p);
        if (fnew[p.file])
            pnew[i] = ++nparts;
    }

    /* The directory: the kept entries packed at the front, the part its old size (the names may sit in its tail). */
    memcpy(dirb, dir.bytes, dir.size);
    for (i = 0; i < n_old; i++)
        if (slot[i])
            memcpy(dirb + DIR_FIRST + 8u * (slot[i] - 1u), dir.bytes + DIR_FIRST + 8u * i, 8);
    memset(dirb + DIR_FIRST + 8u * nkept, 0, 8u * (size_t)(n_old - nkept));
    put32(dirb + DIR_COUNT, nkept);

    /* The sections: the kept parts at their alignment, in their old order. */
    for (i = 1; i <= np; i++) {
        size_t al;
        Buf *b;

        if (!pnew[i])
            continue;
        caff_part(k, i, &p);
        al = (size_t)1 << p.align_log2;
        if (p.align_log2 > 20 || p.offset % al)
            goto done;
        b = &sec[p.section - 1];
        buf_pad(b, al);
        newoff[i] = (uint32_t)b->len;
        buf_add(b, i == 1 ? dirb : p.bytes, p.size);
    }

    /* The table of contents at the end of .data: names, parts, relocations, their offsets. */
    buf_pad(&sec[0], 4);
    toc = (uint32_t)sec[0].len;
    if (info.has_names) {
        for (i = 1; i <= nf; i++)
            if (fnew[i]) {
                const char *nm = caff_file_name(k, i);
                buf_u32(&offs, (uint32_t)names.len);
                buf_add(&names, nm ? nm : "", strlen(nm ? nm : "") + 1);
            }
        buf_pad(&names, 4);
        buf_u32(&sec[0], (uint32_t)names.len);
        buf_add(&sec[0], offs.b, offs.len);
        buf_add(&sec[0], names.b, names.len);
        offs.len = 0;
    } else {
        buf_u32(&sec[0], 0);
    }
    for (i = 1; i <= np; i++) {
        uint8_t ent[14];

        if (!pnew[i])
            continue;
        caff_part(k, i, &p);
        put32(ent, fnew[p.file]);
        put32(ent + 4, newoff[i]);
        put32(ent + 8, p.size);
        ent[12] = p.section;
        ent[13] = p.align_log2;
        buf_add(&sec[0], ent, 14);
    }
    if (!(keep_r = malloc(((size_t)nsrc + 1) * sizeof *keep_r))) {
        rc = CAFF_E_NOMEM;
        goto done;
    }
    for (i = 0; i < nsrc; i++) {
        uint32_t off = r[i].off;

        if (!pnew[r[i].src] || !pnew[r[i].dst])
            continue;
        if (r[i].src == 1 && off >= DIR_FIRST && off < DIR_FIRST + 8u * n_old) {
            const uint32_t e = (off - DIR_FIRST) / 8u;
            if (!slot[e])
                continue;
            off = DIR_FIRST + 8u * (slot[e] - 1u) + (off - DIR_FIRST) % 8u;
        }
        keep_r[nrels].src = pnew[r[i].src];
        keep_r[nrels].dst = pnew[r[i].dst];
        keep_r[nrels++].off = off;
    }
    qsort(keep_r, nrels, sizeof *keep_r, cmp_rel);
    for (i = 0; i < nrels; i = j) {
        for (j = i; j < nrels && keep_r[j].src == keep_r[i].src && keep_r[j].dst == keep_r[i].dst; j++)
            ;
        buf_u32(&sec[0], keep_r[i].src);
        buf_u32(&sec[0], keep_r[i].dst);
        buf_u32(&sec[0], j - i);
        nrec++;
    }
    for (i = 0; i < nrels; i++)
        buf_u32(&sec[0], keep_r[i].off);
    buf_pad(&sec[0], 4);

    rc = CAFF_E_NOMEM;
    if (names.bad || offs.bad)
        goto done;
    memcpy(hdr, raw, CAFF_HEADER_SIZE);
    put32(hdr + 0x18, nfiles);
    put32(hdr + 0x1C, nparts);
    put32(hdr + 0x28, nrec);
    put32(hdr + 0x2C, nrels);
    put32(hdr + 0x34, toc);
    hdr[0x3E] = 0;
    *n_out = CAFF_HEADER_SIZE;
    for (s = 0; s < info.sections; s++) {
        if (sec[s].bad)
            goto done;
        put32(hdr + 0x40 + 0x28 * s + 0x10, (uint32_t)sec[s].len);
        put32(hdr + 0x40 + 0x28 * s + 0x24, (uint32_t)sec[s].len);
        *n_out += sec[s].len;
    }
    put32(hdr + 0x14, caff_checksum(hdr));
    if (!(*out = malloc(*n_out)))
        goto done;
    memcpy(*out, hdr, CAFF_HEADER_SIZE);
    {
        size_t at = CAFF_HEADER_SIZE;
        for (s = 0; s < info.sections; s++) {
            if (sec[s].len)
                memcpy(*out + at, sec[s].b, sec[s].len);
            at += sec[s].len;
        }
    }
    rc = CAFF_OK;
done:
    if (rc)
        *n_out = 0;
    for (s = 0; s < CAFF_MAX_SECTIONS; s++)
        free(sec[s].b);
    free(names.b);
    free(offs.b);
    free(slot);
    free(todo);
    free(pnew);
    free(fnew);
    free(newoff);
    free(f_first);
    free(f_parts);
    free(r_first);
    free(seen);
    free(dirb);
    free(r);
    free(keep_r);
    return rc;
}

/* ── What a custom map's packages leave out ──────────────────────────────
 * Changing a list, or CAFF_SLIM_RULES (caff_slim.h), makes every player's copy again (caff_cache.c's "slim" stamp). */

/* A story level as a world: without its story characters, their animations, scripts, cutscenes and speech (2026-12-08).
 * On top of these the cache leaves out every name that a package loaded beside it has too
 * (caff_slim_beside, caff_slim_shared; what our files point at stays). The game's asset table (0x0084D458) takes a second file of a name
 * as a duplicate once, but General stays loaded from match to match: at the second load it found its own retired
 * records by these names and linked them in twice (rings in its chains: the pause's Restart froze the game or crashed
 * it). No original map shares a name with it.
 * Fortress Deux's time, TimeZone\\WWII, and its classes stay just as long. Of the classes only the Tediz' Demolisher shares
 * names with a story level (all 46 looked through, 2026-12-21): BeachRunup, Canyon and LiftTunnel have its pieces for a
 * cutscene. Restarted there, the results screen crashed: its panel's animation was looked up in the broken table.
 * One model among the things characters hold is a story object of BarnInside, the axe in the paint: it stays, or a map with it
 * halts the game at its start. */
const char *const caff_slim_beside[CAFF_SLIM_BESIDE] = {
    "General\\Multiplayer", "Level\\MPFortress", "TimeZone\\WWII", "Characters\\Multi\\CombatTedizMultiWWIIDemolisher"
};
static const char *const s_story[] = {
    "+aid\\bfdmodel\\attach\\effects_models_paintbrush_axe\\",
    "+aid\\bfdmodel\\characters\\BankEntranceBridge\\",    /* a bridge ("levelpart") */
    "aid\\bfdmodel\\characters\\", "aid\\texture\\shared_character\\", "aid\\bfdmodel\\attach\\",
    "aid\\particle\\character\\", "aid\\anim\\", "aid\\task\\", "aid\\res\\", "aid\\cutscene",
    "aid\\mpegspeech\\", NULL
};
/* Fortress Deux as the rules: without its own world and its sky, 0.6 MB (the task script, flags, icons and the rest stay). */
static const char *const s_fortress[] = { "aid\\level\\MPFortress\\default.rbm", "aid\\texture\\backdrop\\", NULL };

/* Another multiplayer map as a world: without its script, its bots' ground and its bots' graph (ours are made). Its characters stay:
 * among them are parts of the level (Beach Dead's barricade, bridge and gate). */
static const char *const s_mp[] = { "aid\\task\\", "aid\\surface\\", "aid\\network\\", NULL };

const char *const *caff_slim_list(const char *package)
{
    if (starts(package, "Level\\MPFortress") && strlen(package) == strlen("Level\\MPFortress"))
        return s_fortress;
    return !starts(package, "Level\\") ? NULL : !starts(package, "Level\\MP") ? s_story : starts(package, "Level\\MP_") ? NULL : s_mp;
}

/* Spamono and The Ditch as the rules (One Flag, Tower Hold): the script, the flags' models and the icons stay. */
static const char *const s_noztromo[] = { "aid\\level\\MPNoztromo\\default.rbm", "aid\\bfdmodel\\objects\\embedded\\", NULL };
static const char *const s_duel[] = { "aid\\level\\MPDuel\\default.rbm", "aid\\texture\\backdrop\\MPDuel\\",
                                      "aid\\texture\\development\\characterLightmap\\MPDuel_projlightmap\\", NULL };

/* Castle Von Tedistein and Three Towers as the rules (Front Line, Three Towers). */
static const char *const s_cable[] = { "aid\\level\\MPCable\\default.rbm", "aid\\texture\\backdrop\\MPCable\\",
    "aid\\texture\\development\\characterLightmap\\Cabletopshadow\\", "aid\\bfdmodel\\objects\\embedded\\", NULL };
static const char *const s_artifact[] = { "aid\\level\\MPArtifact\\default.rbm", "aid\\texture\\backdrop\\MPArtifact\\",
    "aid\\texture\\development\\environment\\environmentBox\\cloud1\\", "aid\\texture\\development\\pointSprites\\", NULL };

/* The four other rule sets: the word in the world's file name, the package. */
const char *const caff_slim_as[4][2] = { { "oneflag", "Level\\MPNoztromo" }, { "tower", "Level\\MPDuel" }, { "pads", "Level\\MPCable" }, { "threetowers", "Level\\MPArtifact" } };

/* A multiplayer map as the world of a single-player one (story_map.c). In the story General\\Singleplayer stays loaded, and four of the eight share names with it
 * (counted 2026-12-29): the same trap as above, a crash (0x003CC200) at the second death or change of level. */
static const char *const s_mp_story[] = { "aid\\texture\\globaleffects\\environment\\rain\\", "aid\\particle\\character\\genericsparkparticle\\", NULL };

const char *const *caff_slim_drops(const char *package, const char *resource, int *world)
{
    const char *const *l = caff_slim_list(package);
    const int rules = strstr(resource, "\\rules_") != NULL;
    if (strstr(resource, "\\story_"))
        l = s_mp_story;
    else if (rules)
        l = starts(package, "Level\\MPNoztromo") ? s_noztromo : starts(package, "Level\\MPDuel") ? s_duel : starts(package, "Level\\MPCable") ? s_cable : starts(package, "Level\\MPArtifact") ? s_artifact : NULL;
    if (world)
        *world = !rules && l != s_mp_story && caff_slim_is_story(package);
    return l;
}

const char *caff_slim_other(const char *resource)
{
    const char *s = strstr(resource, "\\slim\\");
    int i;
    for (i = 0; s && i < 4; i++)
        if (!strncmp(s + 6, caff_slim_as[i][0], strlen(caff_slim_as[i][0])) && s[6 + strlen(caff_slim_as[i][0])] == '_')
            return caff_slim_as[i][1];
    return NULL;
}

/* A world: also without the names of what is loaded beside it. */
int caff_slim_is_story(const char *package) { const char *const *l = caff_slim_list(package); return l == s_story || l == s_mp; }

/* The names of each package in `others` that `pkg` has too, after the base list's: a NULL-ended list (malloc'd, the
 * names point into the packages), NULL = out of memory. */
const char **caff_slim_shared(const CaffPkg *pkg, const char *const *base, const CaffPkg *const *others, int n)
{
    const int cnt = caff_dir_count(pkg);
    const char **r;
    int i, k, m = 0;
    while (base[m])
        m++;
    if (!(r = (const char **)malloc(((size_t)m + (size_t)(cnt > 0 ? cnt : 0) + 1) * sizeof *r)))
        return NULL;
    memcpy(r, base, (size_t)m * sizeof *r);
    for (i = 0; i < cnt; i++) {
        CaffDirEntry e;
        if (caff_dir_entry(pkg, i, &e) || dropped(e.name, base))
            continue;
        for (k = 0; k < n; k++)
            if (others[k] && caff_find(others[k], e.name) >= 0) {
                r[m++] = e.name;
                break;
            }
    }
    r[m] = NULL;
    return r;
}
