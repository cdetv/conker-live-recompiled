/* Lockstep test runs (to-do 488: does a differently compiled conker.exe play the same game?).
 *
 * RECOMP_LOCKSTEP=1 (tests only; off = nothing here runs): every frame counts as exactly one tick of the frame rate's
 * clock, however long it really took (lockstep_vblanks, used by sub_00378620_enter), and wherever the game starts its
 * clock over (its reset flag [0x007FA23C], at a level's start) the running clocks and both random generators start from
 * fixed values. Two runs that press nothing then play the same frames, so two builds can be compared frame by frame:
 * a [LOCK] line per frame has the game's own frame number, the level, how many characters there are, a hash of all
 * their places and headings (every bit counts), the player's place as raw bits and the random generators' state.
 * Compared by scripts/test/performance/lockstep_compare.py. Never on in a player's game: nothing but the environment
 * turns it on. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "recomp_types.h"
#include "lockstep.h"

#define RESET_FLAG   0x007FA23Cu        /* u8: the clock starts over (frame_timer_update) */
#define RESET_FRAMES 0x008758BCu        /* reset frames left */
#define FRAME_NO     0x007F9F60u        /* frames since the clock started over */
#define LEVEL        0x007FA1F8u
#define CHARS        0x0084A5F8u        /* -> 0x81 characters of 0x6D0 bytes, in use when +0x64 is not 0 */
#define CHAR_SIZE    0x6D0u
#define CHAR_COUNT   0x81u
#define R250_READY   0x0084B574u        /* the game's own generator 0x003E2480: 249 words, two places in them */
#define R250_A       0x008814C0u
#define R250_B       0x008814C4u
#define R250_TABLE   0x008814C8u
#define R250_SEED    0x00819B80u

extern void sub_00479B32(void);         /* the C library's per-thread data; +0x14 rand()'s state */

static int on(void)
{
    static int v = -1;
    if (v < 0) {
        const char *e = getenv("RECOMP_LOCKSTEP");
        v = e ? atoi(e) : 0;
        if (v)
            fprintf(stderr, "[LOCK] every frame counts as %d tick(s) of the clock (test runs only)\n", v);
    }
    return v;
}

int lockstep_vblanks(void)
{
    return on();
}

static uint32_t thread_data(void)
{
    const uint32_t a = g_eax, c = g_ecx, d = g_edx, b = g_ebx, si = g_esi, di = g_edi, bp = g_ebp, sp = g_esp;
    uint32_t out;
    g_esp -= 4;
    MEM32(g_esp) = 0;                   /* a return address for its ret */
    sub_00479B32();
    out = g_eax;
    g_eax = a; g_ecx = c; g_edx = d; g_ebx = b; g_esi = si; g_edi = di; g_ebp = bp; g_esp = sp;
    return out;
}

static uint32_t hash(uint32_t h, uint32_t v)
{
    int i;
    for (i = 0; i < 4; i++, v >>= 8)
        h = (h ^ (v & 0xFFu)) * 16777619u;
    return h;
}

/* The game thread, at the start of every frame (sub_002A7B60_enter), before the clock moves. */
void lockstep_frame(void)
{
    uint32_t chars, i, n = 0, h = 2166136261u, g = 2166136261u, td;

    if (!on())
        return;
    if (MEM8(RESET_FLAG) || MEM32(RESET_FRAMES)) {
        uint32_t x = 1u, mask = 0xFFFFFFFFu, bit = 0x80000000u, k;
        td = thread_data();
        if (td)
            MEM32(td + 0x14u) = 1u;
        for (i = 0; i < 249u; i++) {    /* its own first filling (0x003E23D0), from a fixed seed */
            x = x * 0x41C64E6Du + 0x3039u;
            MEM32(R250_TABLE + 4u * (248u - i)) = x;
        }
        for (k = 3; bit; k += 7, bit >>= 1, mask >>= 1)
            MEM32(R250_TABLE + 4u * k) = (MEM32(R250_TABLE + 4u * k) & mask) | bit;
        MEM32(R250_SEED) = x;
        MEM32(R250_A) = 0u;
        MEM32(R250_B) = 0x67u;
        MEM32(R250_READY) = 1u;
        MEM32(0x007FA244u) = 0u;        /* ticks since the start */
        MEM32(0x007F9F34u) = 0u;        /* the 30 Hz counter */
        MEM8(0x007F9F20u) = 0;          /* the last steps' history */
        MEM8(0x007F9F21u) = 0;
        return;
    }
    chars = MEM32(CHARS);
    if (!chars)
        return;
    for (i = 0; i < CHAR_COUNT; i++) {
        const uint32_t c = chars + i * CHAR_SIZE;
        if (!MEM32(c + 0x64u))
            continue;
        n++;
        h = hash(hash(hash(hash(hash(h, i), MEM32(c + 0x78u)), MEM32(c + 0x7Cu)), MEM32(c + 0x80u)), MEM32(c + 0x114u));
    }
    for (i = 0; i < 249u; i++)
        g = (g ^ MEM32(R250_TABLE + 4u * i)) * 16777619u;
    td = thread_data();
    fprintf(stderr, "[LOCK] %u lv %02X n %u h %08X p %08X %08X %08X r %08X %08X\n", MEM32(FRAME_NO), MEM32(LEVEL) & 0xFFu,
            n, h, MEM32(chars + 0x78u), MEM32(chars + 0x7Cu), MEM32(chars + 0x80u), g ^ MEM32(R250_A),
            td ? MEM32(td + 0x14u) : 0u);
}
