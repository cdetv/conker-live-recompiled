/* Saved Configure Game presets: the file (to-do 512; mp_presets.h; the rows: online_menus.c "Presets").
 *
 * <save dir>\presets.ini, for the whole PC (the user 2026-12-25: "The whole PC"), plain text to copy to a friend:
 *     [Friday night]
 *     mode=gg
 *     time=20
 * Named keys, never raw bytes, so another version reads it too: a key it does not know is kept as it is, one that is
 * missing or out of range leaves that setting alone when the preset is loaded.
 *
 * "A damaged file must do no harm": a line that makes no sense is skipped, a section without a good name or without one
 * good key is not shown, nothing is ever written before something was read whole, and the first write after a file with
 * anything odd in it keeps the old one as presets.ini.bad. A file that is there but can't be read is never written over.
 * Each write is a new file, renamed over the old. */
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#ifndef _WIN32
#include <unistd.h>
#endif

#include "game_modes.h"
#include "mp_presets.h"
#include "settings.h"

#define KEYS_MAX 48                     /* of one preset, the unknown ones with them */
#define KEY_LEN  32
#define VAL_LEN  64

typedef struct { char key[KEY_LEN], val[VAL_LEN]; } Pair;
typedef struct { char name[MP_PRESET_NAME]; int n; Pair kv[KEYS_MAX]; } Preset;

enum { K_BOOL, K_NUM, K_MODE, K_ORDER, K_SET, K_MUT };
static const struct { const char *key; int kind, lo, hi; } k_keys[MPP_COUNT] = {        /* in MPP_*'s order */
    { "mode", K_MODE, 0, 0 },
    { "kill_limit", K_NUM, 0, 50 },
    { "team_kill_limit", K_NUM, 0, 100 },
    { "weapon_order", K_ORDER, 0, 0 },
    { "abilities", K_BOOL, 0, 1 },
    { "juggernaut_points", K_NUM, 0, 50 },
    { "infection_start", K_NUM, 0, 3 }, /* 0 one player, 1 a quarter, 2 a third, 3 half */
    { "infection_instant", K_BOOL, 0, 1 },
    { "friendly_fire", K_BOOL, 0, 1 },
    { "weapon_set", K_SET, 0, 0 },
    { "mutators", K_MUT, 0, 0 },
    { "lives", K_NUM, 0, 12 },          /* 0 = no limit; the row's own range */
    { "time", K_NUM, 5, 60 },           /* minutes; the row's own range */
    { "flag_rest", K_BOOL, 0, 1 },
    { "swap_after_victory", K_BOOL, 0, 1 },
    { "upgrades", K_BOOL, 0, 1 },
    { "no_vehicles", K_BOOL, 0, 1 },
    { "weapons_terminals", K_BOOL, 0, 1 },
    { "radar", K_BOOL, 0, 1 },
    { "class_limit", K_BOOL, 0, 1 },
    { "no_long_rangers", K_BOOL, 0, 1 },
    { "no_demolishers", K_BOOL, 0, 1 },
    { "no_thermophiles", K_BOOL, 0, 1 },
    { "no_grunts", K_BOOL, 0, 1 },
    { "no_sky_jockeys", K_BOOL, 0, 1 },
    { "no_sneekers", K_BOOL, 0, 1 },
    { "auto_balance", K_BOOL, 0, 1 },
    { "allow_aim_assist", K_BOOL, 0, 1 },
    { "allow_mp_unlocks", K_BOOL, 0, 1 },
};

static SRWLOCK s_lock = SRWLOCK_INIT;   /* a leaf: nothing is called out of this file while it is held */
static Preset s_p[MP_PRESETS_MAX];
static int s_n, s_read, s_odd, s_shut;  /* read once; something odd was in it; there but not readable */

/* ---- files (as mp_profiles.c) ---- */

static void path_of(char *out, size_t n, const char *tail)
{
#ifdef _WIN32
    snprintf(out, n, "%s\\presets.ini%s", settings_save_dir(), tail);
#else
    snprintf(out, n, "%s/presets.ini%s", settings_save_dir(), tail);
#endif
}

#ifdef _WIN32
static FILE *open_file(const char *path, const char *mode)
{
    WCHAR w[600], m[8];
    int i;
    for (i = 0; mode[i] && i < 7; i++)
        m[i] = (WCHAR)mode[i];
    m[i] = 0;
    return MultiByteToWideChar(CP_UTF8, 0, path, -1, w, 600) > 0 ? _wfopen(w, m) : NULL;
}

static int replace_file(const char *from, const char *to)
{
    WCHAR a[600], b[600];
    return MultiByteToWideChar(CP_UTF8, 0, from, -1, a, 600) > 0 && MultiByteToWideChar(CP_UTF8, 0, to, -1, b, 600) > 0
        && MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

static void remove_file(const char *path)
{
    WCHAR w[600];
    if (MultiByteToWideChar(CP_UTF8, 0, path, -1, w, 600) > 0)
        DeleteFileW(w);
}
#else
static FILE *open_file(const char *path, const char *mode) { return fopen(path, mode); }
static int replace_file(const char *from, const char *to) { return rename(from, to) == 0; }
static void remove_file(const char *path) { unlink(path); }
#endif

/* ---- names and values ---- */

int mp_presets_clean(const char *in, char *out, size_t n)
{
    static const char ok[] = " _.'&()!?,:+-";   /* the Server Name keyboard's letters without # (a font code of the
                                                   game's); no brackets of the file's own */
    size_t k = 0;
    int alnum = 0;
    if (!n)
        return 0;
    for (; in && *in && k + 1 < n && k + 1 < MP_PRESET_NAME; in++) {
        const char c = *in;
        const int an = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
        if ((!an && !strchr(ok, c)) || (c == ' ' && (!k || out[k - 1] == ' ')))
            continue;
        out[k++] = c;
        alnum |= an;
    }
    while (k && out[k - 1] == ' ')
        k--;
    out[k] = 0;
    return alnum;
}

static int number(const char *s, int lo, int hi)
{
    int v = 0, d = 0;
    for (; s[d] >= '0' && s[d] <= '9'; d++)
        if ((v = v * 10 + (s[d] - '0')) > 9999)
            return -1;
    return d && !s[d] && v >= lo && v <= hi ? v : -1;
}

/* The value of key k from its text, -1 = no good. */
static int parse(int k, const char *s)
{
    switch (k_keys[k].kind) {
    case K_MODE:  return gm_mode_parse(s);
    case K_ORDER: return !_stricmp(s, "normal") ? 0 : !_stricmp(s, "reverse") ? 1 : -1;
    case K_SET:   return gm_set_parse(s);
    case K_MUT:   return gm_mut_parse(s);
    default:      return number(s, k_keys[k].lo, k_keys[k].hi);
    }
}

static void text(int k, int v, char *out, size_t n)
{
    size_t i;
    switch (k_keys[k].kind) {
    case K_MODE:  snprintf(out, n, "%s", gm_mode_word(v)); break;
    case K_ORDER: snprintf(out, n, "%s", v ? "reverse" : "normal"); break;
    case K_SET:
        snprintf(out, n, "%s", gm_set_name(v));
        for (i = 0; out[i]; i++)
            if (out[i] >= 'A' && out[i] <= 'Z')
                out[i] = (char)(out[i] + ('a' - 'A'));
        break;
    case K_MUT:   gm_mut_text(v, out, n); break;
    default:      snprintf(out, n, "%d", v); break;
    }
}

static int known(const char *key)
{
    int k;
    for (k = 0; k < MPP_COUNT; k++)
        if (!strcmp(key, k_keys[k].key))
            return k;
    return -1;
}

static const char *value_of(const Preset *p, const char *key)
{
    int i;
    for (i = 0; i < p->n; i++)
        if (!strcmp(p->kv[i].key, key))
            return p->kv[i].val;
    return NULL;
}

/* ---- the file read (the lock held) ---- */

static int find(const char *name)
{
    int i;
    for (i = 0; i < s_n; i++)
        if (!_stricmp(s_p[i].name, name))
            return i;
    return -1;
}

static int any_good(const Preset *p)
{
    int i, k;
    for (i = 0; i < p->n; i++)
        if ((k = known(p->kv[i].key)) >= 0 && parse(k, p->kv[i].val) >= 0)
            return 1;
    return 0;
}

static void take(Preset *p)             /* a section is over: kept if it is a preset */
{
    if (!p->name[0])
        return;
    if (s_n < MP_PRESETS_MAX && find(p->name) < 0 && any_good(p))
        s_p[s_n++] = *p;
    else
        s_odd = 1;
    memset(p, 0, sizeof *p);
}

static void read_file(void)
{
    static Preset cur;
    char path[760], line[256], nm[MP_PRESET_NAME], *e, *v;
    FILE *f;
    int skip = 0, lines = 0;
    if (s_read)
        return;
    s_read = 1;
    path_of(path, sizeof path, "");
    errno = 0;
    f = open_file(path, "rb");
    if (!f) {
        s_shut = errno != ENOENT && errno != 0;
        if (s_shut)
            fprintf(stderr, "[PRESET] presets.ini is there but can't be read: no presets now, and it is left alone\n");
        return;
    }
    memset(&cur, 0, sizeof cur);
    while (lines++ < 4000 && fgets(line, sizeof line, f)) {
        const size_t len = strlen(line);
        if (!len || (line[len - 1] != '\n' && !feof(f))) {      /* a zero byte, or longer than any line of ours */
            int c;
            s_odd = 1;
            while (len && (c = fgetc(f)) != EOF && c != '\n')
                ;
            continue;
        }
        for (e = line + len; e > line && (unsigned char)e[-1] <= ' '; e--)
            e[-1] = 0;
        if (!line[0] || line[0] == '#' || line[0] == ';')
            continue;
        if (line[0] == '[') {
            take(&cur);
            v = strchr(line, ']');
            skip = !v || v[1];
            if (!skip) {
                *v = 0;
                skip = !mp_presets_clean(line + 1, nm, sizeof nm) || strcmp(nm, line + 1) != 0;
            }
            if (skip)
                s_odd = 1;
            else
                snprintf(cur.name, sizeof cur.name, "%s", nm);
            continue;
        }
        v = strchr(line, '=');
        if (skip || !cur.name[0] || !v || v == line || v - line >= KEY_LEN || strlen(v + 1) >= VAL_LEN
            || cur.n >= KEYS_MAX) {
            s_odd = 1;
            continue;
        }
        *v = 0;
        if (value_of(&cur, line) || (known(line) >= 0 && parse(known(line), v + 1) < 0)) {
            s_odd = 1;                  /* twice, or out of range: left out (that setting stays as it is) */
            continue;
        }
        snprintf(cur.kv[cur.n].key, KEY_LEN, "%s", line);
        snprintf(cur.kv[cur.n++].val, VAL_LEN, "%s", v + 1);
    }
    s_odd |= !feof(f);
    take(&cur);
    fclose(f);
    fprintf(stderr, "[PRESET] presets.ini: %d preset%s%s\n", s_n, s_n == 1 ? "" : "s",
            s_odd ? ", parts of it made no sense and were left out" : "");
}

static int write_file(void)
{
    char path[760], tmp[780], bad[780];
    FILE *f;
    int i, k, err;
    if (s_shut)
        return 0;
    path_of(path, sizeof path, "");
    path_of(tmp, sizeof tmp, ".new");
    f = open_file(tmp, "wb");
    if (!f)
        return 0;
    err = fprintf(f, "# Conker: Live & Recompiled, saved Configure Game presets\n") < 0;
    for (i = 0; i < s_n; i++) {
        err |= fprintf(f, "\n[%s]\n", s_p[i].name) < 0;
        for (k = 0; k < s_p[i].n; k++)
            err |= fprintf(f, "%s=%s\n", s_p[i].kv[k].key, s_p[i].kv[k].val) < 0;
    }
    err |= fclose(f) != 0;
    if (err) {
        remove_file(tmp);
        return 0;
    }
    if (s_odd) {
        path_of(bad, sizeof bad, ".bad");
        if (!replace_file(path, bad)) {
            remove_file(tmp);
            return 0;                   /* the odd file can't be kept: not written over */
        }
        fprintf(stderr, "[PRESET] the old presets.ini is kept as presets.ini.bad\n");
        s_odd = 0;
    }
    if (!replace_file(tmp, path)) {
        remove_file(tmp);
        return 0;
    }
    return 1;
}

/* ---- the calls ---- */

int mp_presets_count(void)
{
    int n;
    AcquireSRWLockExclusive(&s_lock);
    read_file();
    n = s_n;
    ReleaseSRWLockExclusive(&s_lock);
    return n;
}

int mp_presets_name(int i, char *out, size_t n)
{
    int ok;
    AcquireSRWLockExclusive(&s_lock);
    read_file();
    ok = i >= 0 && i < s_n;
    snprintf(out, n, "%s", ok ? s_p[i].name : "");
    ReleaseSRWLockExclusive(&s_lock);
    return ok;
}

int mp_presets_find(const char *name)
{
    int i;
    AcquireSRWLockExclusive(&s_lock);
    read_file();
    i = find(name);
    ReleaseSRWLockExclusive(&s_lock);
    return i;
}

int mp_presets_values(int i, int v[MPP_COUNT])
{
    const char *s;
    int k, ok;
    AcquireSRWLockExclusive(&s_lock);
    read_file();
    ok = i >= 0 && i < s_n;
    for (k = 0; k < MPP_COUNT; k++)
        v[k] = ok && (s = value_of(&s_p[i], k_keys[k].key)) != NULL ? parse(k, s) : -1;
    ReleaseSRWLockExclusive(&s_lock);
    return ok;
}

int mp_presets_text(int i, char *out, size_t n)
{
    size_t at = 0;
    int k, ok;
    if (!n)
        return 0;
    out[0] = 0;
    AcquireSRWLockExclusive(&s_lock);
    read_file();
    ok = i >= 0 && i < s_n;
    for (k = 0; ok && k < s_p[i].n && at < n; k++)
        at += (size_t)snprintf(out + at, n - at, "%s%s=%s", k ? " " : "", s_p[i].kv[k].key, s_p[i].kv[k].val);
    ReleaseSRWLockExclusive(&s_lock);
    return ok;
}

int mp_presets_save(const char *name, const int v[MPP_COUNT])
{
    static Preset was;
    char nm[MP_PRESET_NAME], t[VAL_LEN];
    Preset *p;
    int i, k, j, fresh;
    if (!mp_presets_clean(name, nm, sizeof nm))
        return MP_PRESETS_FAILED;
    AcquireSRWLockExclusive(&s_lock);
    read_file();
    i = find(nm);
    fresh = i < 0;
    if (fresh && s_n >= MP_PRESETS_MAX) {
        ReleaseSRWLockExclusive(&s_lock);
        return MP_PRESETS_FULL;
    }
    if (fresh) {
        i = s_n++;
        memset(&s_p[i], 0, sizeof s_p[i]);
    }
    p = &s_p[i];
    was = *p;
    snprintf(p->name, sizeof p->name, "%s", nm);
    for (k = 0; k < MPP_COUNT; k++) {
        if (v[k] < 0)
            continue;                   /* not known here: what the preset had stays */
        text(k, v[k], t, sizeof t);
        for (j = 0; j < p->n && strcmp(p->kv[j].key, k_keys[k].key); j++)
            ;
        if (j >= KEYS_MAX)
            continue;
        if (j == p->n)
            snprintf(p->kv[p->n++].key, KEY_LEN, "%s", k_keys[k].key);
        snprintf(p->kv[j].val, VAL_LEN, "%s", t);
    }
    if (!write_file()) {
        *p = was;                       /* what the file holds */
        if (fresh)
            s_n--;
        i = MP_PRESETS_FAILED;
    }
    ReleaseSRWLockExclusive(&s_lock);
    fprintf(stderr, i < 0 ? "[PRESET] \"%s\" could not be saved\n" : "[PRESET] \"%s\" saved\n", nm);
    fflush(stderr);
    return i;
}

int mp_presets_delete(int i)
{
    static Preset was;
    int ok;
    AcquireSRWLockExclusive(&s_lock);
    read_file();
    ok = i >= 0 && i < s_n;
    if (ok) {
        was = s_p[i];
        memmove(&s_p[i], &s_p[i + 1], sizeof s_p[0] * (size_t)(s_n - 1 - i));
        s_n--;
        if (!write_file()) {
            memmove(&s_p[i + 1], &s_p[i], sizeof s_p[0] * (size_t)(s_n - i));
            s_p[i] = was;
            s_n++;
            ok = 0;
        }
        fprintf(stderr, "[PRESET] \"%s\" %s\n", was.name, ok ? "deleted" : "could not be deleted");
        fflush(stderr);
    }
    ReleaseSRWLockExclusive(&s_lock);
    return ok ? 0 : -1;
}
