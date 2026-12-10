/* The online "Dumbots" page in X Configure (to-do 364; plan docs/research/mp/362-364-plan.md; branch
 * mp2-systemlink, SPEC 10.7).
 *
 * The user (2026-12-05): "Just name it "Dumbots" on the online menu, don't change it for solo ... The main
 * difference is the max Dumbot number should be 2 lower than the max player number"; their answers: online gets
 * its own setup (a copy of the solo setup at first, online changes leave solo alone), bots still give way to
 * players joining a full match, lowering Max# Players removes bots first.
 *
 * The row: the host's System Link Configure (state 0x12, and the lobby's for the host) gets a button row before
 * Reset to Default, labelled with the game's own "Dumbots" (the Welcome menu's, text index 0xC7), whose A runs
 * 0x00290A40 (Dumbots' own Dumbot Configure row: it queues the page by name, which only Dumbots' Configure state
 * 0x1D reads); for our row (online_dumbots_pressed) the page is opened here instead, after the dispatcher.
 *
 * The page is the game's Dumbot Configure (state 0x1A, 0x0023CFA0: Task Aware, Randomize, Team Generator 0x1B,
 * Intelligence 0x2A, Num Bots), on Dumbots' setups (mp_shared_config.c 2.): a list [0x008629D0] of 0x2DC-byte
 * entries keyed (context [0x00776BE0], map key), loaded into / saved from the working copy 0x008626F8 by
 * dumbots_setup_load 0x0023B4B0 / dumbots_setup_save 0x0023B5D0, which do nothing while the context is 0 (it is
 * outside Dumbots). The online setup is an entry of its own: context CTX_ONLINE (Dumbots uses 1-3), the shared
 * key (0). While the page is open the context reads CTX_ONLINE; the page's own save ("save your changes?" Yes,
 * 0x0023CB20) writes that entry and the profile, No reloads it. The page returns to Dumbots' Configure (0x1D,
 * 0x0023CA40): we put the state we came from back the same frame.
 * - The first time (no online entry), dumbots_setup_load makes it with its defaults and asks 0x0023E5D0 for a
 *   map's default teams (a text bank the System Link menus don't load: item 61's halt): online_dumbots_defaults
 *   copies the solo setup instead (the game's own copy 0x0023ADF0), or with no solo setup adds Max# Players - 2
 *   bots the way the page's Num Bots does (0x0023BBA0: a kind the map has, the shorter team).
 * - The working copy's +0x2A0 IS the game's "Dumbots" flag [0x00862998]: a copy of the solo setup carries 1,
 *   which in System Link would turn Configure into Dumbots' and the match start into a local game's; it is put
 *   back to 0 after every load here.
 * - Most bots (+0x29C, the Num Bots row's top): Max# Players (Configure's own row, the value remembered at its
 *   build) - 2; a setup over it loses bots from the longer team's end, as the map fitting does.
 *
 * The match (net_bots.c plan_bots, the host): with an online setup, its teams' bots (team 1 the +0x2A4 list,
 * team 0 the +0x2B4 list, as the bot entries' 0x0023AC20 / 0x0023AD60 read them) up to the free places, the
 * longer team losing first; their classes by kind; the intelligence byte as Dumbots' (mp_match_setup reads
 * +0x296 into [0x00776563]). Without one: every free place, as before.
 *
 * RECOMP_ONLINE_DUMBOTS_ROW=0: no row (and no online setup used). */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "net_xnet.h"
#include "net_bots.h"
#include "mp_shared_config.h"
#include "online_dumbots.h"

#define MP_STATE       0x00849B84u
#define ST_JOIN        0x10u            /* the Join page, then the lobby (its Configure for the host) */
#define ST_CONFIGURE   0x12u            /* System Link's Configure */
#define ST_DUMBOT_CFG  0x1Au            /* the Dumbot Configure page */
#define ST_TEAM_GEN    0x1Bu
#define ST_DUMBOTS_CFG 0x1Du            /* Dumbots' Configure: where the page goes back to */
#define ST_QUESTION    0x26u            /* "save your changes?" */
#define ST_INTEL       0x2Au            /* the Intelligence page */
#define CTX            0x00776BE0u      /* Dumbots' setups context (0 outside Dumbots) */
#define CTX_SOLO       1u
#define CTX_ONLINE     0x10u
#define DUMBOTS_FLAG   0x00862998u      /* = the working copy's +0x2A0 */
#define WORK           0x008626F8u
#define LIST           0x008629D0u      /* begin, end */
#define ENTRY          0x2DCu
#define GAME_TYPE      0x00863D04u
#define HOST_FLAG      0x00862C5Cu
#define BLOCK_IN_USE   0x00862C84u      /* byte 0: Max# Players in use */
#define MAP_CURSOR     0x0077627Bu      /* the map list's map (Configure's, the page's save) */
#define MAP_INDEX      0x0077627Cu
#define KEY_DUMBOTS    0x005FAA10u      /* L"FT_Menu_local": the Welcome menu's "Dumbots" (text index 0xC7);
                                           L"FT_Menu_DumBots" 0x005FAA98 is the Dumbots page's "Solo" */
#define RET_ROW_LABEL  0x00245FADu      /* the Configure list's label look-up */
#define TEXT_TABLE     0x00849800u      /* -> one guest pointer per text index */
#define VT_BUTTON      0x005FA188u
#define CB_ALWAYS      0x001E32A0u      /* a row's "may change": yes */
#define CB_DUMBOT_PAGE 0x00290A40u
#define RET_RESET_ROW  0x00291C2Bu      /* Reset to Default's 0x00244870 returns here */
#define REFS           0x10000000u      /* our button's references: never 0, never freed */

extern void sub_0024EDF0(void);         /* the game's malloc (cdecl size) */
extern void sub_00244870(void);         /* a Configure row into the list (ecx = row, esi = the rows' vector) */
extern void sub_0023B4B0(void);         /* dumbots_setup_load (eax = map) */
extern void sub_0023ADF0(void);         /* a setup's copy (eax = from, esi = to; the team lists deep) */
extern void sub_0023BBA0(void);         /* a bot of a kind the map has into a team list (cdecl, the list) */
extern void sub_00208AA0(void);         /* the menus' camera / page step (cdecl, n) */

typedef struct { uint32_t eax, ecx, edx, ebx, esi, edi, ebp, esp; } Regs;

static void regs_save(Regs *r)
{
    r->eax = g_eax; r->ecx = g_ecx; r->edx = g_edx; r->ebx = g_ebx;
    r->esi = g_esi; r->edi = g_edi; r->ebp = g_ebp; r->esp = g_esp;
}

static void regs_restore(const Regs *r)
{
    g_eax = r->eax; g_ecx = r->ecx; g_edx = r->edx; g_ebx = r->ebx;
    g_esi = r->esi; g_edi = r->edi; g_ebp = r->ebp; g_esp = r->esp;
}

static void push(uint32_t v)
{
    g_esp -= 4;
    MEM32(g_esp) = v;
}

static int ok(uint32_t a)
{
    return a >= 0x00010000u && a < 0x84000000u;
}

static int s_on = -1;
static uint32_t s_block;                /* our button (0x10) and row (0x10) */
static uint32_t s_players_val;          /* Configure's Max# Players value (the map record's byte 0) */
static DWORD s_players_at;
static int s_pressed, s_open;
static uint32_t s_back_state, s_old_ctx;

static int row_on(void)
{
    if (s_on < 0) {
        const char *e = getenv("RECOMP_ONLINE_DUMBOTS_ROW");
        s_on = !(e && *e == '0');
        fprintf(stderr, "[ODBOTS] the online Dumbots row %s\n", s_on ? "on" : "off (RECOMP_ONLINE_DUMBOTS_ROW=0)");
    }
    return s_on;
}

/* Configure in an online game this copy hosts or is about to host (not Dumbots). */
static int online_configure(void)
{
    const uint32_t st = MEM32(MP_STATE);
    return row_on() && net_system_link() && net_bots_on() && MEM32(GAME_TYPE) == 2u && !MEM8(DUMBOTS_FLAG)
        && (st == ST_CONFIGURE || (st == ST_JOIN && MEM8(HOST_FLAG)));
}

static uint32_t find_entry(uint32_t ctx, uint32_t key, int any_key)
{
    const uint32_t b = MEM32(LIST), e = MEM32(LIST + 4u);
    uint32_t a, other = 0;
    if (!ok(b) || e < b || (e - b) / ENTRY > 64u)
        return 0;
    for (a = b; a + ENTRY <= e; a += ENTRY)
        if (MEM32(a) == ctx) {
            if (MEM32(a + 4u) == key)
                return a;
            if (!other)
                other = a;
        }
    return any_key ? other : 0;
}

static int vec_len(uint32_t v)
{
    const uint32_t b = MEM32(v + 4u), e = MEM32(v + 8u);
    return ok(b) && e >= b && (e - b) / 4u <= 64u ? (int)((e - b) / 4u) : 0;
}

/* Max# Players for the online most: Configure's own value (fresh), else the block in use. */
static int players(void)
{
    int p = 0;
    if (s_players_val && GetTickCount() - s_players_at < 5000u)
        p = (int8_t)MEM8(s_players_val);
    if (p < 2 || p > 16)
        p = (int8_t)MEM8(BLOCK_IN_USE);
    return p < 2 || p > 16 ? 16 : p;
}

static int most_bots(void)
{
    const int m = players() - 2;
    return m < 0 ? 0 : m > 15 ? 15 : m;
}

/* The working copy's teams cut to most (the longer team's last first) and +0x295 / +0x29C set. */
static int fit_most(uint32_t p, int most)
{
    int n[2] = { vec_len(p + 0x2A4u), vec_len(p + 0x2B4u) }, cut = 0;
    while (n[0] + n[1] > most) {
        int t = n[1] < n[0] ? 0 : 1;
        if (!n[t])
            t ^= 1;
        MEM32(p + (t ? 0x2B4u : 0x2A4u) + 8u) -= 4u;
        n[t]--;
        cut++;
    }
    MEM8(p + 0x295u) = (uint8_t)(n[0] + n[1]);
    MEM32(p + 0x29Cu) = (uint32_t)most;
    return cut;
}

void online_dumbots_players_row(uint32_t value)
{
    if (ok(value)) {
        s_players_val = value;
        s_players_at = GetTickCount();
    }
}

static uint32_t block(void)
{
    Regs r;
    if (s_block)
        return s_block;
    regs_save(&r);
    push(0x20u);
    push(0);                            /* return address: the callee's ret pops it */
    sub_0024EDF0();
    s_block = ok(g_eax) ? g_eax : 0;
    regs_restore(&r);
    if (s_block)
        memset((void *)XBOX_PTR(s_block), 0, 0x20u);
    return s_block;
}

/* At Reset to Default's row (sub_00244870_enter, return 0x00291C2B): our Dumbots row goes in first. */
void online_dumbots_before_reset_row(void)
{
    static int logged;
    uint32_t btn, row;
    Regs r;
    if (MEM32(g_esp) != RET_RESET_ROW || !online_configure() || !block())
        return;
    btn = s_block;
    row = s_block + 0x10u;
    MEM32(btn) = VT_BUTTON;
    if (MEM32(btn + 4u) < REFS)
        MEM32(btn + 4u) = REFS;
    MEM32(btn + 8u) = CB_DUMBOT_PAGE;
    MEM8(btn + 0xCu) = 0;
    MEM32(row) = btn;
    MEM32(row + 4u) = KEY_DUMBOTS;
    MEM32(row + 8u) = CB_ALWAYS;
    MEM32(row + 0xCu) = 0xFu;
    regs_save(&r);
    g_ecx = row;                        /* esi: the rows' vector, as the game's own call has it */
    push(0);
    sub_00244870();
    regs_restore(&r);
    if (!logged) {
        logged = 1;
        fprintf(stderr, "[ODBOTS] X Configure: the Dumbots row (state 0x%X)\n", MEM32(MP_STATE));
    }
}

/* The row's label: the Welcome menu's own "Dumbots" (text index 0xC7, the player's language), whatever the list's
 * look-up of its key found. */
uint32_t online_dumbots_label(uint32_t ret, uint32_t key)
{
    uint32_t t;
    if (ret != RET_ROW_LABEL || key != KEY_DUMBOTS || !s_block || !ok(t = MEM32(TEXT_TABLE)))
        return 0;
    t = MEM32(t + 4u * 0xC7u);
    return ok(t) ? t : 0;
}

int online_dumbots_pressed(void)
{
    if (!online_configure())
        return 0;
    s_pressed = 1;
    return 1;
}

static void page_step(uint32_t n)
{
    Regs r;
    regs_save(&r);
    push(n);
    push(0);
    sub_00208AA0();
    regs_restore(&r);
}

static void load(int map)
{
    Regs r;
    regs_save(&r);
    g_eax = (uint32_t)map;
    push(0);
    sub_0023B4B0();
    regs_restore(&r);
}

static void open_page(void)
{
    const int map = (int8_t)MEM8(MAP_CURSOR);
    int had, most, cut;
    if (map < 0 || map > 31)
        return;
    s_back_state = MEM32(MP_STATE);
    s_old_ctx = MEM32(CTX);
    MEM32(CTX) = CTX_ONLINE;
    had = find_entry(CTX_ONLINE, mpcfg_bots_key(map), 0) != 0;
    load(map);
    MEM8(DUMBOTS_FLAG) = 0;
    most = most_bots();
    cut = fit_most(WORK, most);
    fprintf(stderr, "[ODBOTS] the online Dumbots page (map %d, %s): %d + %d bots, intelligence %d, most %d "
            "(Max# Players %d)%s\n", map, had ? "the online setup" : "made now", vec_len(WORK + 0x2B4u),
            vec_len(WORK + 0x2A4u), (int8_t)MEM8(WORK + 0x296u), most, players(), cut ? ", over it: cut" : "");
    fflush(stderr);
    MEM32(MP_STATE) = ST_DUMBOT_CFG;
    page_step(4);
    page_step(0x23);
    s_open = 1;
}

static void close_page(const char *how)
{
    MEM32(CTX) = s_old_ctx;
    MEM8(DUMBOTS_FLAG) = 0;
    s_open = 0;
    fprintf(stderr, "[ODBOTS] the online Dumbots page closed (%s): back to state 0x%X\n", how, MEM32(MP_STATE));
    fflush(stderr);
}

void online_dumbots_after(void)
{
    uint32_t st;
    if (s_pressed) {
        s_pressed = 0;
        if (!s_open)
            open_page();
        return;
    }
    if (!s_open)
        return;
    st = MEM32(MP_STATE);
    if (st == ST_DUMBOTS_CFG) {
        MEM32(MP_STATE) = s_back_state;
        close_page("the page's own way back");
    } else if (st != ST_DUMBOT_CFG && st != ST_TEAM_GEN && st != ST_QUESTION && st != ST_INTEL) {
        close_page("left another way");
    }
}

/* dumbots_setup_load made the online entry: its teams from the solo setup, else bots of our own. */
int online_dumbots_defaults(void)
{
    const int map = (int8_t)MEM8(MAP_INDEX);
    uint32_t solo;
    Regs r;
    if (MEM32(CTX) != CTX_ONLINE)
        return 0;
    solo = find_entry(CTX_SOLO, mpcfg_bots_key(map), 1);
    if (solo) {
        regs_save(&r);
        g_eax = solo + 8u;
        g_esi = WORK;
        push(0);
        sub_0023ADF0();
        regs_restore(&r);
        MEM8(DUMBOTS_FLAG) = 0;
        fprintf(stderr, "[ODBOTS] the online setup made from the solo setup (key %u): %d + %d bots\n",
                MEM32(solo + 4u), vec_len(WORK + 0x2B4u), vec_len(WORK + 0x2A4u));
    } else {
        const int n = most_bots();
        int i;
        for (i = 0; i < n; i++) {
            const uint32_t v = vec_len(WORK + 0x2A4u) <= vec_len(WORK + 0x2B4u) ? WORK + 0x2A4u : WORK + 0x2B4u;
            regs_save(&r);
            push(v);
            push(0);
            sub_0023BBA0();
            regs_restore(&r);
        }
        MEM8(WORK + 0x295u) = (uint8_t)(vec_len(WORK + 0x2A4u) + vec_len(WORK + 0x2B4u));
        fprintf(stderr, "[ODBOTS] the online setup made (no solo setup): %d + %d bots\n", vec_len(WORK + 0x2B4u),
                vec_len(WORK + 0x2A4u));
    }
    fflush(stderr);
    return 1;
}

int online_dumbots_setup(OnlineBotsSetup *out)
{
    const int map = (int8_t)MEM8(MAP_INDEX);
    uint32_t e, p;
    int t, k, total;
    if (!row_on() || map < 0)
        return 0;
    e = find_entry(CTX_ONLINE, mpcfg_bots_key(map), 1);
    if (!e)
        return 0;
    p = e + 8u;
    for (t = 0; t < 2; t++) {
        const uint32_t v = p + (t ? 0x2A4u : 0x2B4u), b = MEM32(v + 4u);
        out->n[t] = vec_len(v) > 15 ? 15 : vec_len(v);
        for (k = 0; k < out->n[t]; k++)
            out->kind[t][k] = (uint8_t)MEM32(b + 4u * (uint32_t)k);
    }
    total = (int8_t)MEM8(p + 0x295u);
    while (out->n[0] + out->n[1] > total && out->n[0] + out->n[1] > 0) {
        t = out->n[0] < out->n[1] ? 1 : 0;   /* the longer team loses first */
        if (!out->n[t])
            t ^= 1;
        out->n[t]--;
    }
    out->intelligence = (int8_t)MEM8(p + 0x296u);
    return 1;
}
