/* Online play in the game's own menus (to-do 66, the user's flow 2026-12-03 / answers 2026-12-02;
 * plan docs/research/mp/66-online-menus-plan.md). Only while System Link is on (net_system_link()).
 *
 * Names (plan section 1): the multiplayer Welcome menu's "System Link" item, the System Link menu's
 * title and its "Join Game" / "Create" items read Online / Join / Host. The game has those words in
 * all six languages already (Menus keys XBLTEXT_MAINMENU_ONLINE 0x1AC, XBLTEXT_AFRIEND_Join 0x1C1,
 * FT_Misc_Host 0x2FB), so no text of ours: the menus copy their words from the text table
 * [0x00849800] (one pointer a key, built at boot in the player's language) by key, and we point the
 * old keys' entries at the new words: 0xC8 (Welcome item) and 0x118 (menu title, the Join page's
 * band) <- 0x1AC, 0x11A <- 0x1C1, 0x119 <- 0x2FB. The item tables keep their keys, so the Welcome
 * menu's Xbox Live cut (sub_00236030_enter checks 0xC9 / 0xC8) is unchanged.
 *
 * Join by room code or address (plan sections 2-3; the user: Join "allows you to enter room code";
 * joins straight away, 2026-12-02): on the Join page (state 0x10, no session) X, the game's "Create"
 * plate, reads "Enter Code" and opens our keypad page (online_overlay.cpp: a phone layout with . and -,
 * the user 2026-12-02, replacing the game's New Profile keyboard of the first build). What it enters
 * reaches the game thread (online_menus_code_entered) and is read with room_join_parse(); the
 * network's search then also goes to that address (net_xnet_join_set); once the host there has
 * answered (net_xnet_join_host), its row in the found table (the XNADDR's abEnet holds 02 4B + its
 * id) is selected and A pressed for the player, so the game's own join runs. The page's title
 * ("No matches found" otherwise) says what is going on: looking, not found after 10 s, refused.
 */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>                     /* getenv: without it C takes it for an int and cuts the
                                           64-bit pointer (a crash at boot, 2026-12-02) */
#include <string.h>
#ifndef _WIN32
#include <intrin.h>                     /* _InterlockedExchange (src/compat/posix) */
#include "game_window_posix.h"          /* the clipboard and the window's focus (to-do 390) */
#endif

#include "recomp_types.h"
#include "menu_page.h"
#include "net_xnet.h"
#include "room_code.h"
#include "ui_text.h"
#include "online_menus.h"
#include "online_dumbots.h"
#include "quick_options.h"
#include "aim_assist.h"                 /* to-do 378: Allow Aim Assist, the lobby's X panel line */
#include "net_rules.h"                  /* to-dos 404 / 405: Allow MP Unlocks, Debug */
#include "settings.h"                   /* settings_debug_launch: the Debug row only for a --debug host */

#define TEXT_TABLE    0x00849800u       /* -> one guest pointer per text key */
#define MP_STATE      0x00849B84u       /* the multiplayer front end's state */
#define ST_WELCOME    0x00u
#define ST_ONLINE     0x0Fu             /* the System Link (Online) menu */
#define ST_JOIN       0x10u             /* the Join page, then the lobby */
#define SESSION       0x00863D08u       /* 0 none, 1 joining, 2 lobby, 3 match, 4 leaving, 5 Create */
#define MENU_BITS     0x00776238u       /* this frame's menu presses (+ 0x0077623C, 0x00776240) */
#define BIT_A         0x10u
#define BIT_B         0x20u
#define BIT_X         0x1000u
#define FOUND_ROWS    0x00863D40u       /* 12 rows of 0x68: +0x0C host name, +0x44 host XNADDR */
#define FOUND_ROW     0x68u
#define FOUND_SEL     0x00862C58u       /* the selected row (byte) */
#define GAME_LANGUAGE 0x007FA1DCu       /* 0/1 English, 2 ja, 3 de, 4 fr, 5 es, 6 it */
#define KEY_HOST      0x005F887Cu       /* L"XBLTEXT_HOST": the Join page's X plate ("Create") */
#define RET_PLATE     0x0020151Eu       /* the plate's text look-up returns here */
#define FIND_MS       10000u            /* no answer from the address in this long: not found */
#define GAME_TYPE_ADDR 0x00863D04u      /* 1 local, 2 System Link, 3 Live (GAME_TYPE below) */
#define HOST_FLAG_ADDR 0x00862C5Cu      /* this copy hosts the session (HOST_FLAG below) */

static const struct { uint16_t to, from; } k_names[] = {
    { 0x0C8, 0x1AC },                   /* Welcome "System Link" -> "Online" */
    { 0x118, 0x1AC },                   /* the System Link menu's title / Join page band */
    { 0x11A, 0x1C1 },                   /* "Join Game" -> "Join" */
    { 0x119, 0x2FB },                   /* "Create" -> "Host" */
};

/* Our words, translated in lang\*.txt (check_lang.py finds the N_). */
enum { W_ENTER_CODE, W_BOX_TITLE, W_LOOKING, W_NOT_FOUND, W_BAD, W_ROOM, W_VERSION,
       W_COPY_CODE, W_COPIED, W_ROOM_CODE, W_NO_ANSWER, W_GAMEMODE, W_MAP, W_KICKED, W_SWAP_VICTORY,
       W_QUICK_OPTIONS, W_ALLOW_AIM, W_AIM_LINE, W_NEED_CODE, W_BLOCKED, W_ALLOW_UNLOCKS, W_DEBUG, W_DEBUG_NONE,
       W_DEBUG_HOST, W_DEBUG_ALL, W_COUNT };
static const char *const k_words[W_COUNT] = {
    N_("Enter Code"),
    N_("Room code or address"),
    N_("Looking for the game..."),
    N_("No game found at that code"),
    N_("That is not a room code or an address"),
    N_("That game has another room code"),
    N_("That game runs another version"),
    N_("Copy Room Code"),
    N_("Copied"),
    N_("Room code"),
    N_("No answer yet: send the host your reply code"),
    N_("Gamemode"),                     /* to-do 363: X Configure's row in Team Deathmatch's place */
    N_("Map"),                          /* ... its value for the map's own game */
    N_("The host lowered the player limit"),   /* to-do 362: a player put out of the lobby */
    N_("Swap After Victory"),           /* the game's "Swap After VC" (Configure, the map list's Details) */
    N_("Quick Options"),                /* to-do 376: the multiplayer pause's "Controller" */
    N_("Allow Aim Assist"),             /* to-do 378: the host's X Configure row */
    N_("Aim Assist"),                   /* to-do 378: the lobby's X panel line (the host's choice) */
    N_("That game needs its room code"),   /* to-do 381: an address with no code, from outside its network */
    N_("That game has blocked this connection"),   /* to-do 385: put out for that session (or a player on this
                                                      internet connection was); no apostrophe: the band's font has
                                                      none ("game's" showed "game s") */
    N_("Allow MP Unlocks"),             /* to-do 404: the host's X Configure row */
    N_("Debug"),                        /* to-do 405: the host's X Configure row (a --debug host) */
    N_("None"),                         /* ... its values: nobody, */
    N_("Host"),                         /* ... the host's own game, */
    N_("All"),                          /* ... every player's */
};

#define WORD_UNITS 96u                  /* wide characters a word may take, with its end */
#define OFF_WORDS  128u
#define OFF_TDM    (OFF_WORDS + 2u * WORD_UNITS * W_COUNT)  /* the game's "Team Deathmatch", copied */
#define OFF_GM     (OFF_TDM + 2u * WORD_UNITS)              /* our Gamemode picker (0x1C bytes) */
#define OFF_REF    (OFF_GM + 0x20u)                         /* "Special Ordnance" (the Details panel's widest) */
#define OFF_MEAS   (OFF_REF + 2u * 32u)                     /* the measure's width and height */
#define OFF_AA_OBJ (OFF_MEAS + 8u)                          /* to-do 378: Allow Aim Assist's checkbox (0x10) */
#define OFF_AA_ROW (OFF_AA_OBJ + 0x10u)                     /* ... its row {object, key, callback, flags} */
#define OFF_AA_KEY (OFF_AA_ROW + 0x10u)                     /* ... its key: a wide string no game text has */
#define OFF_AA_VAL (OFF_AA_KEY + 0x40u)                     /* ... the checkbox's byte */
#define OFF_AA_AT  (OFF_AA_VAL + 4u)                        /* the X panel line's place (x, y) */
#define OFF_MU_OBJ (OFF_AA_AT + 8u)                         /* to-do 404: Allow MP Unlocks' checkbox (0x10) */
#define OFF_MU_ROW (OFF_MU_OBJ + 0x10u)                     /* ... its row */
#define OFF_MU_KEY (OFF_MU_ROW + 0x10u)                     /* ... its key */
#define OFF_MU_VAL (OFF_MU_KEY + 0x40u)                     /* ... the checkbox's byte */
#define OFF_DB_OBJ (OFF_MU_VAL + 4u)                        /* to-do 405: Debug's picker (0x1C) */
#define OFF_DB_ROW (OFF_DB_OBJ + 0x20u)                     /* ... its row */
#define OFF_DB_KEY (OFF_DB_ROW + 0x10u)                     /* ... its key */
#define OFF_DB_VAL (OFF_DB_KEY + 0x40u)                     /* ... the picker's byte (NET_DEBUG_*) */
#define OFF_GS_ROW (OFF_DB_VAL + 4u)                        /* to-do 424: solo Dumbots' Gamemode row */
#define OFF_GS_VAL (OFF_GS_ROW + 0x10u)                     /* ... its picker's byte (1 = Team Deathmatch) */
#define BLOCK      (OFF_GS_VAL + 4u)

static uint32_t s_block;                /* our guest block (the game's allocator) */
static int s_word_lang[W_COUNT];        /* the language each word was last written in (+1) */
static int s_join_on;                   /* a code's address is being looked for / joined */
static DWORD s_join_at;                 /* when it was entered */
static int s_pressed;                   /* A pressed for its row (once) */
static int s_status = -1;               /* the band's word (W_...), -1 none */
static uint32_t s_last_state = 0xFFFFFFFFu;
static char s_code[ROOM_CODE_MAX_LEN];  /* the room code this player joined with ("" = none) */
static DWORD s_copied_at;               /* when Copy Room Code last copied */
/* The reply code (to-do 66; docs/research/mp/66-reply-code-plan.md): the joiner's shows on the Join
 * page once the host has not answered for REPLY_AFTER_MS; the host's paste and how it went. */
#define REPLY_AFTER_MS   3000u
#define REPLY_FIND_MS    180000u        /* with a reply code up, "not found" only after 3 minutes */
#define REPLY_MSG_MS     6000u          /* a wrong paste's line stays this long */
static int s_reply_on;                  /* the joiner's reply code is up */
static DWORD s_reply_copied_at;
static int s_paste_result = -1;         /* NET_REPLY_TAKEN etc. of the host's last paste, -1 none */
static DWORD s_paste_at;
static void lobby_frame(void);
static void kick_frame(void);
static void join_reply_frame(void);
static void clip_set(const char *text);

/* Guest addresses we may read as a table: not null. The game's heap sits high in its address space
 * (the text table at 0x740CD8D0 live), so no upper bound but the runtime's. */
static int guest_ok(uint32_t a)
{
    return a >= 0x00010000u && a < 0x84000000u;
}

/* ---- calls into the game (its registers kept) ------------------------------------------------- */

typedef struct { uint32_t eax, ecx, edx, ebx, esi, edi, ebp, esp; } GRegs;

static void g_save(GRegs *r)
{
    r->eax = g_eax; r->ecx = g_ecx; r->edx = g_edx; r->ebx = g_ebx;
    r->esi = g_esi; r->edi = g_edi; r->ebp = g_ebp; r->esp = g_esp;
}

static void g_restore(const GRegs *r)
{
    g_eax = r->eax; g_ecx = r->ecx; g_edx = r->edx; g_ebx = r->ebx;
    g_esi = r->esi; g_edi = r->edi; g_ebp = r->ebp; g_esp = r->esp;
}

static void g_push(uint32_t v)
{
    g_esp -= 4;
    MEM32(g_esp) = v;
}

extern void sub_0024EDF0(void);         /* the game's malloc (cdecl size) */

static uint32_t block(void)
{
    GRegs r;
    if (s_block)
        return s_block;
    g_save(&r);
    g_push(BLOCK);
    g_push(0);                          /* return address */
    sub_0024EDF0();
    s_block = guest_ok(g_eax) ? g_eax : 0;
    g_restore(&r);
    if (s_block) {
        static const char key[] = "RECOMP_ALLOW_AIM_ASSIST", key_mu[] = "RECOMP_ALLOW_MP_UNLOCKS",
                          key_db[] = "RECOMP_HOST_DEBUG";
        uint32_t i;
        memset((void *)XBOX_PTR(s_block), 0, BLOCK);
        for (i = 0; key[i]; i++)
            MEM16(s_block + OFF_AA_KEY + 2u * i) = (uint16_t)key[i];
        for (i = 0; key_mu[i]; i++)
            MEM16(s_block + OFF_MU_KEY + 2u * i) = (uint16_t)key_mu[i];
        for (i = 0; key_db[i]; i++)
            MEM16(s_block + OFF_DB_KEY + 2u * i) = (uint16_t)key_db[i];
    }
    fprintf(stderr, "[ONLINE] our block %08X\n", s_block);
    return s_block;
}

/* ---- words ------------------------------------------------------------------------------------ */

/* UTF-8 to guest UTF-16 at dst, at most max units with the end. */
static void put_wide(uint32_t dst, const char *s, uint32_t max)
{
    const unsigned char *p = (const unsigned char *)s;
    uint32_t n = 0;
    while (*p && n + 1 < max) {
        unsigned c = *p++, more = 0;
        if (c >= 0xF0) { c &= 0x07; more = 3; }
        else if (c >= 0xE0) { c &= 0x0F; more = 2; }
        else if (c >= 0xC0) { c &= 0x1F; more = 1; }
        for (; more && (*p & 0xC0) == 0x80; more--)
            c = (c << 6) | (*p++ & 0x3Fu);
        MEM16(dst + 2u * n++) = (uint16_t)(c > 0xFFFF ? '?' : c);
    }
    MEM16(dst + 2u * n) = 0;
}

/* Our word w in the game's language, as a guest wide string; 0 = no block yet. */
static uint32_t word(int w)
{
    static const char *const codes[7] = { "", "", "ja", "de", "fr", "es", "it" };
    uint32_t lang = MEM32(GAME_LANGUAGE), at;
    if (w < 0 || w >= W_COUNT || !block())
        return 0;
    at = s_block + OFF_WORDS + 2u * WORD_UNITS * (uint32_t)w;
    if (s_word_lang[w] != (int)lang + 1) {
        put_wide(at, ui_text_in(lang < 7 ? codes[lang] : "", k_words[w]), WORD_UNITS);
        s_word_lang[w] = (int)lang + 1;
    }
    return at;
}

/* ---- names ------------------------------------------------------------------------------------ */

static void names_frame(void)
{
    uint32_t t = MEM32(TEXT_TABLE);
    unsigned i;
    if (!guest_ok(t))
        return;
    for (i = 0; i < sizeof k_names / sizeof k_names[0]; i++) {
        uint32_t from = MEM32(t + 4u * k_names[i].from);
        if (guest_ok(from) && MEM32(t + 4u * k_names[i].to) != from)
            MEM32(t + 4u * k_names[i].to) = from;
    }
}

/* ---- the code (entered on the keypad page, online_overlay.cpp) -------------------------------- */

/* The keypad page (overlay thread) hands what was entered to the game thread here. */
static SRWLOCK s_entry_lock = SRWLOCK_INIT;
static char s_entry[64];
static volatile long s_entry_ready;

void online_menus_code_entered(const char *text)
{
    AcquireSRWLockExclusive(&s_entry_lock);
    strncpy_s(s_entry, sizeof s_entry, text ? text : "", _TRUNCATE);
    ReleaseSRWLockExclusive(&s_entry_lock);
    _InterlockedExchange(&s_entry_ready, 1);
}

int online_menus_code_char(uint32_t c)
{
    return (c >= '0' && c <= '9') || c == '.' || c == ':' || c == '-';
}

/* Game thread: what the keypad entered (a room code or a.b.c.d[:port]). */
static void entry_frame(void)
{
    char text[64];
    uint32_t ip, key;
    uint16_t port;
    const char *why = "";
    if (!_InterlockedExchange(&s_entry_ready, 0))
        return;
    AcquireSRWLockExclusive(&s_entry_lock);
    strncpy_s(text, sizeof text, s_entry, _TRUNCATE);
    ReleaseSRWLockExclusive(&s_entry_lock);
    if (!text[0]) {
        fprintf(stderr, "[ONLINE] keypad: nothing entered\n");
    } else if (room_join_parse(text, &ip, &port, &key, &why) != 0) {
        fprintf(stderr, "[ONLINE] keypad: not a code or an address (%s)\n", why);
        s_status = W_BAD;
        s_join_on = 0;
        net_xnet_join_clear();
    } else {
        fprintf(stderr, "[ONLINE] keypad: a %s; looking for the game\n",
                key ? "room code" : "plain address");
        net_xnet_join_set(ip, port, key);
        s_reply_on = 0;
        s_code[0] = 0;
        if (key)                        /* a code (never a plain address) is shown and copied later */
            room_code_make(ip, port, key, s_code, sizeof s_code);
        s_join_on = 1;
        s_join_at = GetTickCount();
        s_pressed = 0;
        s_status = W_LOOKING;
    }
    fflush(stderr);
}

/* ---- the Join page ---------------------------------------------------------------------------- */

/* The found row whose host is our peer id (the XNADDR's abEnet 02 4B id); -1 none. */
static int row_of(uint32_t id)
{
    int i;
    for (i = 0; i < 12; i++) {
        uint32_t row = FOUND_ROWS + FOUND_ROW * (uint32_t)i, xn = row + 0x44u;
        if (MEM8(row + 0x0Cu) && MEM8(xn + 10u) == 0x02 && MEM8(xn + 11u) == 0x4B
            && MEM32(xn + 12u) == id)
            return i;
    }
    return -1;
}

static void join_frame(uint32_t session)
{
    uint32_t host;
    int row, refused;

    if (session == 0 && (MEM32(MENU_BITS) & BIT_X)) {
        MEM32(MENU_BITS) &= ~BIT_X;     /* no Create: Host is in the Online menu */
        if (!online_keypad_open())
            fprintf(stderr, "[ONLINE] the keypad could not open (another menu of ours is up)\n");
        return;
    }
    if (!s_join_on || session != 0)
        return;
    refused = net_xnet_join_refused();
    if (refused) {
        s_status = refused == 2 ? W_VERSION : refused == 5 ? W_NEED_CODE : refused == 6 ? W_BLOCKED : W_ROOM;
        s_join_on = 0;
        fprintf(stderr, "[ONLINE] the host refused us (%d)\n", refused);
        return;
    }
    host = net_xnet_join_host();
    row = host ? row_of(host) : -1;
    if (row >= 0 && !s_pressed) {
        MEM8(FOUND_SEL) = (uint8_t)row;
        MEM32(MENU_BITS) |= BIT_A;      /* the game's own join, for the player */
        s_pressed = 1;
        fprintf(stderr, "[ONLINE] the host's game is row %d: joining\n", row);
        return;
    }
    /* No answer for a while: the host's router may have let nothing in (no port opened). The reply
     * code (this side's outside address, as STUN saw the game's port) goes up; the host pastes it and
     * its keepalives open its side, so the search here gets through (the user 2026-12-03: "Start
     * with reply code first as an alternative"). The search keeps going meanwhile. */
    if (!s_pressed && !host && !s_reply_on && GetTickCount() - s_join_at > REPLY_AFTER_MS
        && (s_status == W_LOOKING || s_status == W_NOT_FOUND)) {
        char code[ROOM_CODE_MAX_LEN];
        if (net_xnet_reply_code(code, sizeof code)) {
            s_reply_on = 1;
            s_status = W_NO_ANSWER;
            fprintf(stderr, "[ONLINE] no answer in %u s: the reply code shows\n", REPLY_AFTER_MS / 1000u);
        }
    }
    if (!s_pressed && GetTickCount() - s_join_at > (s_reply_on ? REPLY_FIND_MS : FIND_MS)
        && (s_status == W_LOOKING || s_status == W_NO_ANSWER)) {
        s_status = W_NOT_FOUND;
        fprintf(stderr, "[ONLINE] no answer from that address in %u s\n",
                (s_reply_on ? REPLY_FIND_MS : FIND_MS) / 1000u);
    }
    if (s_reply_on)
        join_reply_frame();
}

/* To-do 372 (the user, 2026-12-05 night): a host who cancels the match before it starts ("back out to the main
 * menu/cancel the match") lands on the online join screen; "Can we make it so it instead bring you to the
 * Join/Host screen?" A joiner who backs out stays on the Join page (the user's answer 5). The lobby (state 0x10,
 * session 2) ends in sl_play_state (0x0023A6C0): the session goes to 4 / 0 and the state stays 0x10, the Join page.
 * For a copy that hosted that session our dispatcher wrapper presses the Join page's B for the player until the
 * state is the Online menu (0x0F): the game's own way back, its panes and clean-up (0x0023A6C0's B branch). The
 * press is held while the game's 0.5 s menu guard (0x0087B37C) runs out. RECOMP_HOST_BACK_ONLINE=0: as before. */
#define HOST_BACK_MS  3000u
static int s_hosted;                    /* this copy hosted the lobby it was in */
static DWORD s_host_back_at;            /* the session ended: B held since then (0 none) */

static void host_back_frame(uint32_t state, uint32_t session)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_HOST_BACK_ONLINE");
        on = !(e && *e == '0');
    }
    if (state != ST_JOIN) {
        if (s_host_back_at && state == ST_ONLINE)
            fprintf(stderr, "[ONLINE] the host left its lobby: back on the Online menu (Join / Host) after %u ms\n",
                    (unsigned)(GetTickCount() - s_host_back_at));
        s_hosted = 0;
        s_host_back_at = 0;
        return;
    }
    if (session == 2u || session == 3u) {
        s_hosted = MEM32(GAME_TYPE_ADDR) == 2u && MEM8(HOST_FLAG_ADDR) != 0;
        s_host_back_at = 0;
        return;
    }
    if (!on || !s_hosted || session != 0u)
        return;
    if (!s_host_back_at) {
        s_host_back_at = GetTickCount();
        fprintf(stderr, "[ONLINE] the host left its lobby: Back pressed for the player (to Join / Host)\n");
        fflush(stderr);
    }
    if (GetTickCount() - s_host_back_at > HOST_BACK_MS) {
        fprintf(stderr, "[ONLINE] the host's Back did not reach the Online menu in %u ms: left on the Join page\n",
                HOST_BACK_MS);
        s_hosted = 0;
        s_host_back_at = 0;
        return;
    }
    MEM32(MENU_BITS) |= BIT_B;
}

void online_menus_frame(void)
{
    static int said;
    uint32_t state, session;
    if (!net_system_link())
        return;
    if (!said) {
        const char *e = getenv("RECOMP_ONLINE_NOCLIP");
        char buf[8] = "";
        said = 1;
#ifdef _WIN32
        GetEnvironmentVariableA("RECOMP_ONLINE_NOCLIP", buf, sizeof buf);
#endif
        fprintf(stderr, "[ONLINE] multiplayer menus; Copy Room Code %s (getenv %s, Win32 %s)\n",
                e && *e == '1' ? "leaves the clipboard alone (test switch)" : "uses the clipboard",
                e ? e : "-", buf[0] ? buf : "-");
        fflush(stderr);
    }
    names_frame();
    kick_frame();                       /* to-do 362: players over a lowered Max# Players leave */
    /* to-do 378: hosting, the host's Allow Aim Assist from its profile; out of a session, the heard one forgotten */
    aim_assist_session_frame(MEM8(HOST_FLAG_ADDR) && MEM32(GAME_TYPE_ADDR) == 2u && MEM32(SESSION) != 0u,
                             MEM32(SESSION) != 0u);
    /* to-dos 404 / 405: the host's Allow MP Unlocks and Debug the same way */
    net_rules_session_frame(MEM8(HOST_FLAG_ADDR) && MEM32(GAME_TYPE_ADDR) == 2u && MEM32(SESSION) != 0u,
                            MEM32(SESSION) != 0u);
    state = MEM32(MP_STATE);
    session = MEM32(SESSION);
    if (state != s_last_state) {
        if (state == ST_ONLINE || state == ST_WELCOME) {
            if (s_join_on || s_status >= 0)
                fprintf(stderr, "[ONLINE] left the Join page: the code's address forgotten\n");
            s_join_on = 0;
            s_status = -1;
            s_code[0] = 0;
            net_xnet_join_clear();
        }
        s_last_state = state;
    }
    host_back_frame(state, session);
    if (state == ST_JOIN) {
        entry_frame();
        join_frame(session);
    }
    if (state == ST_JOIN && session == 2u)
        lobby_frame();
}

/* The Join page's title says "No matches found" (key 0x223) while no game is listed: while a code is
 * looked for, it says what is going on instead (the table entry points at our word; put back after). */
#define KEY_NO_MATCHES 0x223u
static uint32_t s_nomatch_orig;         /* the game's own entry, while ours is in */

static void status_title(void)
{
    uint32_t t = MEM32(TEXT_TABLE), at, w = 0;
    if (!guest_ok(t))
        return;
    at = t + 4u * KEY_NO_MATCHES;
    if (s_status >= 0 && MEM32(MP_STATE) == ST_JOIN && MEM32(SESSION) == 0)
        w = word(s_status);
    if (w) {
        if (!s_nomatch_orig)
            s_nomatch_orig = MEM32(at);
        MEM32(at) = w;
    } else if (s_nomatch_orig) {
        MEM32(at) = s_nomatch_orig;
        s_nomatch_orig = 0;
    }
}

void online_menus_after(void)
{
    if (net_system_link())
        status_title();
}

/* ---- the room code in the pause menu (slice 4) ------------------------------------------------ */

#define PAUSE_BAND    0x0084C318u       /* the pause cylinder's top band text (64 wide characters) */
#define PAUSE_REFRESH 0x00849930u
#define KEY_PT_LIVE   0x005F74CCu       /* L"PT_XBOXLIVE": the pause list's item 2 */
#define KEY_PT_CONTROLLER 0x005F74B0u   /* L"PT_CONTROLLER": item 3 (to-do 376: Quick Options) */
#define RET_PAUSE_TXT 0x0020C2A7u       /* the pause list's item words are looked up from here */
#define COPIED_MS     2000u

/* This game's room code: the host's (router / STUN answered), else the one this player joined with. */
static int current_code(char *out, size_t n)
{
    const char *why = "";
    if (!net_system_link())
        return 0;
    if (net_xnet_room_code(out, n, &why))
        return 1;
    if (s_code[0] && MEM32(SESSION) >= 2u && MEM32(SESSION) <= 3u) {
        strncpy_s(out, n, s_code, _TRUNCATE);
        return 1;
    }
    return 0;
}

static void clip_set(const char *text)
{
    size_t len = strlen(text) + 1;
    const char *e = getenv("RECOMP_ONLINE_NOCLIP");     /* test copies: the PC's clipboard is the user's */
#ifdef _WIN32
    HGLOBAL h;
#endif
    if (e && *e == '1') {
        fprintf(stderr, "[ONLINE] clipboard left alone (RECOMP_ONLINE_NOCLIP): %u characters\n",
                (unsigned)(len - 1));
        return;
    }
#ifdef _WIN32
    if (!OpenClipboard(NULL))
        return;
    EmptyClipboard();
    h = GlobalAlloc(GMEM_MOVEABLE, len);
    if (h) {
        memcpy(GlobalLock(h), text, len);
        GlobalUnlock(h);
        if (!SetClipboardData(CF_TEXT, h))
            GlobalFree(h);
    }
    CloseClipboard();
#else
    xbox_FramebufferWindowSetClipboard(text);
#endif
}

/* The pause menu is being drawn (sub_0020C200 from 0x001F8DA8): 1 = show item 2 as Copy Room Code
 * (a code exists), and the top band says "Room code: ...". */
int online_menus_pause_item(void)
{
    char code[ROOM_CODE_MAX_LEN];
    uint32_t w, i;
    if (!current_code(code, sizeof code) || !(w = word(W_ROOM_CODE)))
        return 0;
    {
        uint16_t want[64];
        uint32_t k = 0, j;
        for (i = 0; MEM16(w + 2u * i) && k < 30; i++)     /* the word as the game's wide text */
            want[k++] = MEM16(w + 2u * i);
        want[k++] = ':';
        want[k++] = ' ';
        for (j = 0; code[j] && k < 62; j++)
            want[k++] = (uint16_t)code[j];
        want[k] = 0;
        for (j = 0; j <= k; j++)
            if (MEM16(PAUSE_BAND + 2u * j) != want[j])
                break;
        if (j <= k) {                   /* only when the band holds something else */
            for (j = 0; j <= k; j++)
                MEM16(PAUSE_BAND + 2u * j) = want[j];
            MEM8(PAUSE_REFRESH) = 1;
        }
    }
    return 1;
}

/* A on item 2 (sub_0026AB20 called from 0x001F8E17): 1 = the code went to the clipboard. */
int online_menus_pause_copy(void)
{
    char code[ROOM_CODE_MAX_LEN];
    if (!current_code(code, sizeof code))
        return 0;
    clip_set(code);
    s_copied_at = GetTickCount();
    /* No menu sound: 0x002431E0 is the front end's and crashed a match's pause (2026-12-02,
     * _work\mp6\pause1: fault inside it, called from here); the item's word says "Copied". */
    fprintf(stderr, "[ONLINE] room code copied to the clipboard (pause)\n");
    fflush(stderr);
    return 1;
}

static uint32_t gamemode_text(uint32_t ret, uint32_t key, uint32_t game_text);
static uint32_t allow_aim_text(uint32_t ret, uint32_t key);     /* to-do 378 */
static uint32_t kicked_text(uint32_t key);

/* The user (2026-12-05, through a side chat): "Can we change this to read "Swap After Victory" instead?": the
 * game's "Swap After VC" (key FT_Adv_VictorySwap 0x005F7FE4, text index 0x13A; abbreviated in every language but
 * German: "Inv. ap. vict.", "Camb. tras VC", "Inv. dopo VT") is looked up by its key both for X Configure's row
 * (0x00245FAD) and the map list's Details panel (its line draw 0x002018F0 looks it up at 0x00201955): our words in
 * every mode. The panel's line has room for the game's widest English label ("Special Ordnance") before its
 * checkbox; longer words would run under it, so for that line the letters are narrowed (the text scale
 * [0x0080765C], measured with the game's own 0x003D4F60) and the scale put back after its draw (0x003D3E60's
 * return 0x002019E1: online_menus_panel_label_drawn). RECOMP_SWAP_AFTER_VICTORY=0: the game's words. */
#define KEY_VICTORY_SWAP 0x005F7FE4u
#define RET_PANEL_LABEL  0x00201955u
#define TEXT_SCALE_X     0x0080765Cu

extern void sub_003D4F60(void);         /* a text's size at the current scale (eax = text; cdecl max, &w, &h, tail) */
static float s_panel_keep;
static int s_panel_squeezed;

static float measure(uint32_t text)
{
    GRegs r;
    float w;
    const uint32_t m = s_block + OFF_MEAS;
    MEMF(m) = 0.0f;
    MEMF(m + 4u) = 0.0f;
    g_save(&r);
    g_eax = text;
    g_push(0x005F59F0u);                /* as the panel's own call */
    g_push(m + 4u);
    g_push(m);
    g_push(0x7FFFFFFFu);
    g_push(0);                          /* return address */
    sub_003D4F60();
    w = MEMF(m);
    g_restore(&r);
    return w;
}

static uint32_t swap_victory_text(uint32_t ret, uint32_t key)
{
    static int on = -1;
    uint32_t t;
    if (key != KEY_VICTORY_SWAP)
        return 0;
    if (on < 0) {
        const char *e = getenv("RECOMP_SWAP_AFTER_VICTORY");
        on = !(e && *e == '0');
    }
    if (!on || !(t = word(W_SWAP_VICTORY)))
        return 0;
    if (ret == RET_PANEL_LABEL && !s_panel_squeezed) {
        /* The measure comes out short of the drawn line (English: 8 % over the room by it, 22 % on screen;
         * the letters' spacing doesn't shrink with the scale), so its width counts k times. */
        static int logged;
        static float k = 0.0f;
        float wr, wt, r = 1.0f;
        if (k <= 0.0f) {
            const char *e = getenv("RECOMP_PANEL_SQUEEZE_K");
            k = e && *e ? (float)atof(e) : 1.35f;
            if (k < 1.0f || k > 3.0f)
                k = 1.35f;
        }
        if (!MEM16(s_block + OFF_REF))
            put_wide(s_block + OFF_REF, "Special Ordnance", 32u);
        wr = measure(s_block + OFF_REF) * 0.98f;
        wt = measure(t) * k;
        if (wt > 0.0f && wr > 0.0f && wt > wr) {
            r = wr / wt;
            s_panel_keep = MEMF(TEXT_SCALE_X);
            MEMF(TEXT_SCALE_X) = s_panel_keep * r;
            s_panel_squeezed = 1;
        }
        if (!logged) {
            logged = 1;
            fprintf(stderr, "[ONLINE] Details panel: \"Swap After Victory\" %.1f wide (x %.2f), room %.1f: %s %.2f\n",
                    (double)wt, (double)k, (double)wr, s_panel_squeezed ? "letters narrowed to" : "fits,", (double)r);
        }
    }
    return t;
}

/* sub_003D3E60 drew the Details panel's line (return 0x002019E1): the text scale back. */
void online_menus_panel_label_drawn(void)
{
    if (s_panel_squeezed) {
        MEMF(TEXT_SCALE_X) = s_panel_keep;
        s_panel_squeezed = 0;
    }
}

uint32_t online_menus_text(uint32_t ret, uint32_t key, uint32_t game_text)
{
    uint32_t t;
    if ((t = swap_victory_text(ret, key)) != 0)
        return t;
    if ((t = gamemode_text(ret, key, game_text)) != 0 || (t = kicked_text(key)) != 0
        || (t = online_dumbots_label(ret, key)) != 0 || (t = allow_aim_text(ret, key)) != 0)
        return t;
    if (ret == RET_PLATE && key == KEY_HOST && net_system_link() && MEM32(MP_STATE) == ST_JOIN)
        return word(W_ENTER_CODE);
    if (ret == RET_PAUSE_TXT && key == KEY_PT_LIVE && net_system_link())
        return word(GetTickCount() - s_copied_at < COPIED_MS ? W_COPIED : W_COPY_CODE);
    if (ret == RET_PAUSE_TXT && key == KEY_PT_CONTROLLER && quick_options_on())
        return word(W_QUICK_OPTIONS);   /* to-do 376: the pause's "Controller" reads "Quick Options" */
    return 0;
}

/* ---- the lobby and Configure (slices 3 and 5) ------------------------------------------------- */

#define BRIEF_MOVIE   0x00849C4Cu       /* the Mission Brief movie plays: the roster is not drawn */
#define PAD_REC       0x008470FCu       /* -> the pad's record: +8 pressed this frame (Back 0x20) */

static volatile DWORD s_roster_at;      /* GetTickCount when the roster was last drawn */

void online_menus_roster_drawn(void)
{
    if (!s_roster_at) {
        fprintf(stderr, "[ONLINE] the lobby roster is drawn (first time)\n");
        fflush(stderr);
    }
    s_roster_at = GetTickCount();
}

int online_menus_lobby_code(char *out, size_t n, int *copied)
{
    static int why_last = -1;
    int why = !net_system_link() ? 1 : GetTickCount() - s_roster_at > 150u ? 2
            : MEM32(MP_STATE) != ST_JOIN ? 3 : MEM32(SESSION) != 2u ? 4 : MEM32(BRIEF_MOVIE) ? 5
            : !current_code(out, n) ? 6 : 0;
    if (why != why_last && net_system_link() && MEM32(MP_STATE) == ST_JOIN) {
        fprintf(stderr, "[ONLINE] lobby line %s (%d)\n", why ? "hidden" : "shown", why);
        fflush(stderr);
        why_last = why;
    }
    if (why == 6) {                     /* no code: the host says why (the user's first host showed nothing) */
        switch (net_xnet_room_status()) {
        case NET_ROOM_ASKING:     return ONLINE_LOBBY_ASKING;
        case NET_ROOM_CGNAT:      return ONLINE_LOBBY_CGNAT;
        case NET_ROOM_NO_ADDRESS: return ONLINE_LOBBY_NO_ADDRESS;
        default:                  return ONLINE_LOBBY_NONE;
        }
    }
    if (why)
        return ONLINE_LOBBY_NONE;
    if (copied)
        *copied = GetTickCount() - s_copied_at < COPIED_MS;
    /* A code from STUN alone: the router opened no port by itself, so a friend's join is dropped
     * there unless the port was forwarded by hand (the user's first test over the internet,
     * 2026-12-03: "no room found at that code" both ways). The game cannot see a forward made by hand
     * (the user's next try: "it says my port isn't open, despite it being open"), so the code stays
     * with an "if friends can't join" line, gone once a player has come in from the internet. */
    if (net_xnet_room_status() == NET_ROOM_NOT_OPENED) {
        static int warned, cleared;
        if (net_xnet_heard_from_outside()) {
            if (!cleared) {
                cleared = 1;
                fprintf(stderr, "[ONLINE] lobby: a player came in from the internet: the port works, "
                        "the warning goes\n");
                fflush(stderr);
            }
            return ONLINE_LOBBY_CODE;
        }
        if (!warned) {
            warned = 1;
            fprintf(stderr, "[ONLINE] lobby: the router opened no port by itself (no UPnP / NAT-PMP "
                    "answer): the code shows with a warning (port %u)\n", net_xnet_host_port());
            fflush(stderr);
        }
        return ONLINE_LOBBY_CODE_CLOSED;
    }
    return ONLINE_LOBBY_CODE;
}

void online_menus_lobby_copy(const char *how)
{
    char code[ROOM_CODE_MAX_LEN];
    int what = online_menus_lobby_code(code, sizeof code, NULL);
    if (what != ONLINE_LOBBY_CODE && what != ONLINE_LOBBY_CODE_CLOSED)
        return;
    clip_set(code);
    s_copied_at = GetTickCount();
    fprintf(stderr, "[ONLINE] room code copied to the clipboard (lobby, %s)\n", how);
    fflush(stderr);
}

/* Ctrl + key went down this frame in our window (once a press). */
static int ctrl_key_down(int vk, int *was)
{
#ifdef _WIN32
    DWORD pid = 0;
    int now;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    now = pid == GetCurrentProcessId() && (GetAsyncKeyState(VK_CONTROL) & 0x8000)
          && (GetAsyncKeyState(vk) & 0x8000);
#else
    /* Linux: the game window itself has the focus (no other process's window is ours) */
    void *w = xbox_FramebufferWindowHandle();
    int now = w && xbox_FramebufferWindowFocus(w) && (GetAsyncKeyState(VK_CONTROL) & 0x8000)
              && (GetAsyncKeyState(vk) & 0x8000);
#endif
    if (now && !*was) {
        *was = now;
        return 1;
    }
    *was = now;
    return 0;
}

/* The first pad's record: pressed this frame (+8) has bit b. */
static int pad_pressed(uint32_t b)
{
    uint32_t rec = guest_ok(MEM32(PAD_REC)) ? MEM32(MEM32(PAD_REC) + 8u) : 0;
    return rec && guest_ok(rec) && (MEM32(rec + 8u) & b);
}

static int back_pressed(void)
{
    return pad_pressed(0x20u);
}

/* To-do 377 (the user 2026-12-05 night: "Can we add "LB" as a way to copy room codes"): LB is the
 * pad's Black (0x1000 in the record; the menus' 0x20000), which neither the lobby (its roster reads B,
 * X, Y) nor the Join page looks at. */
static int lb_pressed(void)
{
    return pad_pressed(0x1000u);
}

/* To-do 401 (the user 2026-12-08: "Can we add a controller bind for the past code as well? Make it RB. If its not
 * already on PC, make it ctrl+V"; Ctrl+V already pasted): RB is the pad's White (0x2000 in the record), which the
 * lobby does not read either. */
static int rb_pressed(void)
{
    return pad_pressed(0x2000u);
}

/* Each frame of the lobby (the dispatcher's wrapper): LB or Back on the pad or Ctrl+C copies the code,
 * RB or Ctrl+V pastes a reply code (the host). */
static void lobby_frame(void)
{
    static int c_was, v_was;
    if (lb_pressed())
        online_menus_lobby_copy("LB");
    else if (back_pressed())
        online_menus_lobby_copy("Back");
    if (ctrl_key_down('C', &c_was))
        online_menus_lobby_copy("Ctrl+C");
    if (ctrl_key_down('V', &v_was) && online_menus_hosting())
        online_menus_reply_paste("Ctrl+V");
    if (rb_pressed() && online_menus_hosting())
        online_menus_reply_paste("RB");
}

/* ---- the reply code (to-do 66) ------------------------------------------------------------------- */

/* The Join page (any thread): the joiner's reply code while it is up (1; copied: "Copied" shows). */
int online_menus_join_reply(char *out, size_t n, int *copied)
{
    if (!net_system_link() || !s_reply_on || !s_join_on || s_pressed || MEM32(MP_STATE) != ST_JOIN
        || MEM32(SESSION) != 0u || online_keypad_up() || !net_xnet_reply_code(out, n))
        return 0;
    if (copied)
        *copied = GetTickCount() - s_reply_copied_at < COPIED_MS;
    return 1;
}

void online_menus_join_reply_copy(const char *how)
{
    char code[ROOM_CODE_MAX_LEN];
    if (!online_menus_join_reply(code, sizeof code, NULL))
        return;
    clip_set(code);
    s_reply_copied_at = GetTickCount();
    fprintf(stderr, "[ONLINE] reply code copied to the clipboard (Join page, %s)\n", how);
    fflush(stderr);
}

/* Each frame of the Join page while the reply code is up: LB or Back on the pad or Ctrl+C copies it. */
static void join_reply_frame(void)
{
    static int c_was;
    if (lb_pressed())
        online_menus_join_reply_copy("LB");
    else if (back_pressed())
        online_menus_join_reply_copy("Back");
    if (ctrl_key_down('C', &c_was))
        online_menus_join_reply_copy("Ctrl+C");
}

/* The host takes a reply code: the clipboard's text (text NULL) or the console's. */
void online_menus_reply_take(const char *text, const char *how)
{
    char buf[64] = "";
#ifdef _WIN32
    HANDLE h;
#endif
    if (!text) {
        const char *e = getenv("RECOMP_ONLINE_NOCLIP");     /* test copies: the PC's clipboard is the user's */
        if (e && *e == '1') {
            /* to-do 401's test: RECOMP_ONLINE_CLIPTEXT stands in for the clipboard's text */
            const char *t = getenv("RECOMP_ONLINE_CLIPTEXT");
            fprintf(stderr, "[ONLINE] clipboard left alone (RECOMP_ONLINE_NOCLIP): %s (%s)\n",
                    t ? "RECOMP_ONLINE_CLIPTEXT pasted instead" : "no paste", how);
            if (!t)
                return;
            snprintf(buf, sizeof buf, "%s", t);
            text = buf;
        }
    }
    if (!text) {
#ifdef _WIN32
        if (!OpenClipboard(NULL))
            return;
        h = GetClipboardData(CF_TEXT);
        if (h) {
            const char *p = (const char *)GlobalLock(h);
            if (p) {
                strncpy_s(buf, sizeof buf, p, _TRUNCATE);
                GlobalUnlock(h);
            }
        }
        CloseClipboard();
#else
        if (!xbox_FramebufferWindowHandle())    /* no window, no clipboard (as OpenClipboard failing) */
            return;
        xbox_FramebufferWindowGetClipboard(buf, sizeof buf);    /* empty: "" goes on, as on Windows */
#endif
        text = buf;
    }
    s_paste_result = net_xnet_reply_take(text);
    s_paste_at = GetTickCount();
    fprintf(stderr, "[ONLINE] reply code pasted (lobby, %s): %d\n", how, s_paste_result);
    fflush(stderr);
}

void online_menus_reply_paste(const char *how)
{
    online_menus_reply_take(NULL, how);
}

int online_menus_hosting(void)
{
    return net_system_link() && net_xnet_room_status() != NET_ROOM_NOT_HOSTING;
}

/* The lobby's reply line (any thread): ONLINE_REPLY_*. */
int online_menus_lobby_reply(void)
{
    unsigned age = 0;
    int st;
    if (s_paste_result < 0)
        return ONLINE_REPLY_NONE;
    if (s_paste_result != NET_REPLY_TAKEN)
        return GetTickCount() - s_paste_at > REPLY_MSG_MS ? ONLINE_REPLY_NONE
             : s_paste_result == NET_REPLY_OTHER_ROOM ? ONLINE_REPLY_OTHER_ROOM
             : s_paste_result == NET_REPLY_OWN_CODE ? ONLINE_REPLY_OWN_CODE
             : s_paste_result == NET_REPLY_NOT_HOSTING ? ONLINE_REPLY_NONE : ONLINE_REPLY_BAD;
    st = net_xnet_reply_status(&age);
    return st == NET_REPLY_CONNECTING ? ONLINE_REPLY_CONNECTING
         : st == NET_REPLY_NO_ANSWER ? ONLINE_REPLY_NO_ANSWER : ONLINE_REPLY_NONE;
}

/* ---- X Configure: Gamemode instead of the Team Deathmatch checkbox (to-do 363) -----------------
 *
 * The user (2026-12-05): "By default it's "Map", the maps default gamemode, and you can switch it to the
 * Team Deathmatch gamemode with left and right similar to the lives/timer selector". Configure
 * (mp_configure_menu 0x00290F60) builds its rows every frame through 0x00244870 (ecx = the row {object,
 * key, callback, flags}); the Team Deathmatch row (return 0x0029188C) is a checkbox (vtable 0x005FA138,
 * 0x10 bytes: +8 the value's address = the settings block's +0x18). Its object is swapped for our own
 * picker (vtable 0x005FA124, the lives / timer rows' class, 0x1C bytes: +8 the value, +0xC min 0, +0xD
 * max 1, +0xE step 1, +0xF no wrap, +0x10 no "Unlimited", +0x14 no suffix) on the same byte, so left /
 * right, the mouse's arrows (a picker row: the item's +0x108) and the game's rules after the list (team
 * deathmatch = flag rest and victory swap off) work as for the lives / timer rows. The picker lives in
 * our block with a reference count that never reaches 0 (the list's copies add and take one; the game's
 * checkbox, no longer in the list, is freed by its own code after the call). Its value's words: the
 * picker's draw (0x00233F80, wrapped: online_menus_picker_drawn) writes the number into the row's item
 * +0x80; we write "Map" (0) or the game's own "Team Deathmatch" (1: the row's label text, copied when the
 * list looks it up at 0x00245FAD) there instead, and the label reads "Gamemode".
 * RECOMP_GAMEMODE_ROW=0: the game's checkbox. */
#define RET_TDM_ROW   0x0029188Cu       /* the Team Deathmatch row's 0x00244870 returns here */
#define RET_ROW_LABEL 0x00245FADu       /* the Configure list (0x00245E80) looks up each row's label here */
#define KEY_TDM       0x0060506Cu       /* L"FT_Adv_TeamDeathMatch" */
#define VT_PICKER     0x005FA124u
#define VT_CHECKBOX   0x005FA138u
#define PICKER_REFS   0x10000000u

static DWORD s_gm_at;                   /* when our picker last went into the row */
static int s_tdm_ok;                    /* the game's "Team Deathmatch" is copied at OFF_TDM */

static int gamemode_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_GAMEMODE_ROW");
        on = !(e && *e == '0');
        fprintf(stderr, "[ONLINE] X Configure: %s\n", on ? "Gamemode (Map / Team Deathmatch)"
                : "the game's Team Deathmatch checkbox (RECOMP_GAMEMODE_ROW=0)");
    }
    return on;
}

static void gamemode_row(void)
{
    static int logged;
    uint32_t row = g_ecx, cb, val, gm;
    if (!gamemode_on() || !guest_ok(row) || MEM32(row + 4u) != KEY_TDM)
        return;
    cb = MEM32(row);
    if (!guest_ok(cb) || MEM32(cb) != VT_CHECKBOX || !guest_ok(MEM32(cb + 8u)) || !block())
        return;
    val = MEM32(cb + 8u);
    if (MEM8(val) > 1u)
        MEM8(val) = 1u;
    gm = s_block + OFF_GM;
    MEM32(gm) = VT_PICKER;
    if (MEM32(gm + 4u) < PICKER_REFS)
        MEM32(gm + 4u) = PICKER_REFS;
    MEM32(gm + 8u) = val;
    MEM8(gm + 0xCu) = 0u;
    MEM8(gm + 0xDu) = 1u;
    MEM8(gm + 0xEu) = 1u;
    MEM8(gm + 0xFu) = 0u;
    MEM8(gm + 0x10u) = 0u;
    MEM32(gm + 0x14u) = 0u;
    MEM32(row) = gm;
    s_gm_at = GetTickCount();
    if (!logged) {
        logged = 1;
        fprintf(stderr, "[ONLINE] X Configure: Gamemode picker in the Team Deathmatch row (value %08X = %u)\n",
                val, MEM8(val));
        fflush(stderr);
    }
}

static int gamemode_live(void)
{
    return s_block && MEM32(s_block + OFF_GM) == VT_PICKER && GetTickCount() - s_gm_at < 1000u;
}

/* The row's label (the list's look-up at 0x00245FAD of the Team Deathmatch key): "Gamemode"; the
 * game's own words are kept for the value. */
static uint32_t gamemode_text(uint32_t ret, uint32_t key, uint32_t game_text)
{
    uint32_t i;
    if (ret != RET_ROW_LABEL || key != KEY_TDM || !gamemode_live())
        return 0;
    if (guest_ok(game_text)) {
        for (i = 0; i + 1u < WORD_UNITS && MEM16(game_text + 2u * i); i++)
            MEM16(s_block + OFF_TDM + 2u * i) = MEM16(game_text + 2u * i);
        MEM16(s_block + OFF_TDM + 2u * i) = 0;
        s_tdm_ok = i > 0;
    }
    return word(W_GAMEMODE);
}

/* sub_00233F80 (the picker's draw: ecx = the picker, [esp+4] = the row's item) has run: our Gamemode
 * picker's value as words in the item's +0x80 (0x40 wide characters with the end). */
void online_menus_picker_drawn(uint32_t self, uint32_t item)
{
    uint32_t w, i, v;
    if (!s_block || (self != s_block + OFF_GM && self != s_block + OFF_DB_OBJ) || !guest_ok(item)
        || !guest_ok(MEM32(self + 8u)))
        return;
    v = MEM8(MEM32(self + 8u));
    if (self == s_block + OFF_DB_OBJ)   /* to-do 405: Debug None / Host / All */
        w = word(v >= NET_DEBUG_ALL ? W_DEBUG_ALL : v == NET_DEBUG_HOST ? W_DEBUG_HOST : W_DEBUG_NONE);
    else
        w = v ? (s_tdm_ok ? s_block + OFF_TDM : 0u) : word(W_MAP);
    if (!w)
        return;
    for (i = 0; i + 1u < 0x40u && MEM16(w + 2u * i); i++)
        MEM16(item + 0x80u + 2u * i) = MEM16(w + 2u * i);
    MEM16(item + 0x80u + 2u * i) = 0;
}

/* ---- X Configure: Allow Aim Assist (to-do 378) --------------------------------------------------
 *
 * The user (2026-12-06): "when hosting a game, add an "Allow Aim Assist" toggle to the X configure menu, off by
 * default, that allows game host to decided whether or not aim assist is allowed in their game. If off, aim assist
 * does not work for that game regardless of client settings." Only in the host's System Link / online Configure
 * (System Link's Configure, state 0x12, or the lobby's for the host; not Dumbots): a checkbox row of the game's own
 * kind (vtable 0x005FA138, +8 the value's byte, as Team Deathmatch's) on a byte of ours, put in before Reset to
 * Default (where the online Dumbots row goes: the row built with return 0x00291C2B), its label our words. Its value
 * is this copy's own choice as host (aim_assist.c: remembered in player 1's profile, sent to the joiners). */
#define RET_RESET_AA  0x00291C2Bu
#define CB_ALWAYS_AA  0x001E32A0u       /* a row's "may change": yes */
#define DUMBOTS_AA    0x00862998u       /* the Dumbots flag */
#define ST_CONFIG_AA  0x12u             /* System Link's Configure */

extern void sub_00244870(void);         /* a Configure row into the list (ecx = row, esi = the rows' vector) */

static DWORD s_aa_at;                   /* our row last built */
static int s_aa_shown = -1;             /* the checkbox's byte as we last put or saw it */

static int allow_aim_row_on(void)
{
    const uint32_t st = MEM32(MP_STATE);
    return net_system_link() && MEM32(GAME_TYPE_ADDR) == 2u && !MEM8(DUMBOTS_AA)
        && (st == ST_CONFIG_AA || (st == ST_JOIN && MEM8(HOST_FLAG_ADDR)));
}

static void allow_aim_row(void)
{
    static int logged;
    uint32_t obj, row, val;
    GRegs r;
    if (!allow_aim_row_on() || !block())
        return;
    obj = s_block + OFF_AA_OBJ;
    row = s_block + OFF_AA_ROW;
    val = s_block + OFF_AA_VAL;
    if (GetTickCount() - s_aa_at > 1000u)
        s_aa_shown = -1;                /* a new visit: the remembered choice */
    if (s_aa_shown < 0) {
        MEM8(val) = (uint8_t)(aim_assist_host_remembered() ? 1u : 0u);
        s_aa_shown = MEM8(val);
    } else if ((int)MEM8(val) != s_aa_shown) {
        s_aa_shown = MEM8(val);         /* the checkbox changed it (the list's A / left / right) */
        fprintf(stderr, "[ONLINE] X Configure: Allow Aim Assist %s\n", s_aa_shown ? "on" : "off");
        aim_assist_host_choose(s_aa_shown);
    }
    s_aa_at = GetTickCount();
    MEM32(obj) = VT_CHECKBOX;
    if (MEM32(obj + 4u) < PICKER_REFS)
        MEM32(obj + 4u) = PICKER_REFS;
    MEM32(obj + 8u) = val;
    MEM8(obj + 0xCu) = 0;
    MEM32(row) = obj;
    MEM32(row + 4u) = s_block + OFF_AA_KEY;
    MEM32(row + 8u) = CB_ALWAYS_AA;
    MEM32(row + 0xCu) = 3u;
    g_save(&r);
    g_ecx = row;                        /* esi: the rows' vector, as the game's own call has it */
    g_push(0);
    sub_00244870();
    g_restore(&r);
    if (!logged) {
        logged = 1;
        fprintf(stderr, "[ONLINE] X Configure: the Allow Aim Assist row (state 0x%X, %s)\n", MEM32(MP_STATE),
                MEM8(val) ? "on" : "off");
    }
}

static uint32_t allow_aim_text(uint32_t ret, uint32_t key)
{
    if (ret != RET_ROW_LABEL || !s_block)
        return 0;
    if (key == s_block + OFF_AA_KEY)
        return word(W_ALLOW_AIM);
    if (key == s_block + OFF_MU_KEY)
        return word(W_ALLOW_UNLOCKS);   /* to-do 404 */
    if (key == s_block + OFF_DB_KEY)
        return word(W_DEBUG);           /* to-do 405 */
    return 0;
}

/* ---- X Configure: Allow MP Unlocks (to-do 404) and Debug (to-do 405) ------------------------------
 *
 * Right after Allow Aim Assist, the same way (our rows on our bytes, put in before Reset to Default, in the host's
 * System Link / online Configure): "Allow MP Unlocks", a checkbox (the user: "add 'Allow MP Unlocks' option to host X
 * Configure regardless"; remembered in player 1's profile as Allow Aim Assist, default off), and for a host that runs
 * --debug "Debug", a picker None / Host / All (the lives / timer rows' class, as Gamemode; never remembered). Both go
 * to the joiners with the host's rules (net_rules.c, net_xnet KIND_RULES). After 1.0.0 the server browser's
 * Configure Game puts them in its Server part (Claude's pick, to-do 367 round 3). */
static DWORD s_mu_at, s_db_at;
static int s_mu_shown = -1, s_db_shown = -1;

static void add_row(uint32_t row)
{
    GRegs r;
    g_save(&r);
    g_ecx = row;                        /* esi: the rows' vector, as the game's own call has it */
    g_push(0);
    sub_00244870();
    g_restore(&r);
}

static void unlocks_row(void)
{
    static int logged;
    uint32_t obj, row, val;
    if (!allow_aim_row_on() || !block())
        return;
    obj = s_block + OFF_MU_OBJ;
    row = s_block + OFF_MU_ROW;
    val = s_block + OFF_MU_VAL;
    if (GetTickCount() - s_mu_at > 1000u)
        s_mu_shown = -1;                /* a new visit: the remembered choice */
    if (s_mu_shown < 0) {
        MEM8(val) = (uint8_t)(net_rules_host_unlocks_remembered() ? 1u : 0u);
        s_mu_shown = MEM8(val);
    } else if ((int)MEM8(val) != s_mu_shown) {
        s_mu_shown = MEM8(val);
        fprintf(stderr, "[ONLINE] X Configure: Allow MP Unlocks %s\n", s_mu_shown ? "on" : "off");
        net_rules_host_unlocks_choose(s_mu_shown);
    }
    s_mu_at = GetTickCount();
    MEM32(obj) = VT_CHECKBOX;
    if (MEM32(obj + 4u) < PICKER_REFS)
        MEM32(obj + 4u) = PICKER_REFS;
    MEM32(obj + 8u) = val;
    MEM8(obj + 0xCu) = 0;
    MEM32(row) = obj;
    MEM32(row + 4u) = s_block + OFF_MU_KEY;
    MEM32(row + 8u) = CB_ALWAYS_AA;
    MEM32(row + 0xCu) = 3u;
    add_row(row);
    if (!logged) {
        logged = 1;
        fprintf(stderr, "[ONLINE] X Configure: the Allow MP Unlocks row (%s)\n", MEM8(val) ? "on" : "off");
    }
}

static void debug_row(void)
{
    static int logged;
    uint32_t obj, row, val;
    if (!allow_aim_row_on() || !settings_debug_launch() || !block())
        return;
    obj = s_block + OFF_DB_OBJ;
    row = s_block + OFF_DB_ROW;
    val = s_block + OFF_DB_VAL;
    if (GetTickCount() - s_db_at > 1000u)
        s_db_shown = -1;                /* a new visit: the choice in force */
    if (s_db_shown < 0) {
        MEM8(val) = (uint8_t)net_rules_host_debug();
        s_db_shown = MEM8(val);
    } else if ((int)MEM8(val) != s_db_shown) {
        if (MEM8(val) > NET_DEBUG_ALL)
            MEM8(val) = NET_DEBUG_ALL;
        s_db_shown = MEM8(val);
        fprintf(stderr, "[ONLINE] X Configure: Debug %s\n",
                s_db_shown == NET_DEBUG_ALL ? "All" : s_db_shown == NET_DEBUG_HOST ? "Host" : "None");
        net_rules_host_debug_set(s_db_shown);
    }
    s_db_at = GetTickCount();
    MEM32(obj) = VT_PICKER;
    if (MEM32(obj + 4u) < PICKER_REFS)
        MEM32(obj + 4u) = PICKER_REFS;
    MEM32(obj + 8u) = val;
    MEM8(obj + 0xCu) = 0u;              /* None */
    MEM8(obj + 0xDu) = NET_DEBUG_ALL;   /* All */
    MEM8(obj + 0xEu) = 1u;
    MEM8(obj + 0xFu) = 0u;
    MEM8(obj + 0x10u) = 0u;
    MEM32(obj + 0x14u) = 0u;
    MEM32(row) = obj;
    MEM32(row + 4u) = s_block + OFF_DB_KEY;
    MEM32(row + 8u) = CB_ALWAYS_AA;
    MEM32(row + 0xCu) = 3u;
    add_row(row);
    if (!logged) {
        logged = 1;
        fprintf(stderr, "[ONLINE] X Configure: the Debug row (%u)\n", MEM8(val));
    }
}

/* ---- the lobby's X panel: the host's Aim Assist (to-do 378) --------------------------------------
 *
 * The user (2026-12-06), asked whether joiners see the host's choice: "Add it to the "X" mission brief that appears
 * when pressing X at the pre-game player lobby." That brief is the map details panel mp_map_details_draw 0x00220290
 * with the settings in use (its argument 1, from 0x00223B90): label lines 0x002018F0 (thiscall: ecx = the text or a
 * key, [esp+4] = 1 for a text, eax = an x / y pair, esi = the panel) each with a checkbox 0x002019F0 (eax = the
 * panel, [esp+4] = ticked; the panel's +8 x moved by [0x0075E118] for it, then +0xC y += +0x10 and x = -98), the
 * scale 0x00218BC0 (cdecl, three floats) before each. Just before its end (0x00201560 at 0x002210E7, return
 * 0x002210EC; esi = the panel) one more line of that kind: "Aim Assist" and the game's choice, for everyone in a
 * System Link / online lobby. */
#define RET_PANEL_END 0x002210ECu
#define RET_PANEL_TOP 0x002203B5u       /* mp_map_details_draw's call of the panel's start 0x00200DB0 */
#define PANEL_DOWN    0x0064908Cu       /* 20.0: how much lower the lobby's brief starts (its argument 1) */
#define PANEL_TICK_DX 0x0075E118u

static int panel_line_wanted(uint32_t ebp)
{
    return MEM8(ebp + 8u) && net_system_link() && MEM32(GAME_TYPE_ADDR) == 2u && MEM32(SESSION) == 2u;
}

/* The panel's start (0x00200DB0's wrapper, after its body; edi = the panel): the lobby's brief starts 20 units
 * lower than the map list's panel, which left our extra line half under the frame; with our line coming, the lines
 * start 4 units higher (10 or 20 put the first line into the panel's title) and our line comes a quarter of a
 * step closer to the one above (online_menus_panel_end). */
void online_menus_panel_start(uint32_t ret, uint32_t panel)
{
    if (ret == RET_PANEL_TOP && guest_ok(panel) && panel_line_wanted(g_ebp))
        MEMF(panel + 0xCu) -= 0.2f * MEMF(PANEL_DOWN);
}

extern void sub_00218BC0(void);         /* the text scale (cdecl x, y, size) */
extern void sub_002018F0(void);
extern void sub_002019F0(void);

void online_menus_panel_end(void)
{
    static int logged;
    const uint32_t panel = g_esi, at = s_block + OFF_AA_AT;
    uint32_t text;
    GRegs r;
    if (MEM32(g_esp) != RET_PANEL_END || !panel_line_wanted(g_ebp) || !guest_ok(panel)
        || !(text = word(W_AIM_LINE)))
        return;
    g_save(&r);
    g_push(0x3EE66666u);                /* the checkbox lines' scale (1.25, 1.4, 0.45) */
    g_push(0x3FB33333u);
    g_push(0x3FA00000u);
    g_push(0);
    sub_00218BC0();
    g_restore(&r);
    MEMF(panel + 0xCu) -= 0.25f * MEMF(panel + 0x10u);    /* a little closer to the line above: room below */
    MEMF(at) = MEMF(panel + 8u);
    MEMF(at + 4u) = MEMF(panel + 0xCu);
    g_save(&r);
    g_ecx = text;
    g_eax = at;
    g_esi = panel;
    g_push(1);                          /* the text itself, not a key */
    g_push(0);
    sub_002018F0();
    g_restore(&r);
    MEMF(panel + 8u) += MEMF(PANEL_TICK_DX);
    g_save(&r);
    g_eax = panel;
    g_push((uint32_t)(aim_assist_game_allows() ? 1 : 0));
    g_push(0);
    sub_002019F0();
    g_restore(&r);
    MEMF(panel + 0xCu) += MEMF(panel + 0x10u);
    MEMF(panel + 8u) = -98.0f;
    if (!logged) {
        logged = 1;
        fprintf(stderr, "[ONLINE] the lobby's X panel: the Aim Assist line (%s)\n",
                aim_assist_game_allows() ? "on" : "off");
    }
}

/* ---- Max# Players after the map pick (to-do 362) -----------------------------------------------
 *
 * The user (2026-12-05): "if you go back to the map selector screen you can change the player number
 * again? If the current number of players is higher than the new player number, players get kicked
 * starting at the latest joining player and moving up" [bots go first, then the latest joiners].
 * The game greys the row once a session exists (its "may change" callback 0x00290930 answers "no
 * session"); for the host of a System Link session it answers yes (online_menus_players_row_open).
 * The number takes effect where the game takes the block anyway, at the map pick (mp_settings_load
 * 0x00292990: the block 0x00862C84 and the advert's / player list's most [0x00862C64]); after it, for an
 * open session, the host's join check ([0x00862CB0] public slots, 0x0025F339) and the session's size
 * [0x006BED9C] follow (online_menus_settings_loaded). Bots need nothing: the host's bots fill the match
 * up to Max# Players less the humans when it starts (net_bots.c), so fewer places mean fewer bots first.
 * Humans over the number: the host counts them as the game does (0x00289250: its signed-in local
 * players and each machine's players, machines being joined / timed out / leaving left out) and asks
 * the last machine in its table (the latest joiner) to leave (net_xnet's KIND_LEAVE, again every
 * 250 ms); after 1.5 s it drops that machine itself (state 4 at +0x754: the game's own removal next
 * frame, "... has left", the player list to the others; an honest copy left at the first ask, but the game's
 * exit below never tells the host), then the next if still too many. To-do 385: from the drop the host watches
 * that copy's game data (net_xnet_leave_watch): still sending after a second, it ignored the ask (a modified
 * copy does) and is put out for the rest of the session (its id and address refused, the others told to drop
 * it); one that left when asked may come back. The joiner's
 * copy leaves the lobby the game's own way for a joiner who lacks the host's map (0x0028CAF0's start,
 * map index 0xFF: FUN_002955D0(1) and a message box), our words in the message. */
#define GAME_TYPE     0x00863D04u       /* 1 local, 2 System Link, 3 Live */
#define HOST_FLAG     0x00862C5Cu
#define MOST_PLAYERS  0x00862C64u       /* s8: the session's most (advert, player list) */
#define PUBLIC_SLOTS  0x00862CB0u       /* s32: the host's join check */
#define PRIVATE_SLOTS 0x00862CB4u
#define SESSION_SIZE  0x006BED9Cu
#define LOCAL_MASK    0x0086E980u       /* u8: this machine's players signed in */
#define MACHINES      0x00864EC8u       /* the remote machines, 0xA50 each: +0x754 state, +0x758 players */
#define MACHINE_COUNT 0x00864EC1u
#define MAP_INDEX     0x0077627Cu
#define KEY_NO_LEVEL  0x00602544u       /* L"FT_Msg_GI_ErrorHaventGotLevel" */
#define KICK_EVERY_MS 250u
#define KICK_DROP_MS  1500u
#define KICKED_MSG_MS 15000u

static uint32_t s_kick_id;              /* the machine asked to leave (our network id), 0 none */
static DWORD s_kick_at, s_kick_sent_at;
static int s_xn_off = -1;               /* where a machine entry holds its XNADDR's abEnet (02 4B id) */
static DWORD s_kicked_at;               /* the joiner: when this copy was put out (its message's words) */
static int s_kicked_old_map = -1;

static int hosting_session(void)
{
    return net_system_link() && MEM32(GAME_TYPE) == 2u && MEM8(HOST_FLAG) && MEM32(SESSION) == 2u;
}

/* 0x00290930 (Max# Players' "may change") answered no: yes for the host of an open System Link lobby. */
int online_menus_players_row_open(void)
{
    static int logged;
    if (!hosting_session())
        return 0;
    if (!logged) {
        logged = 1;
        fprintf(stderr, "[ONLINE] Max# Players: changeable in the open session (host)\n");
    }
    return 1;
}

/* mp_settings_load (0x00292990) has run: an open session's join check and size follow the new most. */
void online_menus_settings_loaded(void)
{
    int most;
    if (!hosting_session())
        return;
    most = (int8_t)MEM8(MOST_PLAYERS);
    if (most < 2 || most > 16)
        return;
    if ((int)MEM32(PUBLIC_SLOTS) != most - (int)MEM32(PRIVATE_SLOTS) || (int)MEM32(SESSION_SIZE) != most)
        fprintf(stderr, "[ONLINE] Max# Players %d: the open session's limit (was %d)\n", most,
                (int)MEM32(SESSION_SIZE));
    MEM32(PUBLIC_SLOTS) = (uint32_t)(most - (int)MEM32(PRIVATE_SLOTS));
    MEM32(SESSION_SIZE) = (uint32_t)most;
}

/* A machine entry's network id (its XNADDR's abEnet 02 4B <id>), 0 = not found. */
static uint32_t machine_net_id(uint32_t e)
{
    int off;
    if (s_xn_off < 0) {
        for (off = 0; off + 6 <= 0xA50; off++)
            if (MEM8(e + (uint32_t)off) == 0x02u && MEM8(e + (uint32_t)off + 1u) == 0x4Bu
                && MEM32(e + (uint32_t)off + 2u)) {
                s_xn_off = off;
                fprintf(stderr, "[ONLINE] a machine entry's XNADDR abEnet at +0x%X\n", off);
                break;
            }
        if (s_xn_off < 0)
            return 0;
    }
    if (MEM8(e + (uint32_t)s_xn_off) != 0x02u || MEM8(e + (uint32_t)s_xn_off + 1u) != 0x4Bu)
        return 0;
    return MEM32(e + (uint32_t)s_xn_off + 2u);
}

static int machine_counted(uint32_t e)
{
    uint32_t st = MEM32(e + 0x754u);
    return st != 1u && st != 3u && st != 4u;
}

static int bits2(uint32_t m)
{
    return (int)(m & 1u) + (int)(m >> 1 & 1u);
}

/* The host, each frame of the multiplayer menus: players over the most leave, the latest joiner first. */
static void kick_frame(void)
{
    int most, humans, n, m, last = -1;
    DWORD now = GetTickCount();
    if (!hosting_session()) {
        s_kick_id = 0;
        return;
    }
    most = (int8_t)MEM8(MOST_PLAYERS);
    if (most < 2 || most > 16)
        return;
    n = (int8_t)MEM8(MACHINE_COUNT);
    if (n > 15)
        n = 15;
    humans = bits2(MEM8(LOCAL_MASK));
    for (m = 0; m < n; m++) {
        uint32_t e = MACHINES + 0xA50u * (uint32_t)m;
        if (!machine_counted(e))
            continue;
        humans += bits2(MEM8(e + 0x758u));
        if (MEM8(e + 0x758u) & 3u)
            last = m;
    }
    if (s_kick_id) {
        int at = -1;
        for (m = 0; m < n; m++)
            if (machine_net_id(MACHINES + 0xA50u * (uint32_t)m) == s_kick_id)
                at = m;
        if (at < 0 || !machine_counted(MACHINES + 0xA50u * (uint32_t)at)) {
            fprintf(stderr, "[ONLINE] the player put out has left (%d players, most %d)\n", humans, most);
            s_kick_id = 0;
        } else if (now - s_kick_at >= KICK_DROP_MS) {
            MEM32(MACHINES + 0xA50u * (uint32_t)at + 0x754u) = 4u;  /* the game removes it next frame */
            fprintf(stderr, "[ONLINE] machine %d dropped by the host (it did not leave in %u ms)\n", at,
                    KICK_DROP_MS);
            net_xnet_leave_watch(s_kick_id);    /* to-do 385: still sending, it is put out for the session */
            s_kick_id = 0;
        } else if (now - s_kick_sent_at >= KICK_EVERY_MS) {
            net_xnet_send_leave(s_kick_id, 1);
            s_kick_sent_at = now;
        }
        return;
    }
    if (humans <= most || last < 0)
        return;
    s_kick_id = machine_net_id(MACHINES + 0xA50u * (uint32_t)last);
    s_kick_at = s_kick_sent_at = now;
    fprintf(stderr, "[ONLINE] %d players, most %d: the latest joiner (machine %d, id %08X) is asked to leave\n",
            humans, most, last, s_kick_id);
    if (!s_kick_id || !net_xnet_send_leave(s_kick_id, 1)) {
        MEM32(MACHINES + 0xA50u * (uint32_t)last + 0x754u) = 4u;
        fprintf(stderr, "[ONLINE] no way to ask it: machine %d dropped by the host\n", last);
        s_kick_id = 0;
    }
    fflush(stderr);
}

/* The waiting room / lobby (0x0028CAF0) is about to run: a joiner the host asked to leave goes out the
 * way the game puts out a joiner without the host's map (map index 0xFF at its start). 1 = so for this
 * call (online_menus_lobby_after puts the map index back). */
int online_menus_lobby_before(void)
{
    int r;
    if (!net_system_link() || MEM8(HOST_FLAG) || MEM32(SESSION) != 2u)
        return 0;
    if (!(r = net_xnet_leave_asked()))
        return 0;
    s_kicked_old_map = MEM8(MAP_INDEX);
    MEM8(MAP_INDEX) = 0xFFu;
    s_kicked_at = GetTickCount();
    fprintf(stderr, "[ONLINE] the host put this player out (reason %d): leaving the lobby\n", r);
    fflush(stderr);
    return 1;
}

void online_menus_lobby_after(int put_out)
{
    if (put_out && s_kicked_old_map >= 0) {
        MEM8(MAP_INDEX) = (uint8_t)s_kicked_old_map;
        s_kicked_old_map = -1;
    }
}

/* Its message box asks for the "haven't got the level" words: ours while this copy was just put out. */
static uint32_t kicked_text(uint32_t key)
{
    if (key != KEY_NO_LEVEL || !s_kicked_at || GetTickCount() - s_kicked_at > KICKED_MSG_MS)
        return 0;
    return word(W_KICKED);
}

/* ---- X Configure: Gamemode in solo Dumbots (to-do 424) ------------------------------------------------------------
 * The user (2026-12-10 (day)): "Add the game-mode option to the solo/bot x config menu"; asked how it goes with the
 * Dumbot Configure page's Task Aware, which decides it in Dumbots (mp_match_start 0x0025B1B8: with the Dumbots flag
 * [0x00862998] set the match is a team game when Task Aware [0x00862990] is 0, else when the Team Deathmatch byte
 * [0x00862C9C] is 1): "Same as task aware". Dumbots' Configure (context [0x00776BE0] set) skips the Team Deathmatch
 * row (0x002917B5 jumps to Reset to Default), so the row goes in before Reset to Default (its row build returns to
 * 0x00291C2B): the Gamemode picker of [363] (label and words the same) on a byte of ours, 1 = Team Deathmatch =
 * Task Aware off, 0 = Map = Task Aware on. Both ways: Task Aware changed on its page shows here at the next visit; a
 * change here writes Task Aware (its "on" value as it was, 1 if never seen) into the setup in use and saves the
 * setup (dumbots_setup_save of the map in the list, in memory; the profile as the game saves it). RECOMP_GAMEMODE_ROW=0
 * leaves it out too. */
#define DUMBOTS_CTX   0x00776BE0u
#define TASK_AWARE    0x00862990u
#define GS_MAP        0x0077627Bu       /* s8: the map list's map */
extern void sub_0023B5D0(void);         /* dumbots_setup_save (cdecl map) */

static int s_gs_shown = -1;             /* the picker's byte as we last put or saw it */
static uint8_t s_gs_on = 1;             /* Task Aware's "on" value last seen */
static DWORD s_gs_at;

static void gamemode_solo_row(void)
{
    static int logged;
    uint32_t gm, row, val;
    GRegs r;
    /* the game's own test for Dumbots' Configure (0x002917B5; not net_system_link: that is the setting) */
    if (MEM32(g_esp) != RET_RESET_AA || !MEM8(DUMBOTS_AA) || !MEM32(DUMBOTS_CTX) || !gamemode_on() || !block())
        return;
    gm = s_block + OFF_GM;
    row = s_block + OFF_GS_ROW;
    val = s_block + OFF_GS_VAL;
    if (MEM8(TASK_AWARE))
        s_gs_on = MEM8(TASK_AWARE);
    if (GetTickCount() - s_gs_at > 1000u)
        s_gs_shown = -1;                /* a new visit: Task Aware's */
    if (s_gs_shown >= 0 && (int)MEM8(val) != s_gs_shown) {
        const int map = (int8_t)MEM8(GS_MAP);
        MEM8(TASK_AWARE) = MEM8(val) ? 0u : s_gs_on;
        fprintf(stderr, "[ONLINE] X Configure (Dumbots): Gamemode %s, Task Aware %u (to-do 424)\n",
                MEM8(val) ? "Team Deathmatch" : "Map", MEM8(TASK_AWARE));
        if (map >= 0 && map < 32) {
            g_save(&r);
            g_push((uint32_t)map);
            g_push(0);                  /* return address (cdecl: the caller pops the map) */
            sub_0023B5D0();
            g_restore(&r);
        }
    } else {
        MEM8(val) = (uint8_t)(MEM8(TASK_AWARE) == 0u);
    }
    s_gs_shown = MEM8(val);
    s_gs_at = GetTickCount();
    MEM32(gm) = VT_PICKER;
    if (MEM32(gm + 4u) < PICKER_REFS)
        MEM32(gm + 4u) = PICKER_REFS;
    MEM32(gm + 8u) = val;
    MEM8(gm + 0xCu) = 0u;
    MEM8(gm + 0xDu) = 1u;
    MEM8(gm + 0xEu) = 1u;
    MEM8(gm + 0xFu) = 0u;
    MEM8(gm + 0x10u) = 0u;
    MEM32(gm + 0x14u) = 0u;
    MEM32(row) = gm;
    MEM32(row + 4u) = KEY_TDM;          /* the label "Gamemode", the value's "Team Deathmatch": [363]'s look-ups */
    MEM32(row + 8u) = CB_ALWAYS_AA;
    MEM32(row + 0xCu) = 3u;
    s_gm_at = GetTickCount();
    /* Team Deathmatch hides Swap After Victory above (0x002916A4: Task Aware 0 skips that row), Map brings it back:
     * the row moves up or down one and the cursor, on it a moment ago, would be left on Reset to Default or Swap
     * After Victory (`_work\mp6\gm424_3` c02). It follows the row (the rows so far = this row's place: the vector
     * esi {+4 begin, +8 end}, 16 bytes a row). */
    {
        static int was_idx = -1;
        static DWORD was_at;
        const int idx = guest_ok(MEM32(g_esi + 4u)) ? (int)((MEM32(g_esi + 8u) - MEM32(g_esi + 4u)) >> 4) : -1;
        MenuCylSnap snap;
        if (GetTickCount() - was_at > 1000u)
            was_idx = -1;               /* a new visit */
        if (idx >= 0 && was_idx >= 0 && idx != was_idx && conker_MenuCylSnap(&snap) && snap.sel == was_idx) {
            conker_MenuCylGo(idx, 0);
            fprintf(stderr, "[ONLINE] X Configure (Dumbots): the Gamemode row moved %d -> %d, the cursor with it\n",
                    was_idx, idx);
        }
        was_idx = idx;
        was_at = GetTickCount();
    }
    g_save(&r);
    g_ecx = row;                        /* esi: the rows' vector, as the game's own call has it */
    g_push(0);
    sub_00244870();
    g_restore(&r);
    if (!logged) {
        logged = 1;
        fprintf(stderr, "[ONLINE] X Configure (Dumbots): the Gamemode row (Task Aware %u = %s)\n", MEM8(TASK_AWARE),
                MEM8(val) ? "Team Deathmatch" : "Map");
    }
}

/* sub_00244870 builds one Configure row (ecx = {object, key, callback, flags}); called from
 * 0x00291A4F it is Max# Players, a picker (vtable 0x005FA124): min 4, step 2 in the game. The user
 * (2026-12-02): every number 2-16. From 0x0029188C it is Team Deathmatch (to-do 363, above). */
void online_menus_row_built(void)
{
    static int logged;
    uint32_t obj;
    if (MEM32(g_esp) == RET_TDM_ROW) {
        gamemode_row();
        return;
    }
    online_dumbots_before_reset_row();  /* to-do 364: our Dumbots row before Reset to Default */
    gamemode_solo_row();                /* to-do 424: solo Dumbots' Gamemode row before it */
    if (MEM32(g_esp) == RET_RESET_AA) {
        allow_aim_row();                /* to-do 378: Allow Aim Assist after it */
        unlocks_row();                  /* to-do 404: Allow MP Unlocks */
        debug_row();                    /* to-do 405: Debug (a --debug host) */
    }
    if (!net_system_link() || MEM32(g_esp) != 0x00291A4Fu || !guest_ok(g_ecx))
        return;
    obj = MEM32(g_ecx);
    if (guest_ok(obj))
        online_dumbots_players_row(MEM32(obj + 8u));   /* to-do 364: Max# Players' value */
    if (!guest_ok(obj) || MEM32(obj) != 0x005FA124u)
        return;
    /* +8 the value's address, bytes +0xC min, +0xD max (the map's), +0xE step (seen live: 4, 16, 2) */
    if (MEM8(obj + 0xCu) == 4u && MEM8(obj + 0xEu) == 2u) {
        MEM8(obj + 0xCu) = 2u;
        MEM8(obj + 0xEu) = 1u;
        if (!logged) {
            logged = 1;
            fprintf(stderr, "[ONLINE] Max# Players: 2..%u by one\n", MEM8(obj + 0xDu));
            fflush(stderr);
        }
    }
}
