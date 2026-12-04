/*
 * The game's four fonts (aid\font\<Font>\default.bin), read from the player's
 * own game folder for the 1.0.0 menus' game-style pages
 * (docs/research/menus-1.0.0/a-page-kit.md 5-6): glyph boxes and metrics, the
 * character map, the 8-bit grey atlas. Plain memory and caff.h's file reading
 * only (no guest, no window), so it links into the stand-alone test
 * (tests/game_font) and builds on Linux. A loaded font is never changed: any
 * thread may read it. Nothing read here goes into the repo (SPEC 3.3).
 *
 * Placing a glyph as the game does (text_place_glyphs 0x003D30C0; s = the
 * text's scale, text units to screen):
 *   quad top-left = pen + (off_x, off_y) x s, size (w, h) x s, textured from
 *   (u0, v0) to (u1, v1); then pen x += advance x s (+ the text's own letter
 *   spacing). With the pen on the baseline instead, the top is pen y - ascent x s.
 *   A space moves the pen space_width x s (not the space glyph's advance), a
 *   line break line_height x s down. A code the font lacks draws the glyph of
 *   `fallback` (U+25A1, a box), as U+9589 "close" did in to-do 298.
 */
#ifndef GAME_FONT_H
#define GAME_FONT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The four fonts' names (the folder below aid\font). */
#define GAME_FONT_TEXT          "ConkerFont"            /* Latin text */
#define GAME_FONT_TITLE         "FrontendTitle"         /* Latin titles */
#define GAME_FONT_TEXT_JA       "ConkerFontJapanese"    /* Japanese text */
#define GAME_FONT_TITLE_JA      "FrontendTitleJapanese" /* Japanese titles */

#define GAME_FONT_UV_RANGE      16384   /* the boxes' normalised space */
#define GAME_FONT_CHARMAP_SLOTS 2048

enum {
    GAME_FONT_OK       = 0,
    GAME_FONT_E_ARGS   = -1,    /* no font name, or one that isn't a plain name */
    GAME_FONT_E_OPEN   = -2,    /* the file is missing or can't be read */
    GAME_FONT_E_LAYOUT = -3,    /* not a font laid out as the game's four are */
    GAME_FONT_E_NOMEM  = -4
};

typedef struct {
    int8_t   off_x, off_y;      /* quad's top-left from the pen, text units */
    uint8_t  w, h;              /* quad size, text units (= the box's atlas pixels) */
    int16_t  advance;           /* pen step after it, text units */
    int16_t  ascent;            /* baseline to the quad's top, text units */
    int16_t  kern;              /* the game's kerning list; -1 (none) in all four */
    uint16_t raw_u0, raw_u1, raw_v0, raw_v1;    /* the box, 0..GAME_FONT_UV_RANGE */
    /* The texel coordinates the game gives the GPU for this linear texture
     * (raw x (size - 1) / 16384, the far edges stretched 0.3 and v0 pulled in
     * 0.3); divided by atlas_w / atlas_h they are the 0..1 UVs. */
    float    u0, v0, u1, v1;
    int16_t  px0, py0, px1, py1;  /* the box in atlas pixels, first and last */
    uint8_t  drawable;          /* 0: no box (the spaces U+0020, U+00A0, U+3000) */
} GameFontGlyph;

typedef struct {
    uint16_t code, glyph;       /* 0xFFFF 0xFFFF: empty */
} GameFontSlot;

typedef struct GameFont {
    char            name[32];
    uint32_t        glyph_count;
    const GameFontGlyph *glyphs;
    int32_t         line_height;    /* text units from one line to the next */
    int32_t         space_width;    /* pen step of a space */
    uint32_t        fallback;       /* drawn for a missing code (U+25A1) */
    uint32_t        max_probes;     /* the charmap lookup's limit, as the game's */
    uint32_t        atlas_w, atlas_h;
    const uint8_t  *atlas;          /* atlas_w x atlas_h, rows top down, white on black */
    GameFontSlot    charmap[GAME_FONT_CHARMAP_SLOTS];   /* as stored */
    uint8_t        *file_;          /* private: the file the atlas points into */
} GameFont;

/* One line, for logs and messages. */
const char *game_font_strerror(int err);

/* Font `name` (GAME_FONT_*) from the game in `game_dir` (its dvddata\aid\font,
 * or aid\font). *out is freed with game_font_free. GAME_FONT_OK or
 * GAME_FONT_E_*; `why` (optional) gets a short reason. */
int  game_font_load(const char *game_dir, const char *name, GameFont **out,
                    char *why, size_t why_cap);
/* The same from a font file already in memory (the bytes are copied). */
int  game_font_parse(const uint8_t *file, size_t n, const char *name, GameFont **out,
                     char *why, size_t why_cap);
void game_font_free(GameFont *f);

/* The glyph index of `code`, or -1: the game's lookup (double hashing over
 * the 2048 slots, at most max_probes tries), so it finds exactly what the
 * game finds. */
int  game_font_find(const GameFont *f, uint32_t code);

/* The pen step for `code` in text units, as the game moves it: a space
 * space_width, a glyph its advance, a missing code the fallback's advance
 * (0 when the fallback is missing too). Line breaks and tabs are the
 * caller's. Letter spacing is not included. */
int  game_font_advance(const GameFont *f, uint32_t code);

/* The next code point of a UTF-8 string, moving *s past it; 0 at the end. A
 * broken sequence gives U+FFFD and moves one byte. */
uint32_t game_font_utf8_next(const char **s);

/* The different code points of `utf8` the font has no glyph for, in order of
 * first use, the first `max` into `out` (may be NULL). Spaces, tabs and line
 * breaks need none. Returns how many in all (0: the font draws it all). */
size_t game_font_missing(const GameFont *f, const char *utf8, uint32_t *out, size_t max);

#ifdef __cplusplus
}
#endif

#endif /* GAME_FONT_H */
