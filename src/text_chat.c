/* text_chat.c: text chat in online play (to-do 428; design docs/research/mp/text-chat-plan.md, build plan
 * docs/research/plans-after-1.2.0/428-text-chat.md).
 *
 * The user (2026-12-25): the key is U, "Make "Enter" work while in game as well"; everyone or your team, "Make it so
 * Tab only switches it while the user is typing/chat box is open"; a line stays 10 seconds, 5 at most; in the lobby too;
 * "Not usable with controller"; on by default; the open box shows the last ten; one mute for voice and text; names in
 * the team's colour; no joined / left lines.
 *
 * The game has no text chat, so all of it is ours. A line goes to each other player as game data does (net_xnet.c:
 * straight, or through the host, which is the only way between a Public game's joiners), on a title port of our own,
 * TEXT_CHAT_PORT, with the pair's proof on it: nobody writes as another. The network loses, doubles and swaps
 * datagrams, so each line has a number, its receiver says "got it", and it is sent again until then: every RESEND_MS,
 * after RESEND_FAST tries every RESEND_SLOW_MS (a player in a load answers late), given up GIVE_UP_MS after it was
 * written. A receiver gets the next line only once it has the one before: so they arrive in order, and a number not above
 * the last one taken is an old datagram (a double, or somebody playing one back): answered, never shown again.
 *
 * What comes in is not trusted: only players in our lobby or match (net_xnet.c), exact lengths, whole UTF-8, no
 * control / invisible / right-to-left / combining characters, TEXT_CHAT_LETTERS at most, RX_LINES in RATE_MS from one
 * player, a team line only from our own team. The text is only ever drawn letter by letter (text_chat_draw.cpp): it
 * never goes through a format string, through the game's own text calls (which read tags in it) or
 * through T(). It never goes to the log either (Report Bug's zips are public): RECOMP_CHAT_LOG=1 writes numbers and
 * lengths. Only the --debug console shows it ("chat list").
 *
 * Threads: text_chat_frame and text_chat_on_datagram run on the game thread, the box and the lines on the overlay's, the
 * key on the window's; s_lock covers what they share. It is a leaf: nothing is called with it held that takes another
 * lock (net_xnet.c calls us with its own held). */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "text_chat.h"
#include "controls.h"
#include "game_modes.h"
#include "mp_prompt_key.h"
#include "name_filter.h"
#include "net_xnet.h"
#include "online_menus.h"               /* online_menus_streamer */
#include "room_code.h"
#include "settings.h"
#include "voice_chat.h"                 /* the mutes, the board */

#define GAME_TYPE     0x00863D04u       /* 2 System Link */
#define SESSION       0x00863D08u       /* 2 lobby, 3 match */
#define LOCAL_MASK    0x0086E980u       /* u8: the local players signed in */
#define LOCAL_TEAM    0x00862CC0u       /* u32 x2: 0 SHC, 1 Tediz */
#define LOCAL_NAME    0x00862CD0u       /* x2 -> a player's profile; +8 -> the name it shows (wide) */
#define MACHINES      0x00864EC8u       /* the remote machines, 0xA50 each */
#define MACHINE_COUNT 0x00864EC1u       /* s8 */

#define RESEND_MS      500u
#define RESEND_FAST    10
#define RESEND_SLOW_MS 2000u
#define GIVE_UP_MS     30000u
#define RATE_MS        10000u
#define TX_LINES       5                /* what one player may write in RATE_MS */
#define RX_LINES       8                /* ... and what is shown of one player, whatever his copy allows */
#define LEFT_MS        3000u            /* out of the lobby / match this long: the lines are forgotten */
#define FRESH_MS       1500u            /* no game frame for longer: a load, the box doesn't open */

/* The datagram: 'T', version 1, what it is, flags (bit 0: to the team only), the line's number (u32 LE); a line then has
 * the length of its text (u16 LE) and the text. */
#define VER            1u
#define MSG_LINE       1u
#define MSG_GOT        2u
#define HEAD           8
#define LINE_HEAD      10
#define TO_TEAM        1u

typedef struct { uint32_t id; int done, tries; DWORD next; } To;
typedef struct {
    uint32_t seq;
    int      team, resolved, nto, len;
    DWORD    at;
    To       to[15];
    char     text[TEXT_CHAT_BYTES];
} Out;
#define OUTS 16
static Out s_out[OUTS];                 /* oldest first */
static int s_nout;
static uint32_t s_seq;                  /* our last line's number, for as long as the game runs (so is our id) */
static DWORD s_tx_at[TX_LINES];         /* when the last ones were written (0 = never) */

typedef struct {
    uint32_t id, last, got;
    int      have, got_due;
    DWORD    heard, at[RX_LINES];
} From;
#define FROMS 32
static From s_from[FROMS];

typedef struct {
    uint32_t serial;
    int      team, team_only, own;
    DWORD    at;
    char     raw[TEXT_CHAT_NAME];       /* the name as the game has it (the mutes go by it) */
    char     name[2][TEXT_CHAT_NAME];   /* as shown: as it is, through the name filter */
    char     text[2][TEXT_CHAT_BYTES];  /* the same */
} Line;
#define LINES 32
static Line s_line[LINES];
static uint32_t s_serial;               /* the newest line's; its place is serial % LINES */
static uint32_t s_first = 1;            /* lines before this one are forgotten (another session) */

static SRWLOCK s_lock = SRWLOCK_INIT;
static struct { unsigned sent, again, arrived, gave_up, shown, twice, rate, broken, other_team, muted, off; } s_n;

/* Said by the game thread each frame, read by the others. */
static volatile LONG s_where;           /* 0, 1 the lobby, 2 a match (0 too with the setting off) */
static volatile LONG s_teams;           /* 1 = team lines are possible */
static volatile LONG s_enter;           /* 1 = Enter opens the box */
static volatile LONG s_quiet;           /* 1 = no lines over the picture (Hide HUD) */
static volatile LONG s_frame_at;
static char s_own_name[TEXT_CHAT_NAME]; /* s_lock */
static int  s_own_team = -1;            /* s_lock */

extern int conker_MpHudHidden(void);    /* recomp_manual.c */

static int log_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *v = getenv("RECOMP_CHAT_LOG");
        on = v && *v == '1';
    }
    return on;
}

static int guest_ok(uint32_t va)
{
    return va >= 0x00010000u && va < 0x84000000u;
}

/* ==== UTF-8 and what may be in a line ==== */

/* The character at p (n bytes left): its length, 0 = broken (cut short, too long a form, a surrogate, past the end). */
static int u8_read(const uint8_t *p, int n, uint32_t *c)
{
    int k, len;
    uint32_t v;
    if (n < 1)
        return 0;
    if (p[0] < 0x80u) {
        *c = p[0];
        return 1;
    }
    len = p[0] >= 0xC2u && p[0] <= 0xDFu ? 2 : (p[0] & 0xF0u) == 0xE0u ? 3 : p[0] >= 0xF0u && p[0] <= 0xF4u ? 4 : 0;
    if (!len || n < len)
        return 0;
    v = p[0] & (0xFFu >> (len + 1));
    for (k = 1; k < len; k++) {
        if ((p[k] & 0xC0u) != 0x80u)
            return 0;
        v = v << 6 | (p[k] & 0x3Fu);
    }
    if ((len == 3 && v < 0x800u) || (len == 4 && (v < 0x10000u || v > 0x10FFFFu)) || (v >= 0xD800u && v <= 0xDFFFu))
        return 0;
    *c = v;
    return len;
}

uint32_t text_chat_next(const char **p)
{
    uint32_t c = 0;
    const int len = u8_read((const uint8_t *)*p, (int)strnlen(*p, 4), &c);
    if (!len || !c)
        return 0;
    *p += len;
    return c;
}

static int is_space(uint32_t c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == 0xA0u || c == 0x1680u || (c >= 0x2000u && c <= 0x200Au) || c == 0x202Fu
           || c == 0x205Fu || c == 0x3000u;
}

int text_chat_char_ok(uint32_t c)
{
    static const uint32_t out[][2] = {
        { 0x0000, 0x001F }, { 0x007F, 0x009F }, { 0x00AD, 0x00AD },
        { 0x0300, 0x036F }, { 0x0483, 0x0489 },         /* marks put on the letter before: piled up they cover the picture */
        { 0x061C, 0x061C }, { 0x115F, 0x1160 }, { 0x17B4, 0x17B5 }, { 0x180B, 0x180F }, { 0x1AB0, 0x1AFF },
        { 0x1DC0, 0x1DFF },
        { 0x200B, 0x200F }, { 0x2028, 0x202E }, { 0x2060, 0x206F },     /* invisible, line ends, right to left */
        { 0x20D0, 0x20FF }, { 0x3164, 0x3164 }, { 0xE000, 0xF8FF }, { 0xFDD0, 0xFDEF }, { 0xFE00, 0xFE0F },
        { 0xFE20, 0xFE2F }, { 0xFEFF, 0xFEFF }, { 0xFFA0, 0xFFA0 }, { 0xFFF0, 0xFFFF }, { 0xE0000, 0x10FFFF },
    };
    size_t i;
    for (i = 0; i < sizeof out / sizeof out[0]; i++)
        if (c >= out[i][0] && c <= out[i][1])
            return 0;
    return 1;
}

/* in (len bytes) as a line may be: spaces single and none at the ends, what may not be in it left out, at most
 * TEXT_CHAT_LETTERS. Its letters, 0 = nothing left, -1 = not UTF-8. */
static int clean(const char *in, int len, char out[TEXT_CHAT_BYTES])
{
    int i = 0, n = 0, letters = 0, space = 0;
    while (i < len) {
        uint32_t c = 0;
        const int k = u8_read((const uint8_t *)in + i, len - i, &c);
        if (!k)
            return -1;
        if (is_space(c))
            space = letters > 0;
        else if (text_chat_char_ok(c) && letters < TEXT_CHAT_LETTERS) {
            if (space && letters + 1 < TEXT_CHAT_LETTERS) {
                out[n++] = ' ';
                letters++;
            }
            space = 0;
            memcpy(out + n, in + i, (size_t)k);
            n += k;
            letters++;
        }
        i += k;
    }
    out[n] = 0;
    return letters;
}

/* The game's names are Latin-1. */
static void name_utf8(const char *raw, char *out)
{
    char *o = out;
    for (; *raw && o < out + TEXT_CHAT_NAME - 3; raw++) {
        const unsigned char b = (unsigned char)*raw;
        if (b >= 0xA0u && b != 0xADu) {
            *o++ = (char)(0xC0u | b >> 6);
            *o++ = (char)(0x80u | (b & 0x3Fu));
        } else
            *o++ = b < 0x20u || b >= 0x7Fu ? ' ' : (char)b;
    }
    *o = 0;
}

/* Streamer mode (to-do 486): a room or reply code holds an address. 21 or 16 digits, spaces and dashes between them,
 * that the Join box would take (room_code_read) show as stars, as everywhere else. */
void text_chat_hide_codes(char *s)
{
    char *at[TEXT_CHAT_BYTES], *p = s;
    char digits[22];
    if (!online_menus_streamer())
        return;
    while (*p) {
        int n = 0, i = 0, k;
        for (; (*p >= '0' && *p <= '9') || *p == ' ' || *p == '-'; p++)
            if (*p != ' ' && *p != '-')
                at[n++] = p;
        while (i + 16 <= n) {
            int len = 0;
            for (k = 21; k >= 16 && !len; k -= 5) {
                int j;
                if (i + k > n)
                    continue;
                for (j = 0; j < k; j++)
                    digits[j] = *at[i + j];
                digits[k] = 0;
                if (room_code_read(digits, NULL, NULL, NULL, NULL) == 0)
                    len = k;
            }
            for (k = 0; k < len; k++)
                *at[i + k] = '*';
            i += len ? len : 1;
        }
        if (*p)
            p++;
    }
}

/* ==== the lines kept ==== */

/* s_lock held. raw: the name as the game has it; utf8: ours already in UTF-8 (raw "" then). */
static void add_line(const char *raw, const char *utf8, const char *text, int team, int team_only, int own)
{
    Line *l;
    char hid[TEXT_CHAT_NAME];
    if (!++s_serial)
        s_serial = LINES;               /* 0 is no line's (never seen: four thousand million of them) */
    l = &s_line[s_serial % LINES];
    memset(l, 0, sizeof *l);
    l->serial = s_serial;
    l->at = GetTickCount();
    l->team = team;
    l->team_only = team_only;
    l->own = own;
    strcpy_s(l->raw, sizeof l->raw, raw);
    if (own) {                          /* this player's own words are not filtered, as his name is not */
        strcpy_s(l->name[0], sizeof l->name[0], utf8);
        strcpy_s(l->name[1], sizeof l->name[1], utf8);
        strcpy_s(l->text[0], sizeof l->text[0], text);
        strcpy_s(l->text[1], sizeof l->text[1], text);
        return;
    }
    name_utf8(raw, l->name[0]);
    name_filter_censor(raw, hid, sizeof hid);
    name_utf8(hid, l->name[1]);
    strcpy_s(l->text[0], sizeof l->text[0], text);
    name_filter_censor_text(text, l->text[1], sizeof l->text[1]);
}

int text_chat_lines(TextChatLine *out, int max, float max_age)
{
    const int hide = name_filter_on() != 0;
    const DWORD now = GetTickCount();
    char raw[TEXT_CHAT_NAME];
    int n = 0, i;
    uint32_t k;
    for (k = 0; k < LINES && n < max; k++) {        /* newest first, turned round below */
        TextChatLine *t = &out[n];
        int have = 0, old = 0;
        raw[0] = 0;
        AcquireSRWLockExclusive(&s_lock);
        if (s_serial >= s_first + k && s_serial > k) {
            const Line *l = &s_line[(s_serial - k) % LINES];
            have = l->serial == s_serial - k;
            if (have) {
                t->serial = l->serial;
                t->team = l->team;
                t->team_only = l->team_only;
                t->own = l->own;
                t->age = (float)(now - l->at) / 1000.0f;
                if (now - l->at > 0x80000000u)
                    t->age = 0.0f;      /* written after `now` was read */
                old = max_age > 0.0f && t->age >= max_age;
                strcpy_s(t->name, sizeof t->name, l->name[hide]);
                strcpy_s(t->text, sizeof t->text, l->text[hide]);
                strcpy_s(raw, sizeof raw, l->raw);
            }
        }
        ReleaseSRWLockExclusive(&s_lock);
        if (!have || old)
            break;
        if (!t->own && voice_name_muted(raw))
            continue;                   /* one mute for his voice and his text (the user), older lines too */
        text_chat_hide_codes(t->text);
        n++;
    }
    for (i = 0; i < n / 2; i++) {
        const TextChatLine t = out[i];
        out[i] = out[n - 1 - i];
        out[n - 1 - i] = t;
    }
    return n;
}

/* ==== writing ==== */

int text_chat_online(void)
{
    return (int)s_where;
}

int text_chat_teams(void)
{
    return s_where == 2 && s_teams;
}

int text_chat_send(const char *utf8, int team)
{
    char text[TEXT_CHAT_BYTES];
    const DWORD now = GetTickCount() ? GetTickCount() : 1u;
    int i, r = TEXT_CHAT_SENT;
    if (!utf8 || clean(utf8, (int)strlen(utf8), text) < 1)
        return TEXT_CHAT_EMPTY;
    if (!s_where)
        return TEXT_CHAT_NOT_HERE;
    if (team && !text_chat_teams())
        return TEXT_CHAT_NO_TEAM;       /* never to everyone what was meant for the team */
    AcquireSRWLockExclusive(&s_lock);
    if ((s_tx_at[0] && now - s_tx_at[0] < RATE_MS) || s_nout == OUTS)
        r = TEXT_CHAT_TOO_FAST;
    else {
        Out *o = &s_out[s_nout++];
        for (i = 0; i + 1 < TX_LINES; i++)
            s_tx_at[i] = s_tx_at[i + 1];
        s_tx_at[TX_LINES - 1] = now;
        memset(o, 0, sizeof *o);
        o->seq = ++s_seq;
        o->team = team != 0;
        o->at = now;
        o->len = (int)strlen(text);
        memcpy(o->text, text, sizeof o->text);
        add_line("", s_own_name, text, s_own_team, team != 0, 1);
        s_n.sent++;
    }
    ReleaseSRWLockExclusive(&s_lock);
    return r;
}

static int put_line(uint8_t *b, uint32_t seq, int team, const char *text, int len)
{
    b[0] = 'T';
    b[1] = VER;
    b[2] = MSG_LINE;
    b[3] = team ? TO_TEAM : 0u;
    b[4] = (uint8_t)seq;
    b[5] = (uint8_t)(seq >> 8);
    b[6] = (uint8_t)(seq >> 16);
    b[7] = (uint8_t)(seq >> 24);
    b[8] = (uint8_t)len;
    b[9] = (uint8_t)(len >> 8);
    memcpy(b + LINE_HEAD, text, (size_t)len);
    return LINE_HEAD + len;
}

/* ==== the game thread ==== */

/* A machine's first player: his number there, -1 none. */
static int first_player(uint32_t entry)
{
    const uint32_t bits = MEM32(entry + 0x758u);
    return bits & 1u ? 0 : bits & 2u ? 1 : -1;
}

static int entry_team(uint32_t entry)
{
    const int j = first_player(entry);
    return j < 0 ? -1 : (int)(MEM32(entry + 4u + 4u * (uint32_t)j) & 1u);
}

/* Who gets the line: every other machine in the game, or those of our team. s_lock held (nothing here takes one). */
static void resolve(Out *o)
{
    const int n = (int8_t)MEM8(MACHINE_COUNT);
    int k;
    o->resolved = 1;
    for (k = 0; k < n && k < 15; k++) {
        const uint32_t e = MACHINES + 0xA50u * (uint32_t)k, id = net_xnet_machine_id(e);
        if (!id || MEM32(e + 0x754u) == 4u || (o->team && entry_team(e) != s_own_team))
            continue;
        o->to[o->nto].id = id;
        o->to[o->nto++].next = GetTickCount();
    }
}

static void own_frame(void)
{
    const int p = !(MEM8(LOCAL_MASK) & 1u) && (MEM8(LOCAL_MASK) & 2u) ? 1 : 0;
    const int team = gm_no_teams() ? -1 : (int)(MEM32(LOCAL_TEAM + 4u * (uint32_t)p) & 1u);
    uint32_t a = MEM32(LOCAL_NAME + 4u * (uint32_t)p);
    char raw[17] = "", name[TEXT_CHAT_NAME];
    int i = 0;
    if (guest_ok(a) && guest_ok(a = MEM32(a + 8u)))
        for (; i < 16 && MEM16(a + 2u * (uint32_t)i); i++)
            raw[i] = (char)(MEM16(a + 2u * (uint32_t)i) < 0x100u ? MEM16(a + 2u * (uint32_t)i) : '?');
    raw[i] = 0;
    name_utf8(raw, name);
    AcquireSRWLockExclusive(&s_lock);
    memcpy(s_own_name, name, sizeof s_own_name);
    s_own_team = team;
    ReleaseSRWLockExclusive(&s_lock);
}

/* Enter is a multiplayer key of the player's own: it stays that. Looked up twice a second (the settings' text). */
static int enter_bound(void)
{
    static DWORD at;
    static int bound;
    if (!at || GetTickCount() - at > 500u) {
        const int n = controls_count(CONTROLS_MP);
        int i;
        at = GetTickCount() ? GetTickCount() : 1u;
        bound = 0;
        for (i = 0; i < n && !bound; i++) {
            const ControlAction *a = controls_action(CONTROLS_MP, i);
            bound = a && a->key && strcmp(a->key, "mp_chat") && controls_keys_has(controls_keys(CONTROLS_MP, i), VK_RETURN);
        }
    }
    return bound;
}

typedef struct { uint32_t id; int out, to, len; uint8_t b[LINE_HEAD + TEXT_CHAT_BYTES]; } Job;

static void send_frame(void)
{
    static Job job[15];                 /* the game thread alone */
    uint32_t busy[15], got_id[FROMS], got_seq[FROMS];
    const DWORD now = GetTickCount();
    int nj = 0, nb = 0, ng = 0, i, k, j;

    AcquireSRWLockExclusive(&s_lock);
    for (i = 0; i < FROMS; i++)
        if (s_from[i].got_due) {
            s_from[i].got_due = 0;
            got_id[ng] = s_from[i].id;
            got_seq[ng++] = s_from[i].got;
        }
    for (i = 0; i < s_nout; i++) {
        Out *o = &s_out[i];
        if (!o->resolved)
            resolve(o);
        for (k = 0; k < o->nto; k++) {
            To *t = &o->to[k];
            if (t->done)
                continue;
            if (now - o->at > GIVE_UP_MS && now - o->at < 0x80000000u) {
                t->done = 1;
                s_n.gave_up++;
                continue;
            }
            for (j = 0; j < nb && busy[j] != t->id; j++)
                ;
            if (j < nb)
                continue;               /* he has not said "got it" to the line before this one */
            if (nb == 15)
                continue;
            busy[nb++] = t->id;
            if ((int32_t)(now - t->next) < 0 || nj == 15)
                continue;
            job[nj].id = t->id;
            job[nj].out = i;
            job[nj].to = k;
            job[nj].len = put_line(job[nj].b, o->seq, o->team, o->text, o->len);
            nj++;
        }
    }
    ReleaseSRWLockExclusive(&s_lock);

    /* Out with no lock of ours held: net_xnet.c takes its own. Only this thread takes lines out of s_out: the places in
     * job[] still hold after it. */
    for (i = 0; i < ng; i++) {
        uint8_t b[HEAD] = { 'T', VER, MSG_GOT, 0u, (uint8_t)got_seq[i], (uint8_t)(got_seq[i] >> 8), (uint8_t)(got_seq[i] >> 16),
                            (uint8_t)(got_seq[i] >> 24) };
        net_xnet_send_chat(got_id[i], b, HEAD);
    }
    for (i = 0; i < nj; i++) {
        const int r = net_xnet_send_chat(job[i].id, job[i].b, job[i].len);
        AcquireSRWLockExclusive(&s_lock);
        {
            To *t = &s_out[job[i].out].to[job[i].to];
            if (r < 0)
                t->done = 1;            /* he left (or we were asked to): nothing more to him, not even once */
            else {
                if (t->tries)
                    s_n.again++;
                t->tries++;
                t->next = now + (t->tries < RESEND_FAST ? RESEND_MS : RESEND_SLOW_MS);
            }
        }
        ReleaseSRWLockExclusive(&s_lock);
        if (log_on())
            fprintf(stderr, "[CHAT] line to %08X, %d bytes: %s\n", job[i].id, job[i].len - LINE_HEAD,
                    r > 0 ? "sent" : r < 0 ? "he is gone" : "no way to him now");
    }

    AcquireSRWLockExclusive(&s_lock);
    for (i = k = 0; i < s_nout; i++) {
        for (j = 0; j < s_out[i].nto && s_out[i].to[j].done; j++)
            ;
        if (s_out[i].resolved && j == s_out[i].nto)
            continue;
        if (k != i)
            s_out[k] = s_out[i];
        k++;
    }
    s_nout = k;
    ReleaseSRWLockExclusive(&s_lock);
}

void text_chat_frame(void)
{
    static DWORD gone_at;
    const char *v = settings_get("text_chat");
    const uint32_t ses = MEM32(SESSION);
    const int online = MEM32(GAME_TYPE) == 2u && (ses == 2u || ses == 3u), on = !(v && *v == '0');
    const int mode = controls_mode();

    InterlockedExchange(&s_frame_at, (LONG)(GetTickCount() ? GetTickCount() : 1u));
    if (!online) {
        InterlockedExchange(&s_where, 0);
        if (!gone_at)
            gone_at = GetTickCount() ? GetTickCount() : 1u;
        AcquireSRWLockExclusive(&s_lock);
        s_nout = 0;                     /* never a late line to a game we left: there it would look like a cheat's
                                           ("still sent game data", net_xnet.c's watch) */
        if (GetTickCount() - gone_at > LEFT_MS)
            s_first = s_serial + 1u;    /* another game's lines are not this one's */
        ReleaseSRWLockExclusive(&s_lock);
        return;
    }
    gone_at = 0;
    own_frame();
    InterlockedExchange(&s_teams, ses == 3u && !gm_no_teams());
    InterlockedExchange(&s_quiet, ses == 3u && conker_MpHudHidden());
    InterlockedExchange(&s_enter, ses == 3u && (mode == CONTROLS_MP || mode == CONTROLS_MULE_GUN) && !voice_board_up()
                                      && !mp_prompt_key_press_button(controls_keyboard_port()) && !enter_bound());
    InterlockedExchange(&s_where, !on ? 0 : ses == 3u ? 2 : 1);
    send_frame();                       /* with the switch off too: "got it", or the others would send for 30 s */
}

static From *from_of(uint32_t id)
{
    int i, old = 0;
    for (i = 0; i < FROMS; i++)
        if (s_from[i].id == id)
            return &s_from[i];
    for (i = 0; i < FROMS; i++) {
        if (!s_from[i].id) {
            old = i;
            break;
        }
        if (GetTickCount() - s_from[i].heard > GetTickCount() - s_from[old].heard)
            old = i;
    }
    memset(&s_from[old], 0, sizeof s_from[old]);
    s_from[old].id = id;
    return &s_from[old];
}

void text_chat_on_datagram(uint32_t id, uint32_t entry, const uint8_t *data, int len)
{
    char text[TEXT_CHAT_BYTES], raw[TEXT_CHAT_NAME] = "";
    const DWORD now = GetTickCount() ? GetTickCount() : 1u;
    const char *what = "shown";
    uint32_t seq;
    int i, k, letters, team, j;
    From *f;

    if (len < HEAD || data[0] != 'T' || data[1] != VER)
        goto broken;
    seq = (uint32_t)data[4] | (uint32_t)data[5] << 8 | (uint32_t)data[6] << 16 | (uint32_t)data[7] << 24;
    if (data[2] == MSG_GOT) {
        if (len != HEAD)
            goto broken;
        AcquireSRWLockExclusive(&s_lock);
        for (i = 0; i < s_nout; i++)
            for (k = 0; s_out[i].seq == seq && k < s_out[i].nto; k++)
                if (s_out[i].to[k].id == id && !s_out[i].to[k].done && s_out[i].to[k].tries) {
                    s_out[i].to[k].done = 1;
                    s_n.arrived++;
                }
        ReleaseSRWLockExclusive(&s_lock);
        return;
    }
    if (data[2] != MSG_LINE || len < LINE_HEAD + 1 || (data[8] | data[9] << 8) != len - LINE_HEAD
        || len - LINE_HEAD > TEXT_CHAT_BYTES - 1)
        goto broken;
    letters = clean((const char *)data + LINE_HEAD, len - LINE_HEAD, text);
    if (letters < 0)
        goto broken;

    /* Who: the name in the game's own table, as the lobby and the boards have it; the line carries none. */
    j = first_player(entry);
    if (j >= 0)
        for (i = 0; i < 16 && MEM8(entry + 0x794u + 0x11u * (uint32_t)j + (uint32_t)i); i++)
            raw[i] = (char)MEM8(entry + 0x794u + 0x11u * (uint32_t)j + (uint32_t)i);
    team = gm_no_teams() ? -1 : entry_team(entry);
    {
        const char *v = settings_get("text_chat");
        const int off = v && *v == '0', muted = voice_name_muted(raw);
        AcquireSRWLockExclusive(&s_lock);
        f = from_of(id);
        f->heard = now;
        f->got = seq;
        f->got_due = 1;                 /* once a frame at most, however many came */
        if (f->have && (int32_t)(seq - f->last) <= 0) {
            s_n.twice++;
            what = "had already";
        } else {
            f->have = 1;
            f->last = seq;
            if (f->at[0] && now - f->at[0] < RATE_MS) {
                s_n.rate++;
                what = "too many from him";
            } else {
                for (i = 0; i + 1 < RX_LINES; i++)
                    f->at[i] = f->at[i + 1];
                f->at[RX_LINES - 1] = now;
                if (off) {
                    s_n.off++;
                    what = "text chat is off here";
                } else if (muted) {
                    s_n.muted++;
                    what = "muted";
                } else if ((data[3] & TO_TEAM) && (team < 0 || team != s_own_team)) {
                    s_n.other_team++;
                    what = "for the other team";
                } else if (letters < 1) {
                    s_n.broken++;
                    what = "nothing in it";
                } else {
                    s_n.shown++;
                    add_line(raw, "", text, team, (data[3] & TO_TEAM) != 0, 0);
                }
            }
        }
        ReleaseSRWLockExclusive(&s_lock);
    }
    if (log_on())
        fprintf(stderr, "[CHAT] line %u from %08X, %d bytes%s: %s\n", seq, id, len - LINE_HEAD,
                data[3] & TO_TEAM ? " to his team" : "", what);
    return;
broken:
    AcquireSRWLockExclusive(&s_lock);
    s_n.broken++;
    ReleaseSRWLockExclusive(&s_lock);
    if (log_on())
        fprintf(stderr, "[CHAT] %d bytes from %08X that no copy sends: dropped\n", len, id);
}

/* ==== the key (the window's thread) ==== */

int text_chat_key(int vk)
{
    const int mode = controls_mode();
    int i, n;
    if (!s_where || GetTickCount() - (DWORD)s_frame_at > FRESH_MS)
        return 0;
    if (vk == VK_RETURN && s_enter)
        return 1;
    if (!controls_keys_pressed(CONTROLS_MP, controls_mp_keys(CONTROLS_MPK_CHAT), vk))
        return 0;
    /* A key the game's menus use stays theirs there (somebody who picks Enter still gets Ready in the lobby). */
    if (mode == CONTROLS_MENU || mode == CONTROLS_MENU_GAME)
        for (i = 0, n = controls_count(mode); i < n; i++)
            if (controls_key(mode, i) == vk)
                return 0;
    return 1;
}

int text_chat_up(void)
{
    TextChatLine one;
    return s_where && !s_quiet && text_chat_lines(&one, 1, TEXT_CHAT_SHOW_S) > 0;
}

/* ==== the console ==== */

void text_chat_stats(char *out, size_t n)
{
    AcquireSRWLockExclusive(&s_lock);
    snprintf(out, n, "written %u, on their way %d, sent again %u, arrived %u, given up %u; shown %u, twice %u, too many %u, "
             "broken %u, other team %u, muted %u, switched off %u", s_n.sent, s_nout, s_n.again, s_n.arrived, s_n.gave_up,
             s_n.shown, s_n.twice, s_n.rate, s_n.broken, s_n.other_team, s_n.muted, s_n.off);
    ReleaseSRWLockExclusive(&s_lock);
}

int text_chat_forge(const char *what)
{
    static const char *const words[] = { "flood", "long", "broken", "control", "team", "length", "format" };
    const int n = (int8_t)MEM8(MACHINE_COUNT);
    uint8_t b[LINE_HEAD + 1100];
    char text[1100];
    int w, i, k, len, sent = 0;

    for (w = 0; w < 7 && _stricmp(what, words[w]); w++)
        ;
    if (w == 7)
        return -1;
    for (i = 0; i < (w == 0 ? 200 : 1); i++) {
        uint32_t seq;
        AcquireSRWLockExclusive(&s_lock);
        seq = ++s_seq;
        ReleaseSRWLockExclusive(&s_lock);
        switch (w) {
        case 0: snprintf(text, sizeof text, "flood %d", i); break;
        case 1: memset(text, 'W', 1000); text[1000] = 0; break;
        case 2: strcpy_s(text, sizeof text, "broken \xC3( \xED\xA0\x80 \xF8\x88 \xE2\x82"); break;
        case 3: strcpy_s(text, sizeof text, "con\x01trol\r\n\x1B[31m \xE2\x80\xAEright to left\xE2\x80\x8B a\xCC\x81\xCC\x81\xCC\x81"); break;
        case 4: strcpy_s(text, sizeof text, "a team line for everyone"); break;
        case 5: strcpy_s(text, sizeof text, "short"); break;
        default: strcpy_s(text, sizeof text, "%s%n%x {B} {bat_key} <b> \xC2\xA7r $1 100% ##x"); break;
        }
        len = put_line(b, seq, w == 4, text, (int)strlen(text));
        if (w == 5)
            b[8] = 0xFF;                /* says 255 bytes, 5 came */
        for (k = 0; k < n && k < 15; k++)
            sent += net_xnet_send_chat(net_xnet_machine_id(MACHINES + 0xA50u * (uint32_t)k), b, len) > 0;
    }
    return sent;
}
