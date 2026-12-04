/*
 * The game's fonts, read from the player's game folder. See game_font.h.
 *
 * Layout (Conker-Glyph-Editor's notes, AS97GitHub, MIT: r3-looks.md C2;
 * checked on all four fonts 2026-12-02, and against the game's text code
 * 0x003D30C0 / 0x003D4270 / 0x003D4A50): a CAFF file (caff.h) of two plain
 * sections, .data starting "font" and .gpu = the atlas, W x H bytes of
 * linear 8-bit grey (W a multiple of 64: a linear texture's row pitch). The
 * font's fields sit at fixed file offsets (.data starts at 0x180 in all four):
 *   0x4C4 charmap (.data-relative)    0x4D4 glyph count    0x4D8 fallback
 *   0x4E4 the lookup's probe limit    0x4F0 glyph array (.data-relative)
 *   0x4F8 line height (i32)           0x4FC space width (i32)
 *   0x500 atlas W, H (u16)
 * A glyph record is 18 bytes: i8 off_x, off_y; u8 w, h; u16 u0, u1, v0, v1;
 * i16 advance, kern, ascent. The charmap is 2048 slots {u16 code, u16 glyph}
 * placed by double hashing (game_font_find).
 *
 * Nothing read is trusted: every offset and count is checked against the
 * file before use; a font that doesn't add up is GAME_FONT_E_LAYOUT.
 */
#include "game_font.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "caff.h"

#ifdef _WIN32
#define SEP "\\"
#else
#define SEP "/"
#endif

#define F_CHARMAP     0x4C4u
#define F_COUNT       0x4D4u
#define F_FALLBACK    0x4D8u
#define F_PROBES      0x4E4u
#define F_GLYPHS      0x4F0u
#define F_LINE        0x4F8u
#define F_SPACE       0x4FCu
#define F_ATLAS_SIZE  0x500u
#define F_END         0x504u                /* every field above lies below */
#define GLYPH_SIZE    18u
#define CHARMAP_BYTES (GAME_FONT_CHARMAP_SLOTS * 4u)
#define MAX_SIDE      4096u                 /* the GPU's largest texture */
#define EMPTY         0xFFFFu

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint16_t get16(const uint8_t *p)
{
    return (uint16_t)(p[0] | p[1] << 8);
}

static int fail(int err, char *why, size_t cap, const char *text)
{
    if (why && cap)
        snprintf(why, cap, "%s", text);
    return err;
}

const char *game_font_strerror(int err)
{
    switch (err) {
    case GAME_FONT_OK:       return "ok";
    case GAME_FONT_E_ARGS:   return "no font name, or not a plain one";
    case GAME_FONT_E_OPEN:   return "font file missing or unreadable";
    case GAME_FONT_E_LAYOUT: return "not a font laid out as the game's";
    case GAME_FONT_E_NOMEM:  return "out of memory";
    default:                 return "unknown error";
    }
}

/* One folder below aid\font: letters, digits and '_' only, so a name can't
 * reach outside it. */
static int plain_name(const char *name)
{
    size_t i;

    if (!name || !name[0])
        return 0;
    for (i = 0; name[i]; i++) {
        char c = name[i];
        if (i >= 31 || !((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
                         || (c >= '0' && c <= '9') || c == '_'))
            return 0;
    }
    return 1;
}

/* The pixel a box coordinate falls in: the editor's raw = (pixel + 0.5) x
 * 16384 / size, truncated, read back. */
static int16_t to_px(uint16_t raw, uint32_t size)
{
    uint32_t p = (uint32_t)raw * size / GAME_FONT_UV_RANGE;
    return (int16_t)(p < size ? p : size - 1);
}

static void glyph_read(GameFontGlyph *g, const uint8_t *p, uint32_t W, uint32_t H)
{
    const float k = 1.0f / GAME_FONT_UV_RANGE, w1 = (float)W - 1.0f, h1 = (float)H - 1.0f;

    memset(g, 0, sizeof *g);
    g->off_x = (int8_t)p[0];
    g->off_y = (int8_t)p[1];
    g->w = p[2];
    g->h = p[3];
    g->raw_u0 = get16(p + 4);
    g->raw_u1 = get16(p + 6);
    g->raw_v0 = get16(p + 8);
    g->raw_v1 = get16(p + 10);
    g->advance = (int16_t)get16(p + 12);
    g->kern = (int16_t)get16(p + 14);
    g->ascent = (int16_t)get16(p + 16);
    /* The game reads the box as signed: the spaces' mirrored pair (end =
     * 65536 - start, all >= 65496) is no box; real ones stay <= 16384. */
    g->drawable = (g->raw_u0 | g->raw_u1 | g->raw_v0 | g->raw_v1) < 0x8000;
    if (!g->drawable)
        return;
    /* What the game samples (0x003D3657), in texels of the linear texture. */
    g->u0 = (float)g->raw_u0 * k * w1;
    g->u1 = (float)g->raw_u1 * k * (w1 + 0.3f);
    g->v0 = (float)g->raw_v0 * k * (h1 - 0.3f);
    g->v1 = (float)g->raw_v1 * k * (h1 + 0.3f);
    g->px0 = to_px(g->raw_u0, W);
    g->px1 = to_px(g->raw_u1, W);
    g->py0 = to_px(g->raw_v0, H);
    g->py1 = to_px(g->raw_v1, H);
}

/* Parse `buf` (malloc'd, n bytes), which the font keeps (or which is freed
 * on failure). */
static int parse_owned(uint8_t *buf, size_t n, const char *name, GameFont **out, char *why,
                       size_t cap)
{
    CaffHeader h;
    GameFont *f = NULL;
    GameFontGlyph *gl = NULL;
    uint64_t data_end, at_glyphs, at_map, glyph_bytes;
    uint32_t W, H, count, i;
    char cwhy[96];
    int rc;

    if (caff_header_read(buf, n, &h, cwhy, sizeof cwhy)) {
        rc = fail(GAME_FONT_E_LAYOUT, why, cap, cwhy);
        goto out;
    }
    rc = GAME_FONT_E_LAYOUT;
    data_end = (uint64_t)h.data_offset + h.unpacked[0];
    if (h.sections != 2 || strcmp(h.name[1], ".gpu") || h.any_packed) {
        fail(rc, why, cap, "not the two plain sections .data and .gpu");
        goto out;
    }
    if (h.data_offset > F_CHARMAP || data_end < F_END || h.unpacked[0] < 4
        || memcmp(buf + h.data_offset, "font", 4)) {
        fail(rc, why, cap, "not a font (.data doesn't start with \"font\")");
        goto out;
    }
    W = get16(buf + F_ATLAS_SIZE);
    H = get16(buf + F_ATLAS_SIZE + 2);
    if (!W || !H || W > MAX_SIDE || H > MAX_SIDE || W % 64 || (uint64_t)W * H != h.unpacked[1]) {
        fail(rc, why, cap, "atlas size doesn't match the .gpu section");
        goto out;
    }
    count = get32(buf + F_COUNT);
    glyph_bytes = (uint64_t)count * GLYPH_SIZE;
    at_glyphs = (uint64_t)h.data_offset + get32(buf + F_GLYPHS);
    at_map = (uint64_t)h.data_offset + get32(buf + F_CHARMAP);
    if (!count || count >= EMPTY || at_glyphs < F_END || at_glyphs + glyph_bytes > data_end) {
        fail(rc, why, cap, "glyph count or array outside .data");
        goto out;
    }
    if (at_map < F_END || at_map + CHARMAP_BYTES > data_end
        || (at_map < at_glyphs + glyph_bytes && at_glyphs < at_map + CHARMAP_BYTES)) {
        fail(rc, why, cap, "charmap outside .data or over the glyphs");
        goto out;
    }

    rc = GAME_FONT_E_NOMEM;
    if (!(f = calloc(1, sizeof *f)) || !(gl = calloc(count, sizeof *gl))) {
        fail(rc, why, cap, "out of memory");
        goto out;
    }
    for (i = 0; i < GAME_FONT_CHARMAP_SLOTS; i++) {
        const uint8_t *s = buf + at_map + 4u * i;
        f->charmap[i].code = get16(s);
        f->charmap[i].glyph = get16(s + 2);
        if (f->charmap[i].code != EMPTY && f->charmap[i].glyph >= count) {
            rc = fail(GAME_FONT_E_LAYOUT, why, cap, "a charmap slot names a glyph past the end");
            goto out;
        }
    }
    for (i = 0; i < count; i++)
        glyph_read(&gl[i], buf + at_glyphs + (uint64_t)GLYPH_SIZE * i, W, H);

    snprintf(f->name, sizeof f->name, "%s", name ? name : "");
    f->glyph_count = count;
    f->glyphs = gl;
    f->line_height = (int32_t)get32(buf + F_LINE);
    f->space_width = (int32_t)get32(buf + F_SPACE);
    f->fallback = get32(buf + F_FALLBACK);
    f->max_probes = get32(buf + F_PROBES);
    if (f->max_probes > GAME_FONT_CHARMAP_SLOTS)     /* more only repeats slots */
        f->max_probes = GAME_FONT_CHARMAP_SLOTS;
    f->atlas_w = W;
    f->atlas_h = H;
    f->atlas = buf + data_end;                      /* .gpu follows .data */
    f->file_ = buf;
    *out = f;
    return GAME_FONT_OK;
out:
    free(gl);
    free(f);
    free(buf);
    return rc;
}

int game_font_parse(const uint8_t *file, size_t n, const char *name, GameFont **out, char *why,
                    size_t why_cap)
{
    uint8_t *buf;

    if (why && why_cap)
        why[0] = 0;
    if (!out)
        return fail(GAME_FONT_E_ARGS, why, why_cap, "no place for the font");
    *out = NULL;
    if (!file)
        return fail(GAME_FONT_E_ARGS, why, why_cap, "no bytes");
    if (!(buf = malloc(n ? n : 1)))
        return fail(GAME_FONT_E_NOMEM, why, why_cap, "out of memory");
    memcpy(buf, file, n);
    return parse_owned(buf, n, name, out, why, why_cap);
}

int game_font_load(const char *game_dir, const char *name, GameFont **out, char *why,
                   size_t why_cap)
{
    static const char *const subs[2] = { "dvddata" SEP "aid", "aid" };
    char path[1024];
    uint8_t *buf = NULL;
    size_t n = 0;
    int rc = CAFF_E_OPEN, i;

    if (why && why_cap)
        why[0] = 0;
    if (!out)
        return fail(GAME_FONT_E_ARGS, why, why_cap, "no place for the font");
    *out = NULL;
    if (!game_dir || !game_dir[0] || !plain_name(name))
        return fail(GAME_FONT_E_ARGS, why, why_cap, "no game folder or not a plain font name");
    /* The extracted game holds dvddata\aid; a bare copy of aid may hold it as is. */
    for (i = 0; i < 2 && rc == CAFF_E_OPEN; i++) {
        int len = snprintf(path, sizeof path, "%s" SEP "%s" SEP "font" SEP "%s" SEP "default.bin",
                           game_dir, subs[i], name);
        if (len < 0 || (size_t)len >= sizeof path)
            return fail(GAME_FONT_E_ARGS, why, why_cap, "game folder path too long");
        rc = caff_read_file(path, &buf, &n);
    }
    if (rc == CAFF_E_NOMEM)
        return fail(GAME_FONT_E_NOMEM, why, why_cap, "out of memory (or the file is huge)");
    if (rc) {
        if (why && why_cap)
            snprintf(why, why_cap, "no font file %s in the game folder", name);
        return GAME_FONT_E_OPEN;
    }
    return parse_owned(buf, n, name, out, why, why_cap);
}

void game_font_free(GameFont *f)
{
    if (!f)
        return;
    free((void *)f->glyphs);
    free(f->file_);
    free(f);
}

/* The game's lookup (0x003D4A50): slot = code + i x step for i = 1..limit,
 * step = ((code >> 5) + 1) % 0x7FF + 1, mod 2048; it doesn't stop at an
 * empty slot. 0xFFFF marks empty slots, so it is never a code. */
int game_font_find(const GameFont *f, uint32_t code)
{
    uint32_t step, i;

    if (!f || code >= EMPTY)
        return -1;
    step = ((code >> 5) + 1) % 0x7FFu + 1;
    for (i = 1; i <= f->max_probes; i++) {
        const GameFontSlot *s = &f->charmap[(code + step * i) & (GAME_FONT_CHARMAP_SLOTS - 1)];
        if (s->code == code)
            return s->glyph < f->glyph_count ? (int)s->glyph : -1;
    }
    return -1;
}

int game_font_advance(const GameFont *f, uint32_t code)
{
    int g;

    if (!f)
        return 0;
    if (code == ' ')                    /* the font's own, as 0x003D4270 */
        return f->space_width;
    if ((g = game_font_find(f, code)) < 0 && (g = game_font_find(f, f->fallback)) < 0)
        return 0;
    return f->glyphs[g].advance;
}

uint32_t game_font_utf8_next(const char **s)
{
    const unsigned char *p;
    uint32_t c, min;
    int n, i;

    if (!s || !*s || !**s)
        return 0;
    p = (const unsigned char *)*s;
    c = p[0];
    if (c < 0x80) {
        *s += 1;
        return c;
    }
    if (c >= 0xC2 && c <= 0xDF) {
        n = 1; c &= 0x1F; min = 0x80;
    } else if (c >= 0xE0 && c <= 0xEF) {
        n = 2; c &= 0x0F; min = 0x800;
    } else if (c >= 0xF0 && c <= 0xF4) {
        n = 3; c &= 0x07; min = 0x10000;
    } else {
        *s += 1;
        return 0xFFFD;
    }
    for (i = 1; i <= n; i++) {          /* a NUL stops it: not a continuation */
        if ((p[i] & 0xC0) != 0x80) {
            *s += 1;
            return 0xFFFD;
        }
        c = c << 6 | (p[i] & 0x3Fu);
    }
    if (c < min || c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF)) {
        *s += 1;
        return 0xFFFD;
    }
    *s += n + 1;
    return c;
}

size_t game_font_missing(const GameFont *f, const char *utf8, uint32_t *out, size_t max)
{
    uint32_t seen[0x10000 / 32], c;
    size_t total = 0, k;

    if (!f || !utf8)
        return 0;
    if (!out)
        max = 0;
    memset(seen, 0, sizeof seen);
    while ((c = game_font_utf8_next(&utf8))) {
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || game_font_find(f, c) >= 0)
            continue;
        if (c < 0x10000) {
            if (seen[c >> 5] >> (c & 31) & 1)
                continue;
            seen[c >> 5] |= 1u << (c & 31);
        } else {
            /* Past U+FFFF (never in a font: 16-bit codes) only the kept ones
             * are remembered: such a character past `max` counts per use. */
            for (k = 0; k < total && k < max && out[k] != c; k++)
                ;
            if (k < total && k < max)
                continue;
        }
        if (total < max)
            out[total] = c;
        total++;
    }
    return total;
}
