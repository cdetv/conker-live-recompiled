/* The offensive-name filter (to-do 406; name_filter.h).
 *
 * The user (2026-12-08): "Yes, toggleable by players, on by default. Swear words are fine, racism/slurs/offensive
 * language is not"; "Yes, have it cover lobby scoreboard and kill feed. Don't write the censored word list in plain
 * text if avoidable". Every place the game shows another machine's player name asks 0x00299D60 (ecx = the machine
 * entry, eax = its player 0-3: entry +0x794 + 0x11 j, 16 letters): the lobby roster (0x0028BD90), the scoreboards
 * and results (0x0026F7B0, 0x00271360, EndGStat), the kill list (0x0025BB80 via 0x00257E40), the name tags over
 * players (0x00261A90 from hud_char_name 0x003462E0) and the joined / left lines. Its wrapper (recomp_manual.c) hands
 * the name to name_filter_player_name: with the filter on, a name holding a word of the list comes back with that
 * word's letters as '*' (a copy in our own guest block; the game's name and what goes over the network stay as they
 * are, so each player's own switch decides only what that player sees). This copy's own players are never filtered.
 *
 * The list is hashed (FNV-1a 32 of the word, its length and kind; scripts/name_filter_hash.py from a plain list kept
 * outside git): "any" words count anywhere in the name once it is lower-cased, look-alike digits and signs read as
 * letters (0 o, 1 i, 3 e, 4 a, 5 s, 7 t, 8 b, 9 g, @ a, $ s, ! i, | i) and separators dropped; "token" words (short
 * ones innocent names contain: grape, raccoon, spice) only as a whole part of the name, split at separators and a
 * small letter followed by a capital; "raw" codes in the name as typed; "except" words are innocent words holding an
 * "any" word (a match inside one is left alone). Not caught: spellings the list does not hold, letters doubled to
 * dodge it. */
#include <windows.h>
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "name_filter.h"
#include "settings.h"

typedef struct {
    uint32_t h;
    uint8_t len, kind;
} NfWord;

enum { NF_ANY, NF_TOKEN, NF_RAW, NF_EXCEPT };

/* -- the hashed word table (scripts/name_filter_hash.py) -- */
static const NfWord k_words[] = {
    { 0x002E492Fu,  8, 3 }, { 0x08249237u, 10, 0 }, { 0x1285C2C9u, 12, 0 }, { 0x1414E96Au,  4, 1 },
    { 0x1544EAC8u,  4, 1 }, { 0x17760EAAu,  4, 1 }, { 0x177C8489u,  9, 0 }, { 0x1A7E40B3u,  4, 1 },
    { 0x1D016FDDu,  4, 1 }, { 0x21E8E371u,  3, 1 }, { 0x262461CDu,  4, 1 }, { 0x2811B369u, 14, 0 },
    { 0x284100FFu, 10, 0 }, { 0x312D9805u,  6, 0 }, { 0x31D2BE1Au,  9, 0 }, { 0x33DC41A1u, 16, 0 },
    { 0x36C9C3B0u,  7, 0 }, { 0x41521BDFu,  7, 0 }, { 0x4923AD58u, 10, 0 }, { 0x4B2884EFu, 10, 0 },
    { 0x50CE0758u,  4, 1 }, { 0x540A2BEAu,  5, 1 }, { 0x5E10C021u, 10, 0 }, { 0x5E70E3F3u,  6, 0 },
    { 0x62BFA028u,  5, 1 }, { 0x635B1B38u,  8, 0 }, { 0x639D5C26u,  4, 1 }, { 0x63CD5B1Cu, 11, 0 },
    { 0x65339E74u,  8, 0 }, { 0x6B7A2C6Eu,  5, 1 }, { 0x6C6AF64Fu,  8, 0 }, { 0x70D1D9E8u, 11, 0 },
    { 0x71F345E8u,  3, 0 }, { 0x71FAA974u,  5, 0 }, { 0x737D45C4u,  7, 0 }, { 0x788577FEu,  9, 0 },
    { 0x7954DEC0u,  5, 1 }, { 0x7A54E053u,  5, 1 }, { 0x7A56396Bu, 11, 0 }, { 0x7BE1C03Du,  8, 1 },
    { 0x7D60705Eu,  8, 0 }, { 0x7DF6521Eu,  4, 1 }, { 0x7E8DDE33u,  4, 1 }, { 0x7F8FC16Du,  7, 0 },
    { 0x824E0807u,  6, 1 }, { 0x853FEBAEu,  4, 1 }, { 0x883EEF41u,  6, 1 }, { 0x905502F5u,  5, 1 },
    { 0x91DCF5D1u,  7, 2 }, { 0x93AE63D5u, 10, 0 }, { 0x948002A1u,  6, 1 }, { 0x955B3EC5u,  6, 0 },
    { 0x95C1F586u, 10, 0 }, { 0x964C1363u, 11, 0 }, { 0x970E8106u,  7, 1 }, { 0x97847096u,  7, 1 },
    { 0x99231A9Cu,  5, 1 }, { 0x9A97550Bu,  6, 0 }, { 0x9DEACC93u,  5, 1 }, { 0x9E08F5CAu, 10, 3 },
    { 0x9F337ECFu,  8, 0 }, { 0x9FE06824u, 10, 0 }, { 0xA0A04CE7u,  5, 1 }, { 0xA4705559u,  6, 0 },
    { 0xAFB06D87u,  9, 3 }, { 0xB1F8089Du,  3, 1 }, { 0xB312C8D3u,  4, 1 }, { 0xB47968E5u,  6, 0 },
    { 0xB5EAF25Bu,  5, 1 }, { 0xB7C3C197u,  5, 1 }, { 0xB90AA4F5u,  4, 1 }, { 0xBB1ACB06u,  7, 3 },
    { 0xBB7B0C24u,  7, 1 }, { 0xBCE248A6u,  5, 0 }, { 0xBD21244Fu,  6, 1 }, { 0xBE277666u, 13, 0 },
    { 0xBEEB989Cu,  7, 1 }, { 0xC2797EEFu,  6, 0 }, { 0xC45F0C37u,  9, 0 }, { 0xC86BE502u,  5, 1 },
    { 0xC9F777D5u,  5, 1 }, { 0xCBEDAB6Cu,  3, 1 }, { 0xD1C0FEF2u,  5, 1 }, { 0xD4A3B882u,  7, 0 },
    { 0xD4BA268Cu, 10, 0 }, { 0xD9EB56DDu,  5, 0 }, { 0xDA97B6A4u,  4, 1 }, { 0xDBAAAA0Eu,  5, 1 },
    { 0xDC08AE09u,  4, 1 }, { 0xDDFB81E8u,  4, 2 }, { 0xE00925C8u,  6, 1 }, { 0xE7587F0Cu,  7, 0 },
    { 0xE8E1BB43u,  5, 1 }, { 0xEF08753Cu,  6, 0 }, { 0xF23E2DE2u,  4, 1 }, { 0xF3D231F7u, 10, 0 },
    { 0xF3D4D475u,  5, 1 }, { 0xF6A4B84Eu,  5, 1 }, { 0xF729446Au,  9, 0 }, { 0xF9603045u,  4, 1 },
    { 0xFA015931u, 10, 0 }, { 0xFA86AB19u,  8, 0 }, { 0xFD2137D1u,  7, 1 }, { 0xFD84968Fu,  7, 0 },
    { 0xFF52D5BEu, 16, 0 },
};
/* -- end of the hashed word table -- */

#define NF_WORDS ((int)(sizeof k_words / sizeof k_words[0]))
#define NF_MAX   64                     /* letters of a name looked at */

static uint32_t fnv(const char *s, int n)
{
    uint32_t h = 0x811C9DC5u;
    int i;
    for (i = 0; i < n; i++)
        h = (h ^ (uint8_t)s[i]) * 0x01000193u;
    return h;
}

static int has(const char *s, int n, int kind)
{
    const uint32_t h = fnv(s, n);
    int lo = 0, hi = NF_WORDS - 1, i;
    while (lo < hi) {                   /* the first entry with this hash (the table is sorted by it) */
        const int mid = (lo + hi) / 2;
        if (k_words[mid].h < h)
            lo = mid + 1;
        else
            hi = mid;
    }
    for (i = lo; i < NF_WORDS && k_words[i].h == h; i++)
        if (k_words[i].len == n && k_words[i].kind == kind)
            return 1;
    return 0;
}

/* A character as the matching reads it: a lower-case letter, or 0 (a separator). */
static char letter_of(char c)
{
    static const char from[] = "013457890@$!|", to[] = "oieastbgo" "asii";
    const char *p;
    if (c >= 'A' && c <= 'Z')
        return (char)(c - 'A' + 'a');
    if (c >= 'a' && c <= 'z')
        return c;
    p = c ? strchr(from, c) : NULL;
    return p ? to[p - from] : 0;
}

int name_filter_censor(const char *in, char *out, size_t outn)
{
    char norm[NF_MAX], raw[NF_MAX];
    int pos[NF_MAX], rpos[NF_MAX], start[NF_MAX + 1], m = 0, r = 0, n, i, s, len, hit = 0;
    uint8_t mark[NF_MAX];
    if (!in || !out || !outn)
        return 0;
    n = (int)strlen(in);
    if (n > NF_MAX)
        n = NF_MAX;
    memset(mark, 0, sizeof mark);
    memset(start, 0, sizeof start);
    for (i = 0; i < n; i++) {
        const char c = in[i], l = letter_of(c);
        if (isalnum((unsigned char)c)) {
            raw[r] = (char)tolower((unsigned char)c);
            rpos[r++] = i;
        }
        if (!l)
            continue;
        /* a whole part starts after a separator, at the name's start, or at a capital after a small letter */
        start[m] = m == 0 || !letter_of(in[i - 1])
                   || (isupper((unsigned char)c) && islower((unsigned char)in[i - 1]));
        norm[m] = l;
        pos[m++] = i;
    }
    start[m] = 1;
    /* anywhere */
    for (s = 0; s < m; s++)
        for (len = 3; len <= 24 && s + len <= m; len++) {
            int e, l2, inside = 0;
            if (!has(norm + s, len, NF_ANY))
                continue;
            for (e = 0; e <= s && !inside; e++)
                for (l2 = s + len - e; e + l2 <= m && l2 <= 24 && !inside; l2++)
                    inside = has(norm + e, l2, NF_EXCEPT);
            if (inside)
                continue;
            for (i = s; i < s + len; i++)
                mark[pos[i]] = 1;
            hit = 1;
        }
    /* whole parts */
    for (s = 0; s < m; s = len) {
        for (len = s + 1; len < m && !start[len]; len++)
            ;
        if (len - s <= 24 && has(norm + s, len - s, NF_TOKEN)) {
            for (i = s; i < len; i++)
                mark[pos[i]] = 1;
            hit = 1;
        }
    }
    /* codes as typed */
    for (s = 0; s < r; s++)
        for (len = 3; len <= 24 && s + len <= r; len++)
            if (has(raw + s, len, NF_RAW)) {
                for (i = s; i < s + len; i++)
                    mark[rpos[i]] = 1;
                hit = 1;
            }
    snprintf(out, outn, "%s", in);
    if (!hit)
        return 0;
    for (i = 0; i < n && (size_t)i + 1 < outn; i++)
        if (mark[i])
            out[i] = '*';
    return 1;
}

/* To-do 428: a line of text chat. name_filter_censor drops what stands between letters, right for a name and wrong for a
 * sentence (harmless words side by side make a bad one) and looks at NF_MAX letters: so word by word, and letters that
 * stand alone ("b a d") joined to one word. */
int name_filter_censor_text(const char *in, char *out, size_t outn)
{
    char part[NF_MAX + 1], cen[NF_MAX + 1];
    int at[NF_MAX], n, i, j, k, r = 0, hit = 0;
    if (!in || !out || !outn)
        return 0;
    snprintf(out, outn, "%s", in);
    n = (int)strlen(out);
    for (i = 0; i < n; i = j) {
        if (in[i] == ' ') {
            j = i + 1;
            continue;
        }
        for (j = i; j < n && in[j] != ' '; j++)
            ;
        for (k = i; ; k += NF_MAX / 2) {        /* a longer word in halves that overlap */
            const int len = j - k < NF_MAX ? j - k : NF_MAX;
            int c;
            memcpy(part, in + k, (size_t)len);
            part[len] = 0;
            if (name_filter_censor(part, cen, sizeof cen)) {
                hit = 1;
                for (c = 0; c < len; c++)
                    if (cen[c] == '*')
                        out[k + c] = '*';
            }
            if (k + len >= j)
                break;
        }
    }
    for (i = 0; i <= n; i++) {
        const int alone = i < n && in[i] != ' ' && (!i || in[i - 1] == ' ') && (i + 1 >= n || in[i + 1] == ' ');
        if (i < n && in[i] == ' ')
            continue;
        if (alone && r < NF_MAX) {
            part[r] = (char)tolower((unsigned char)in[i]);
            at[r++] = i;
            continue;
        }
        if (r >= 3) {
            part[r] = 0;
            if (name_filter_censor(part, cen, sizeof cen)) {
                hit = 1;
                for (k = 0; k < r; k++)
                    if (cen[k] == '*')
                        out[at[k]] = '*';
            }
        }
        r = 0;
    }
    return hit;
}

/* ---- the game's player names ---------------------------------------------------------------------------------- */

#define MACHINES    0x00864EC8u         /* the remote machines, 0xA50 each */
#define MACHINE_MAX 15
#define NAME_AT     0x794u              /* + 0x11 j: a player's name (16 letters and the end) */
#define NAME_SIZE   0x11u

extern void sub_0024EDF0(void);         /* the game's malloc (cdecl size) */

static uint32_t s_block;                /* our guest copies: MACHINE_MAX x 4 names of NAME_SIZE */
static char s_seen[MACHINE_MAX][4][NAME_SIZE];   /* the name each copy was made from */
static uint8_t s_hid[MACHINE_MAX][4];   /* 1 = that name was censored */
static int s_on = -1;
static DWORD s_on_at;

/* RECOMP_NAME_FILTER as it was at the start (a test's -Env, or the stored setting: settings.c copies a setting into its
 * variable unless the variable is already set) counts until the player changes the setting (F2 / the Multiplayer
 * page), which does not touch the variable. Reading the setting alone ignored RECOMP_NAME_FILTER=0 (names406,
 * 2026-12-08). */
int name_filter_on(void)
{
    static int env0 = -2;               /* -1: no variable; else 0 / 1 */
    static char stored0[8];
    if (s_on < 0 || GetTickCount() - s_on_at > 500u) {     /* F2 / the Multiplayer page may change it */
        const char *v = settings_get("mp_name_filter");
        if (env0 == -2) {
            const char *e = getenv("RECOMP_NAME_FILTER");
            env0 = e && *e ? (*e != '0') : -1;
            snprintf(stored0, sizeof stored0, "%s", v ? v : "");
        }
        s_on = env0 >= 0 && !strcmp(stored0, v ? v : "") ? env0 : !(v && *v == '0');
        s_on_at = GetTickCount();
    }
    return s_on;
}

static uint32_t block(void)
{
    uint32_t ret_esp;
    if (s_block)
        return s_block;
    {
        const uint32_t r_eax = g_eax, r_ecx = g_ecx, r_edx = g_edx, r_ebx = g_ebx;
        const uint32_t r_esi = g_esi, r_edi = g_edi, r_ebp = g_ebp;
        ret_esp = g_esp;
        g_esp -= 4;
        MEM32(g_esp) = MACHINE_MAX * 4u * NAME_SIZE;
        g_esp -= 4;
        MEM32(g_esp) = 0;               /* return address */
        sub_0024EDF0();
        s_block = g_eax;
        g_eax = r_eax; g_ecx = r_ecx; g_edx = r_edx; g_ebx = r_ebx;
        g_esi = r_esi; g_edi = r_edi; g_ebp = r_ebp; g_esp = ret_esp;
    }
    if (s_block)
        memset((void *)XBOX_PTR(s_block), 0, MACHINE_MAX * 4u * NAME_SIZE);
    return s_block;
}

uint32_t name_filter_player_name(uint32_t entry, uint32_t j, uint32_t name)
{
    char now[NAME_SIZE], out[NAME_SIZE];
    uint32_t m, i, at;
    if (j > 3u || entry < MACHINES || entry >= MACHINES + 0xA50u * MACHINE_MAX || (entry - MACHINES) % 0xA50u
        || name != entry + NAME_AT + NAME_SIZE * j || !name_filter_on())
        return name;
    m = (entry - MACHINES) / 0xA50u;
    for (i = 0; i + 1 < NAME_SIZE; i++)
        now[i] = (char)MEM8(name + i);
    now[NAME_SIZE - 1] = 0;
    if (strcmp(now, s_seen[m][j]) || !s_seen[m][j][0]) {
        memcpy(s_seen[m][j], now, NAME_SIZE);
        s_hid[m][j] = (uint8_t)name_filter_censor(now, out, sizeof out);
        if (s_hid[m][j]) {
            if (!block()) {
                s_hid[m][j] = 0;
                return name;
            }
            at = s_block + (m * 4u + j) * NAME_SIZE;
            for (i = 0; i < NAME_SIZE; i++)
                MEM8(at + i) = (uint8_t)out[i];
            fprintf(stderr, "[NAMES] machine %u player %u: its name shown censored by the name filter (to-do 406)\n",
                    m, j);
        }
    }
    return s_hid[m][j] && s_block ? s_block + (m * 4u + j) * NAME_SIZE : name;
}
