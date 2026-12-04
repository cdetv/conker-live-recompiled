/*
 * Game font reader test (1.0.0 menus, Phase 1): src/game_font.c.
 *
 *   game_font_test [--out <dir>] [<game dir>]
 *
 * Part 1, no game data: a made-up font read back field by field, the
 * lookup's probing and its limit, damaged copies refused (and none read
 * past: build with -DGAME_FONT_ASAN=ON), bad names and a missing file,
 * UTF-8 and the missing-characters helper.
 * Part 2, the player's game (the argument, or CONKER_GAME_DIR): all four
 * fonts against the counts and characters in
 * docs/research/menus-1.0.0/a-page-kit.md 5. With --out, each atlas and a
 * line of text placed by the glyph metrics are written as PNGs: made from
 * game data, so --out points into _work (SPEC 3.3).
 * Without a game folder it stops after part 1 with exit code 77 (ctest:
 * skipped).
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "caff.h"
#include "game_font.h"
#include "png_write.h"

static int s_fail;

#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); s_fail++; } } while (0)

static void put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, v); put16(p + 2, v >> 16); }

/* ── Part 1: a made-up font ────────────────────────────────────────────── */

#define MK_DATA   0x180u                    /* .data, as the game's */
#define MK_GLYPHS 0x508u
#define MK_COUNT  4u
#define MK_MAP    (MK_GLYPHS + MK_COUNT * 18u)
#define MK_DEND   (MK_MAP + 2048u * 4u + 4u)
#define MK_W      64u
#define MK_H      4u
#define MK_SIZE   (MK_DEND + MK_W * MK_H)

static uint32_t probe_slot(uint32_t code, uint32_t i)
{
    return (code + (((code >> 5) + 1) % 0x7FF + 1) * i) & 2047;
}

/* `code` -> `glyph` in the first free slot from probe `first` on. */
static void place(uint8_t *f, uint32_t code, uint32_t glyph, uint32_t first)
{
    uint32_t i, s;

    for (i = first; i <= 2048; i++) {
        s = probe_slot(code, i);
        if (f[MK_MAP + 4 * s] == 0xFF && f[MK_MAP + 4 * s + 1] == 0xFF) {
            put16(f + MK_MAP + 4 * s, code);
            put16(f + MK_MAP + 4 * s + 2, glyph);
            return;
        }
    }
}

static void mk_glyph(uint8_t *f, uint32_t i, int ox, int oy, int w, int h, uint32_t u0,
                     uint32_t u1, uint32_t v0, uint32_t v1, int adv, int ascent)
{
    uint8_t *p = f + MK_GLYPHS + 18 * i;

    p[0] = (uint8_t)ox; p[1] = (uint8_t)oy; p[2] = (uint8_t)w; p[3] = (uint8_t)h;
    put16(p + 4, u0); put16(p + 6, u1); put16(p + 8, v0); put16(p + 10, v1);
    put16(p + 12, (uint32_t)adv); put16(p + 14, 0xFFFF); put16(p + 16, (uint32_t)ascent);
}

static void mend_checksum(uint8_t *f)
{
    put32(f + 0x14, caff_checksum(f));
}

/* Glyphs: 0 'A', 1 'B' (on its 2nd probe), 2 the box U+25A1, 3 the space
 * (no box, advance 6 against the font's space width 5). */
static uint8_t *make_font(uint32_t probes)
{
    uint8_t *f = calloc(1, MK_SIZE);
    uint32_t i;

    if (!f)
        return NULL;
    memcpy(f, "CAFF28.01.05.0031", 17);
    put32(f + 0x38, MK_DATA);
    f[0x3D] = 2;
    memcpy(f + 0x40, ".data", 5);
    put32(f + 0x50, MK_DEND - MK_DATA);
    put32(f + 0x64, MK_DEND - MK_DATA);
    memcpy(f + 0x68, ".gpu", 4);
    put32(f + 0x78, MK_W * MK_H);
    put32(f + 0x8C, MK_W * MK_H);
    memcpy(f + MK_DATA, "font", 4);
    put32(f + 0x4C4, MK_MAP - MK_DATA);
    put32(f + 0x4D4, MK_COUNT);
    put32(f + 0x4D8, 0x25A1);
    put32(f + 0x4E4, probes);
    put32(f + 0x4F0, MK_GLYPHS - MK_DATA);
    put32(f + 0x4F8, 7);
    put32(f + 0x4FC, 5);
    put16(f + 0x500, MK_W);
    put16(f + 0x502, MK_H);
    /* raw = (pixel + 0.5) x 16384 / size: 'A' = pixels 2..9 x 0..3 */
    mk_glyph(f, 0, 1, 2, 8, 4, 640, 2432, 2048, 14336, 9, 3);
    mk_glyph(f, 1, 0, 2, 6, 4, 2944, 4224, 2048, 14336, 7, 3);
    mk_glyph(f, 2, 0, 1, 5, 4, 8320, 9344, 2048, 14336, 8, 4);
    mk_glyph(f, 3, -56, -25, 0, 0, 32, 65504, 34, 65502, 6, 55);
    memset(f + MK_MAP, 0xFF, 2048 * 4 + 4);
    place(f, 'A', 0, 1);
    place(f, 0x25A1, 2, 1);
    place(f, ' ', 3, 1);
    place(f, 'B', 1, 2);
    for (i = 0; i < MK_W * MK_H; i++)
        f[MK_DEND + i] = (uint8_t)(i * 7);
    mend_checksum(f);
    return f;
}

static int near(float a, float b) { return fabsf(a - b) < 1e-3f; }

static void test_made_up(void)
{
    uint8_t *f = make_font(2), *g = make_font(1);
    GameFont *font = NULL, *one = NULL;
    const GameFontGlyph *a;
    char why[128];

    if (!f || !g) {
        CHECK(!"out of memory");
        free(f); free(g);
        return;
    }
    CHECK(game_font_parse(f, MK_SIZE, "MadeUp", &font, why, sizeof why) == GAME_FONT_OK);
    if (!font) {
        printf("  made-up font refused: %s\n", why);
        free(f); free(g);
        return;
    }
    CHECK(!strcmp(font->name, "MadeUp"));
    CHECK(font->glyph_count == 4 && font->atlas_w == 64 && font->atlas_h == 4);
    CHECK(font->line_height == 7 && font->space_width == 5 && font->fallback == 0x25A1);
    CHECK(font->max_probes == 2);
    CHECK(font->atlas[0] == 0 && font->atlas[1] == 7 && font->atlas[255] == ((255 * 7) & 0xFF));
    CHECK(game_font_find(font, 'A') == 0);
    CHECK(game_font_find(font, 'B') == 1);          /* on its 2nd probe */
    CHECK(game_font_find(font, 0x25A1) == 2);
    CHECK(game_font_find(font, ' ') == 3);
    CHECK(game_font_find(font, 'C') == -1);
    CHECK(game_font_find(font, 0xFFFF) == -1);      /* the empty slots' code */
    CHECK(game_font_find(font, 0x1F600) == -1);
    CHECK(game_font_find(NULL, 'A') == -1);

    a = &font->glyphs[0];
    CHECK(a->off_x == 1 && a->off_y == 2 && a->w == 8 && a->h == 4);
    CHECK(a->advance == 9 && a->ascent == 3 && a->kern == -1 && a->drawable);
    CHECK(a->raw_u0 == 640 && a->raw_u1 == 2432 && a->raw_v0 == 2048 && a->raw_v1 == 14336);
    CHECK(a->px0 == 2 && a->px1 == 9 && a->py0 == 0 && a->py1 == 3);
    CHECK(near(a->u0, 640.0f / 16384 * 63) && near(a->u1, 2432.0f / 16384 * 63.3f));
    CHECK(near(a->v0, 2048.0f / 16384 * 2.7f) && near(a->v1, 14336.0f / 16384 * 3.3f));
    CHECK(!font->glyphs[3].drawable && font->glyphs[3].u1 == 0.0f);

    CHECK(game_font_advance(font, 'A') == 9);
    CHECK(game_font_advance(font, ' ') == 5);       /* the font's, not the glyph's 6 */
    CHECK(game_font_advance(font, 'C') == 8);       /* drawn as the fallback */

    /* The game's probe limit: 'B' sits deeper than 1. */
    CHECK(game_font_parse(g, MK_SIZE, "One", &one, NULL, 0) == GAME_FONT_OK);
    CHECK(one && game_font_find(one, 'B') == -1 && game_font_find(one, 'A') == 0);
    game_font_free(one);

    {
        uint32_t miss[4];
        size_t n = game_font_missing(font, "AB B\n\t\r A\xC3\xA9\xC3\xA9終A", miss, 4);
        CHECK(n == 2 && miss[0] == 0xE9 && miss[1] == 0x7D42);
        CHECK(game_font_missing(font, "A\xC3\xA9終", miss, 1) == 2 && miss[0] == 0xE9);
        CHECK(game_font_missing(font, "A\xC3\xA9終", NULL, 0) == 2);
        CHECK(game_font_missing(font, "BAA  B", miss, 4) == 0);
        CHECK(game_font_missing(font, "😀A😀", miss, 4) == 1 && miss[0] == 0x1F600);
        CHECK(game_font_missing(font, "\xFF", miss, 4) == 1 && miss[0] == 0xFFFD);
    }
    game_font_free(font);
    free(f);
    free(g);
}

/* A damaged copy (header checksum mended) must be refused with E_LAYOUT. */
static void refused(const char *what, uint32_t at, uint32_t v, int width)
{
    uint8_t *f = make_font(2);
    GameFont *font = NULL;
    char why[128] = "";
    int rc;

    if (!f)
        return;
    if (width == 4)
        put32(f + at, v);
    else if (width == 2)
        put16(f + at, v);
    else
        f[at] = (uint8_t)v;
    if (at != 0x14)
        mend_checksum(f);
    rc = game_font_parse(f, MK_SIZE, "Bad", &font, why, sizeof why);
    if (rc != GAME_FONT_E_LAYOUT || font) {
        printf("FAIL damaged font (%s): got %d, want %d\n", what, rc, GAME_FONT_E_LAYOUT);
        s_fail++;
    }
    game_font_free(font);
    free(f);
}

static void test_damaged(void)
{
    uint8_t *f = make_font(2);
    GameFont *font = NULL;
    uint32_t at, opened = 0, total = 0, miss[8];
    static const uint8_t vals[4] = { 0x00, 0x7F, 0x80, 0xFF };
    int k;

    refused("checksum", 0x14, 0x12345678, 4);
    refused("one section", 0x3D, 1, 1);
    refused("no font tag", MK_DATA, 'x', 1);
    refused("atlas not x64 wide", 0x500, 60, 2);
    refused("atlas taller than .gpu", 0x502, 5, 2);
    refused("no glyphs", 0x4D4, 0, 4);
    refused("glyph count 0xFFFF", 0x4D4, 0xFFFF, 4);
    refused("glyph count huge", 0x4D4, 0x7FFFFFFF, 4);
    refused("glyph array past .data", 0x4F0, MK_DEND, 4);
    refused("glyph array over the fields", 0x4F0, 0x300, 4);
    refused("charmap past .data", 0x4C4, MK_DEND - MK_DATA - 100, 4);
    refused("charmap over the glyphs", 0x4C4, MK_GLYPHS - MK_DATA + 18, 4);
    refused("charmap names glyph 9", MK_MAP + 4 * probe_slot('A', 1) + 2, 9, 2);
    if (!f)
        return;
    CHECK(game_font_parse(f, MK_SIZE - 1, "Short", &font, NULL, 0) == GAME_FONT_E_LAYOUT);
    CHECK(game_font_parse(f, 100, "Short", &font, NULL, 0) == GAME_FONT_E_LAYOUT && !font);
    CHECK(game_font_parse(NULL, 0, "None", &font, NULL, 0) == GAME_FONT_E_ARGS);

    /* Every byte of the header and the font's fields and records changed:
     * opened or refused, never a crash or a read past (ASan). */
    for (at = 0; at < MK_MAP + 64; at++) {
        if (at >= 0x180 && at < 0x4C0)
            continue;
        for (k = 0; k < 4; k++) {
            uint8_t keep = f[at];

            f[at] = vals[k];
            if (at < 0x14 || at >= 0x18)
                mend_checksum(f);
            total++;
            if (game_font_parse(f, MK_SIZE, "Fuzz", &font, NULL, 0) == GAME_FONT_OK) {
                opened++;
                game_font_find(font, 'A');
                game_font_find(font, font->fallback);
                game_font_advance(font, 'C');
                game_font_missing(font, "AB C\xC3\xA9", miss, 8);
                game_font_free(font);
                font = NULL;
            }
            f[at] = keep;
        }
    }
    mend_checksum(f);
    printf("damaged copies           %u tried, %u opened, the rest refused\n", total, opened);
    free(f);
}

static void test_names(void)
{
    GameFont *font = (GameFont *)1;
    char why[128];

    CHECK(game_font_load("x", "../ConkerFont", &font, NULL, 0) == GAME_FONT_E_ARGS && !font);
    CHECK(game_font_load("x", "Conker/Font", &font, NULL, 0) == GAME_FONT_E_ARGS);
    CHECK(game_font_load("x", "Conker Font", &font, NULL, 0) == GAME_FONT_E_ARGS);
    CHECK(game_font_load("x", "", &font, NULL, 0) == GAME_FONT_E_ARGS);
    CHECK(game_font_load("x", NULL, &font, NULL, 0) == GAME_FONT_E_ARGS);
    CHECK(game_font_load(NULL, "ConkerFont", &font, NULL, 0) == GAME_FONT_E_ARGS);
    CHECK(game_font_load("no such folder", GAME_FONT_TEXT, &font, why, sizeof why)
          == GAME_FONT_E_OPEN && !font);
    printf("missing file             %s\n", why);
}

static void test_utf8(void)
{
    static const uint32_t want[] = { 'A', 0xE9, 0x7D42, 0x1F600, 0xFFFD, 0xFFFD, 0xFFFD,
                                     0xFFFD, 0xFFFD, 0xFFFD, 'Z', 0xFFFD, 0xFFFD, 0 };
    /* A é 終 😀, then FF, an overlong C0 80, a surrogate ED A0 80, Z, a cut E7 B5 */
    const char *s = "A\xC3\xA9\xE7\xB5\x82\xF0\x9F\x98\x80\xFF\xC0\x80\xED\xA0\x80Z\xE7\xB5";
    size_t i;

    for (i = 0; i < sizeof want / sizeof *want; i++) {
        uint32_t c = game_font_utf8_next(&s);
        if (c != want[i]) {
            printf("FAIL utf8 #%u: U+%04X, want U+%04X\n", (unsigned)i, c, want[i]);
            s_fail++;
            break;
        }
    }
    CHECK(game_font_utf8_next(&s) == 0);
    CHECK(game_font_utf8_next(NULL) == 0);
}

/* ── Part 2: the game's four fonts ─────────────────────────────────────── */

typedef struct {
    const char *name;
    uint32_t count, w, h;
    int32_t line, space;
    int latin;
} Expect;

static const Expect s_fonts[4] = {
    { GAME_FONT_TEXT,     199,  256, 240, 37, 9, 1 },
    { GAME_FONT_TITLE,    123,  512, 203, 47, 9, 1 },
    { GAME_FONT_TEXT_JA,  1187, 1024, 772, 35, 9, 0 },
    { GAME_FONT_TITLE_JA, 370,  1024, 335, 45, 8, 0 },
};

static int write_png(const char *dir, const char *font, const char *what, uint32_t w,
                     uint32_t h, const uint8_t *px)
{
    char path[1024];
    uint8_t *png = NULL;
    size_t n = 0;
    int rc;

    snprintf(path, sizeof path, "%s/%s_%s.png", dir, font, what);
    rc = caff_make_parent_dirs(path) || png_encode(w, h, 1, px, &png, &n)
         || caff_write_file(path, png, n);
    free(png);
    if (rc)
        printf("  can't write %s\n", path);
    return rc;
}

/* A line of text placed as the game does (pen at the line's top, scale 1):
 * box pixels copied to pen + offset, pen moved by the advance. */
static void draw_line(const GameFont *f, const char *text, const char *dir)
{
    uint32_t W = 16, H = (uint32_t)f->line_height * 2, c, x, y;
    const char *s = text;
    uint8_t *img;
    int pen = 8;

    while ((c = game_font_utf8_next(&s)))
        W += (uint32_t)(game_font_advance(f, c) > 0 ? game_font_advance(f, c) : 0) + 2;
    if (!(img = calloc((size_t)W * H, 1)))
        return;
    for (s = text; (c = game_font_utf8_next(&s));) {
        int g = c == ' ' ? -1 : game_font_find(f, c);
        if (c != ' ' && g < 0)
            g = game_font_find(f, f->fallback);
        if (g >= 0 && f->glyphs[g].drawable) {
            const GameFontGlyph *gl = &f->glyphs[g];
            for (y = 0; y <= (uint32_t)(gl->py1 - gl->py0); y++)
                for (x = 0; x <= (uint32_t)(gl->px1 - gl->px0); x++) {
                    int dx = pen + gl->off_x + (int)x, dy = f->line_height / 2 + gl->off_y + (int)y;
                    if (dx >= 0 && dy >= 0 && (uint32_t)dx < W && (uint32_t)dy < H)
                        img[(size_t)dy * W + dx] = f->atlas[(size_t)(gl->py0 + y) * f->atlas_w
                                                            + gl->px0 + x];
                }
        }
        pen += game_font_advance(f, c);
    }
    write_png(dir, f->name, "line", W, H, img);
    free(img);
}

static void test_game_font(const char *game, const Expect *e, const char *out)
{
    GameFont *f = NULL;
    char why[160];
    uint32_t i, reached = 0, boxes = 0, wmatch = 0, hist[512] = { 0 }, base = 0;
    int g, rc;
    uint8_t *hit;

    rc = game_font_load(game, e->name, &f, why, sizeof why);
    if (rc) {
        printf("FAIL %s: %s (%s)\n", e->name, game_font_strerror(rc), why);
        s_fail++;
        return;
    }
    CHECK(f->glyph_count == e->count);
    CHECK(f->atlas_w == e->w && f->atlas_h == e->h);
    CHECK(f->line_height == e->line && f->space_width == e->space);
    CHECK(f->fallback == 0x25A1 && game_font_find(f, 0x25A1) >= 0);

    /* Every stored entry is found by the game's lookup, and every glyph has one. */
    hit = calloc(f->glyph_count, 1);
    for (i = 0; hit && i < GAME_FONT_CHARMAP_SLOTS; i++) {
        const GameFontSlot *s = &f->charmap[i];
        if (s->code == 0xFFFF)
            continue;
        if (game_font_find(f, s->code) != s->glyph) {
            printf("FAIL %s: U+%04X not found where it is stored\n", e->name, s->code);
            s_fail++;
        }
        reached += !hit[s->glyph];
        hit[s->glyph] = 1;
    }
    free(hit);
    CHECK(reached == f->glyph_count);

    /* Boxes inside the atlas, w x h = the box's pixels; the baseline (off_y +
     * ascent below the line's top) shared by most. */
    for (i = 0; i < f->glyph_count; i++) {
        const GameFontGlyph *gl = &f->glyphs[i];
        int b = gl->off_y + gl->ascent + 256;
        if (!gl->drawable)
            continue;
        boxes++;
        CHECK(gl->px0 <= gl->px1 && gl->py0 <= gl->py1);
        CHECK(gl->u1 <= (float)f->atlas_w && gl->v1 <= (float)f->atlas_h);
        wmatch += gl->w == gl->px1 - gl->px0 + 1 && gl->h == gl->py1 - gl->py0 + 1;
        hist[b < 0 ? 0 : b > 511 ? 511 : b]++;
    }
    for (i = 1; i < 512; i++)
        if (hist[i] > hist[base])
            base = i;
    g = game_font_find(f, ' ');
    CHECK(g >= 0 && !f->glyphs[g].drawable);
    /* Only the spaces have no box: U+0020, U+00A0 and (Japanese) U+3000. */
    for (i = 0, g = 0; i < GAME_FONT_CHARMAP_SLOTS; i++) {
        uint16_t c = f->charmap[i].code;
        if (c == 0xFFFF || f->glyphs[f->charmap[i].glyph].drawable)
            continue;
        g++;
        if (c != 0x20 && c != 0xA0 && c != 0x3000) {
            printf("FAIL %s: U+%04X has no box\n", e->name, c);
            s_fail++;
        }
    }
    CHECK(boxes + (uint32_t)g == f->glyph_count);
    for (i = 'A'; i <= 'Z'; i++)
        CHECK(game_font_find(f, i) >= 0);
    if (e->latin) {
        for (i = 'a'; i <= 'z'; i++)
            CHECK(game_font_find(f, i) >= 0);
        for (i = '0'; i <= '9'; i++)
            CHECK(game_font_find(f, i) >= 0);
    }
    printf("%-24s %4u glyphs, %4ux%-3u atlas, line %d, space %d, probes %u; "
           "w x h = box %u/%u, baseline %d for %u\n",
           e->name, f->glyph_count, f->atlas_w, f->atlas_h, f->line_height, f->space_width,
           f->max_probes, wmatch, boxes, (int)base - 256, hist[base]);
    if (out) {
        write_png(out, f->name, "atlas", f->atlas_w, f->atlas_h, f->atlas);
        draw_line(f, e->latin ? "The quick brown fox, 0123! \"/;={}\xC2\xAB\xC3\xB9\xC5\x93"
                              : "ABC \xE8\xA8\xAD\xE5\xAE\x9A\xE3\x82\x92\xE9\x96\x89\xE3\x81\x98"
                                "\xE3\x82\x8B \xE3\x82\xAA\xE3\x83\x97\xE3\x82\xB7\xE3\x83\xA7"
                                "\xE3\x83\xB3 \xE7\xB5\x82\xE4\xBA\x86", out);
    }
    game_font_free(f);
}

/* The characters a-page-kit.md 5 names. */
static void test_named_characters(const char *game)
{
    GameFont *t = NULL, *ti = NULL, *j = NULL, *tj = NULL;
    uint32_t miss[16];
    size_t n;

    game_font_load(game, GAME_FONT_TEXT, &t, NULL, 0);
    game_font_load(game, GAME_FONT_TITLE, &ti, NULL, 0);
    game_font_load(game, GAME_FONT_TEXT_JA, &j, NULL, 0);
    game_font_load(game, GAME_FONT_TITLE_JA, &tj, NULL, 0);
    if (!t || !ti || !j || !tj) {
        CHECK(!"a font didn't load");
    } else {
        /* FrontendTitleJapanese has the end words, ConkerFontJapanese lacks "close" */
        CHECK(game_font_find(tj, 0x7D42) >= 0 && game_font_find(tj, 0x4E86) >= 0);  /* 終了 */
        CHECK(game_font_missing(tj, "オプション チャプター ゲーム 終了", NULL, 0) == 0);
        CHECK(game_font_find(j, 0x9589) < 0);                                       /* 閉 */
        n = game_font_missing(j, "設定を閉じる", miss, 16);
        CHECK(n == 1 && miss[0] == 0x9589);
        CHECK(game_font_missing(j, "設定 表示 修正 追加 削除 選択 決定 画面 終了 ようこそ はい いいえ",
                                NULL, 0) == 0);
        /* FrontendTitle lacks " / ; = > _ { } « » ù œ È, ConkerFont „ “ œ */
        n = game_font_missing(ti, "Title \" / ; = > _ { } « » ù œ È", miss, 16);
        CHECK(n == 13 && miss[0] == '"' && miss[12] == 0xC8);
        CHECK(game_font_missing(t, "„Grüße“, œuvre, déjà, ¿Qué?, perché, Ça", miss, 16) == 3);
        CHECK(miss[0] == 0x201E && miss[1] == 0x201C && miss[2] == 0x153);
        printf("named characters         checked\n");
    }
    game_font_free(t);
    game_font_free(ti);
    game_font_free(j);
    game_font_free(tj);
}

int main(int argc, char **argv)
{
    const char *game = NULL, *out = NULL;
    int i;

    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--out") && i + 1 < argc)
            out = argv[++i];
        else
            game = argv[i];
    }
    if (!game || !game[0])
        game = getenv("CONKER_GAME_DIR");

    test_made_up();
    test_damaged();
    test_names();
    test_utf8();
    printf("made-up font, UTF-8      %s\n", s_fail ? "FAILED" : "ok");

    if (!game || !game[0]) {
        printf(s_fail ? "FAILED (%d)\n" : "game fonts skipped: no game folder "
               "(pass it, or -DCONKER_GAME_DIR / CONKER_GAME_DIR)\n", s_fail);
        return s_fail ? 1 : 77;
    }
    for (i = 0; i < 4; i++)
        test_game_font(game, &s_fonts[i], out);
    test_named_characters(game);
    printf(s_fail ? "FAILED (%d)\n" : "all passed\n", s_fail);
    return s_fail ? 1 : 0;
}
