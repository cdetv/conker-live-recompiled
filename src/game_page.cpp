/*
 * The game-style page kit (game_page.h; docs/menus-1.0.0.md Phase 1,
 * docs/research/menus-1.0.0/a-page-kit.md). Stage 1: the renderer, the Yes / No
 * question and the demo page.
 *
 * How the game draws a page's words (conker-notes "the text draw's arguments",
 * "the titles' drift"; checked in Ghidra 2026-12-02):
 *  - text draw 0x00248C10: scale s = size x style[+0x28] / 30 page units per font
 *    unit; the pen starts at (x - o, y + o), o = style[+0x10] x s (y up); a
 *    centred text first moves left by half its measured width (0x003D4F60).
 *  - letters 0x003D30C0: quad top-left = pen + (off_x, off_y) x s, (w, h) x s
 *    (game_font.h), corners in page units, y up; every x (offsets, widths,
 *    advances, spaces) times the letters' width factor [0x008076B4].
 *  - a drop shadow first (the main menu sets [0x0075E818]): black at the style's
 *    alpha, moved by the style's direction x (depth - its +0x70).
 *  - the glow wrapper 0x005FBD54 (draw 0x00248A50) sets per-corner callbacks:
 *    mode 1 / 3 the pulse 0x00248920: each corner's ALPHA times
 *    ((n + 1) x k x 127.5 + (1 - k) x 128) / 255, n = 2D value noise 0x00247BD0 at
 *    (seed + clock x 0.1 + x x 0.01, seed x 0.4 + y x 0.01 - clock), k = the
 *    wrapper's strength [+0x20]; mode 2 / 3 the drift 0x00248670: each corner +=
 *    k x 5.4 x noise1(seed + c x 0.05 + clock x 0.5) per axis. clock = the UI clock
 *    [0x00849C40] (seconds), seed [0x00849C38] 0. The 298 lines: mode 3, k 0.9;
 *    the Yes / No list: mode 1, k 0.5.
 *  - a list row 0x00249620 ('N' rows): colour from the style's plain colour to its
 *    lit one by the row's level L (0..1, eased by the list), moved by L x the style's
 *    [+0x48..], size x (1 + L / 8), alpha x (0.7 + 0.3 cos(clock x 7) x L), x moved
 *    left by (characters x size / 16).
 * We draw the same letters (the player's own font files, game_font.c; the sharp
 * 4x sheet of "Sharper Text and Buttons" when it is there) with the same maths
 * through ImGui draw lists, on the overlay thread. Page units: x right, y up, 0 in
 * the middle of the picture, scaled as the game's page is on the main menu
 * (GP_P11 / gp_p00 below).
 */
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wincodec.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

#include "imgui.h"
#include "backends/imgui_impl_dx11.h"
#include "game_page.h"
#include "game_font.h"
#include "menu_mouse.h"         /* overlay_title_font */
#include "settings.h"
extern "C" {                    /* a plain C header without its own guard */
#include "texkit.h"
}
#include "ui_text.h"
#include "prompt_set.h"

extern "C" const char *conker_GameDir(void);     /* main.c */
extern "C" void conker_PlayCueQueued(int cue);   /* recomp_manual.c */
extern "C" void conker_GamePageShade(float a);   /* recomp_manual.c: the game's page beneath */

/* ── Plumbing (overlay.cpp shows the page as MENU_GAME) ─────────────────── */

static GamePageFn volatile s_fn;
static void *volatile s_user;
static const char *volatile s_name;

extern "C" int game_page_open(GamePageFn fn, void *user, const char *name)
{
    if (!fn || overlay_game_page_up())
        return 0;
    s_fn = fn;
    s_user = user;
    s_name = name ? name : "?";
    if (!overlay_open_game_page()) {
        s_fn = NULL;
        return 0;
    }
    fprintf(stderr, "[GPAGE] open: %s\n", s_name);
    return 1;
}

static int s_building;                  /* a page's builder is running (overlay thread) */
static volatile LONG s_typing_at;       /* GetTickCount of the last on-screen keyboard frame */

extern "C" int game_page_open_over(GamePageFn fn, void *user, const char *name)
{
    if (!fn || (overlay_game_page_up() && !s_building))
        return 0;
    if (s_building) {                   /* to-do 354: from a page, in its place */
        fprintf(stderr, "[GPAGE] %s gives way to %s\n", s_name, name ? name : "?");
        s_fn = fn;
        s_user = user;
        s_name = name ? name : "?";
        return 1;
    }
    s_fn = fn;
    s_user = user;
    s_name = name ? name : "?";
    overlay_switch_game_page();
    fprintf(stderr, "[GPAGE] open (over a menu): %s\n", s_name);
    return 1;
}

extern "C" int game_page_building(void)
{
    return s_building;
}

extern "C" int game_page_typing(void)
{
    return s_fn && overlay_game_page_up() && GetTickCount() - (DWORD)s_typing_at < 250u;
}

extern "C" int game_page_up(void)
{
    return overlay_game_page_up();
}

extern "C" int game_page_is(GamePageFn fn)
{
    return fn && s_fn == fn && overlay_game_page_up();
}

extern "C" void game_page_close(void)
{
    overlay_close_game_page();
}

/* ── The look (read from the running game's 298 box: scripts\test\menus\probe298.py) ─ */

/* The main menu page's projection: the camera's P11 and P00 (they sway on the
 * boards, P11 1.52-1.62, P00 0.94-0.98, not together: read 1.5653 / 0.9829 and
 * 1.5774 / 0.9413; the middle here), page units at 0.1 / 70 of the focal length
 * (the page matrix 0x0024EC50: x 0.1, 70 in front); wider shapes widen (Hor+:
 * the same P11, P00 less, gp_p00). The letters' own width is times
 * (4 / 3) x P00 / P11 (0x003D2A40 sets [0x008076B4] = 4 / (3 x the camera's
 * +0x108), read 0.7956 = (4 / 3) x 0.9413 / 1.5774): at 16:9 the game's letters
 * are narrower than square, at 4:3 a third wider than at 16:9 (conker-notes). */
#define GP_P11        1.57f
#define GP_P00_169    (0.96f / 1.57f)
#define GP_UNIT       (0.1f / 70.0f)
#define GP_EYE        70.0f             /* the page's distance, page units x 10 */
#define GP_TEXT_DIV   30.0f             /* s = size x style[+0x28] / 30 */
#define GP_MP_WIDE    1.33f             /* the multiplayer boards' and HUD's letters, times the pages' width */
#define GP_DRIFT      5.4f
#define GP_HALO_A1    0.34f             /* the halo's near spots: strength, margin (text units) */
#define GP_HALO_M1    5.0f
#define GP_HALO_A2    0.16f             /* its wide faint ones */
#define GP_HALO_M2    36.0f

/* The main menu page's text style (the page's own, [page+0x20]; every text and
 * row of it): the plain colour +0x18 (RGB), drop shadow alpha +0x24 (drawn while
 * [0x0075E818] is set: it is on the main menu), size factor +0x28 1, the pen's
 * offset +0x10 24 (x s: the pen starts that far left and up), the lit colour
 * +0x3C (white), the lit move +0x48 (x 0, y 8, z 50: nearer), the lit ease +0x38
 * 0.1 s, the shadow's direction +0x68 / +0x6C and depth +0x70. */
static const float STY_RGB[3] = { 0.7098f, 0.7569f, 0.5922f };
static const float STY_LIT[3] = { 1.0f, 1.0f, 1.0f };
static const float STY_MOVE[3] = { 0.0f, 8.0f, 50.0f };
#define STY_SHADOW_A  0.9f
#define STY_PEN       24.0f
#define STY_EASE      0.1f
#define STY_SH_X      (-1.0f)
#define STY_SH_Y      1.0f
#define STY_SH_Z      3.5f

/* The 298 box (group 0x17): two lines (glow mode 3 strength 0.9, z 0) and the
 * sideways No / Yes list (glow mode 1 strength 0.5, z 3.49). The page's model is
 * per language: the sizes below (probe298.py with each language's quit page up,
 * 2026-12-02). Its rows stand at fixed places made for the game's own Yes / No
 * (en No 77.66 / Yes -93.86; de, fr 137.7 / -153.9; it 77.66 / -153.9); ours are
 * placed by their measured widths (any words: the setup's "Yeah, alright" / "Bug
 * off"), centred as a pair with QP_GAP x the rows' size between (the English box's
 * gap between its Yes and No). */
#define QP_LINE1_Y    82.69f
#define QP_LINE2_Y    (-12.59f)
#define QP_ROW_Z      3.492f
#define QP_NO_Y       (-176.6f)
#define QP_YES_Y      (-174.6f)
#define QP_GAP        1.8f
#define QP_FIT        0.9f              /* of the picture's width a line or the pair may take */

typedef struct {
    const char *code;
    float line, row;        /* sizes */
} QpLang;

static const QpLang s_qp_langs[] = {
    { "",   43.2f,  48.0f },
    { "de", 38.88f, 43.2f },
    { "fr", 38.88f, 43.2f },
    { "es", 38.88f, 38.88f },
    { "it", 38.88f, 43.2f },
    { "ja", 43.2f,  48.0f },
};
#define GP_BACKDROP_HALF 720.0f         /* Options' backdrop (298 uses it), opacity 1 */
#define GP_FADE_SEC   0.25f             /* 298's QP_FADE: 4 a second */
#define GP_ARM_SEC    0.25              /* to-do 272: overlay.cpp QUIT_ARM_SEC */

/* ── The frame ─────────────────────────────────────────────────────────── */

static struct {
    ID3D11Device *dev;
    unsigned w, h;
    float kx, ky;           /* pixels per page unit */
    float cx, cy;
    float clock;            /* the UI clock, seconds */
    float alpha;            /* the page's fade */
    float persp;            /* this text's nearness: x / y / size times this */
    float shade;            /* the backdrop's alpha this frame: the game's page gives way */
    float tx;               /* the letters' width factor, (4 / 3) x P00 / P11 */
    ImDrawList *dl;
    /* to-do 320: gp_page_column (the setup's pages on the left, Berri on the right) */
    float kx0, ky0;         /* kx, ky of the whole picture */
    float half;             /* the column's half width in its own units, 0 = the picture's */
    int   col;              /* a column is set this frame */
    float prompt_y;         /* to-do 355: gp_prompts_y's (0 = the page's bottom) */
    float prompt_w;         /* to-do 354: gp_prompts_fit's (0 = the column's) */
    float prompt_x;         /* to-do 367: gp_prompts_x's */
    int   prompt_lit;       /* ... gp_prompts_bright's */
    float prompt_k, prompt_gap; /* to-do 354: gp_prompts_size's (0 = as always) */
    const char *prompt_keys[8]; /* to-do 481: gp_prompts_keys' (NULL = the kit's key name) */
} s_f;

/* To-do 355 (the cheat menu's short list in the top right corner): this frame's prompts
 * at y (page units of the column), 0 = along the page's bottom as always. */
extern "C" void gp_prompts_y(float y)
{
    s_f.prompt_y = y;
}

/* To-do 354 (the Back + Start list's box, narrower than its column): this frame's prompts
 * shrink to fit `w` (page units of the column), 0 = as always. */
extern "C" void gp_prompts_fit(float w)
{
    s_f.prompt_w = w;
}

/* To-do 367 (the Servers page, its pane not quite in the picture's middle): see game_page.h. */
extern "C" void gp_prompts_x(float x)
{
    s_f.prompt_x = x;
}

extern "C" void gp_prompts_bright(void)
{
    s_f.prompt_lit = 1;
}

/* To-do 481: see game_page.h. */
extern "C" void gp_prompts_keys(const char *const *keys, int n)
{
    memset(s_f.prompt_keys, 0, sizeof s_f.prompt_keys);
    for (int i = 0; keys && i < n && i < 8; i++)
        s_f.prompt_keys[i] = keys[i];
}

extern "C" void gp_letters_169(void)
{
    s_f.tx = (4.0f / 3.0f) * GP_P00_169;
}

/* To-do 354 (the Back + Start list's prompts, the user 2026-12-05: "lower the size of and reduce
 * the gap between the select/back keybind text"): this frame's prompts at `k` of their size, `gap`
 * (page units of the column at full size; 54 as always) between one prompt and the next. */
extern "C" void gp_prompts_size(float k, float gap)
{
    s_f.prompt_k = k;
    s_f.prompt_gap = gap;
}

/* P00 at this picture shape: as the game's at 16:9, wider shapes Hor+ (the
 * same height, more across). */
static float gp_p00(float aspect)
{
    return GP_P11 * GP_P00_169 * (16.0f / 9.0f) / aspect;
}

/* Page units to pixels, with the text's nearness (z page units towards the eye:
 * everything about the middle times 70 / (70 - z x 0.1), as the page's camera). */
static ImVec2 to_px(float x, float y)
{
    return ImVec2(s_f.cx + x * s_f.kx * s_f.persp, s_f.cy - y * s_f.ky * s_f.persp);
}

/* Half the picture's width in page units (to-do 320: the column's, when one is set). */
static float page_half_width(void)
{
    if (s_f.half > 0.0f)
        return s_f.half;
    return s_f.kx > 0.0f ? s_f.cx / s_f.kx : 700.0f;
}

/* To-do 320: the page as a column (game_page.h). */
extern "C" void gp_page_column(float centre, float width, float scale)
{
    if (!s_f.dl || s_f.kx0 <= 0.0f)
        return;
    if (scale <= 0.0f)
        scale = 1.0f;
    s_f.cx = 0.5f * (float)s_f.w + centre * s_f.kx0;
    s_f.kx = s_f.kx0 * scale;
    s_f.ky = s_f.ky0 * scale;
    s_f.half = width > 0.0f ? 0.5f * width / scale : 0.0f;
    s_f.col = width > 0.0f;
}

extern "C" float gp_half_width(void)
{
    return page_half_width();
}

/* To-do 355: the rest of this frame's page `dy` page units (of the whole picture) higher. */
extern "C" void gp_page_lift(float dy)
{
    if (!s_f.dl)
        return;
    s_f.cy = 0.5f * (float)s_f.h - dy * s_f.ky0;
}

extern "C" float gp_picture_half_width(void)
{
    return s_f.kx0 > 0.0f ? 0.5f * (float)s_f.w / s_f.kx0 : 700.0f;
}

static float persp_of(float z)
{
    return GP_EYE / (GP_EYE - z * 0.1f);
}

/* ── Languages ─────────────────────────────────────────────────────────── */

static const struct { const char *name, *code; } s_langs[] = {
    { "english", "" }, { "german", "de" }, { "french", "fr" },
    { "spanish", "es" }, { "italian", "it" }, { "japanese", "ja" },
};
#define GP_LANGS ((int)(sizeof s_langs / sizeof *s_langs))
static int s_lang_force = -1;           /* the demo's L key; -1 = the Text language */

static int text_language(void)
{
    const char *n = settings_env_override("language") ? getenv("RECOMP_LANGUAGE")
                                                      : settings_get("language");
    for (int i = 0; n && i < GP_LANGS; i++)
        if (!_stricmp(n, s_langs[i].name))
            return i;
    return 0;
}

static int page_lang(void)
{
    return s_lang_force >= 0 ? s_lang_force : text_language();
}

extern "C" const char *gp_lang(void)
{
    return s_langs[page_lang()].code;
}

extern "C" const char *gp_tr(const char *en)
{
    const char *c = gp_lang();
    return prompt_words(*c ? ui_text_in(c, en) : en, 0);
}

static bool lang_ja(void)
{
    return !strcmp(gp_lang(), "ja");
}

/* ── GPU objects: a pixel shader for 8-bit sheets, samplers with mip levels ── */

static ID3D11Device *s_gpu_dev;
static ID3D11PixelShader *s_ps_r8;
static ID3D11SamplerState *s_samp;      /* linear, every mip level */
static ID3D11BlendState *s_blend_add;
static int s_gpu_state;                 /* 0 not made, 1 made, -1 failed */

template <class T> static void release(T *&p)
{
    if (p) {
        p->Release();
        p = NULL;
    }
}

/* ImGui's own shader multiplies the colour by the texture's RGBA; the font
 * sheets are one 8-bit channel (a 4096 x 3088 Japanese sheet: 12 MB, not 48), so
 * their texts draw with this one: the vertex colour, alpha x the sheet. */
static const char s_ps_src[] =
    "struct PS_INPUT { float4 pos : SV_POSITION; float4 col : COLOR0; float2 uv : TEXCOORD0; };\n"
    "sampler sampler0;\nTexture2D texture0;\n"
    "float4 main(PS_INPUT i) : SV_Target\n"
    "{ return float4(i.col.rgb, i.col.a * texture0.Sample(sampler0, i.uv).r); }\n";

static bool gpu_make(ID3D11Device *dev)
{
    ID3DBlob *code = NULL, *err = NULL;
    D3D11_SAMPLER_DESC sd = {};
    D3D11_BLEND_DESC bd = {};

    if (FAILED(D3DCompile(s_ps_src, sizeof s_ps_src - 1, "game_page", NULL, NULL, "main",
                          "ps_4_0", 0, 0, &code, &err))) {
        fprintf(stderr, "[GPAGE] pixel shader: %s\n",
                err ? (const char *)err->GetBufferPointer() : "D3DCompile failed");
        release(err);
        return false;
    }
    HRESULT hr = dev->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), NULL,
                                        &s_ps_r8);
    release(code);
    if (FAILED(hr))
        return false;
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.ComparisonFunc = D3D11_COMPARISON_ALWAYS;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(dev->CreateSamplerState(&sd, &s_samp)))
        return false;
    /* The halo adds light, as the game's screen glow does. */
    bd.RenderTarget[0].BlendEnable = TRUE;
    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    bd.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
    bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO;
    bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
    bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    return SUCCEEDED(dev->CreateBlendState(&bd, &s_blend_add));
}

/* Draw-list callback data: which sampler, and whether light is added. */
enum { CB_SHEET = 0, CB_ADD = 4, CB_IMGUI = 8, CB_MIPS = 16 };

static void cb_state(const ImDrawList *, const ImDrawCmd *cmd)
{
    ImGui_ImplDX11_RenderState *rs =
        (ImGui_ImplDX11_RenderState *)ImGui::GetPlatformIO().Renderer_RenderState;
    const int m = (int)(intptr_t)cmd->UserCallbackData;
    static const float zero[4] = { 0, 0, 0, 0 };

    if (!rs || !rs->DeviceContext)
        return;
    if (!(m & CB_IMGUI)) {
        rs->DeviceContext->PSSetShader(s_ps_r8, NULL, 0);
        rs->DeviceContext->PSSetSamplers(0, 1, &s_samp);
    } else if (m & CB_MIPS) {           /* ImGui's shader, our sampler: RGBA with mip levels */
        rs->DeviceContext->PSSetSamplers(0, 1, &s_samp);
    }
    if (m & CB_ADD)
        rs->DeviceContext->OMSetBlendState(s_blend_add, zero, 0xFFFFFFFFu);
}

static void state_set(int mode)
{
    s_f.dl->AddCallback(cb_state, (void *)(intptr_t)mode);
}

static void state_reset(void)
{
    s_f.dl->AddCallback(ImGui::GetPlatformIO().DrawCallback_ResetRenderState, NULL);
}

/* ── Sheets ────────────────────────────────────────────────────────────── */

/* One 8-bit channel, every mip level down to 1 x 1 (2 x 2 boxes, the last odd
 * row / column repeated): text far smaller than the 4x sheet doesn't shimmer. */
static ID3D11ShaderResourceView *r8_texture(ID3D11Device *dev, const uint8_t *px, UINT w, UINT h)
{
    std::vector<std::vector<uint8_t>> lv;
    std::vector<D3D11_SUBRESOURCE_DATA> sd;
    UINT lw = w, lh = h;

    lv.emplace_back(px, px + (size_t)w * h);
    while (lw > 1 || lh > 1) {
        const UINT nw = lw > 1 ? lw / 2 : 1, nh = lh > 1 ? lh / 2 : 1;
        const std::vector<uint8_t> &a = lv.back();
        std::vector<uint8_t> b((size_t)nw * nh);
        for (UINT y = 0; y < nh; y++)
            for (UINT x = 0; x < nw; x++) {
                const UINT x0 = x * 2 < lw ? x * 2 : lw - 1, x1 = x * 2 + 1 < lw ? x * 2 + 1 : lw - 1;
                const UINT y0 = y * 2 < lh ? y * 2 : lh - 1, y1 = y * 2 + 1 < lh ? y * 2 + 1 : lh - 1;
                const unsigned s = a[(size_t)y0 * lw + x0] + a[(size_t)y0 * lw + x1]
                                   + a[(size_t)y1 * lw + x0] + a[(size_t)y1 * lw + x1];
                b[(size_t)y * nw + x] = (uint8_t)((s + 2) / 4);
            }
        lv.push_back(std::move(b));
        lw = nw;
        lh = nh;
    }
    lw = w;
    for (size_t i = 0; i < lv.size(); i++) {
        D3D11_SUBRESOURCE_DATA d = {};
        d.pSysMem = lv[i].data();
        d.SysMemPitch = lw;
        sd.push_back(d);
        lw = lw > 1 ? lw / 2 : 1;
    }
    D3D11_TEXTURE2D_DESC td = {};
    td.Width = w;
    td.Height = h;
    td.MipLevels = (UINT)lv.size();
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_IMMUTABLE;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    ID3D11Texture2D *t = NULL;
    ID3D11ShaderResourceView *v = NULL;
    if (SUCCEEDED(dev->CreateTexture2D(&td, sd.data(), &t))) {
        dev->CreateShaderResourceView(t, NULL, &v);
        t->Release();
    }
    return v;
}

static ID3D11ShaderResourceView *rgba_texture(ID3D11Device *dev, const uint8_t *px, UINT w, UINT h)
{
    D3D11_TEXTURE2D_DESC td = {};
    D3D11_SUBRESOURCE_DATA sd = {};
    ID3D11Texture2D *t = NULL;
    ID3D11ShaderResourceView *v = NULL;

    td.Width = w;
    td.Height = h;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_IMMUTABLE;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    sd.pSysMem = px;
    sd.SysMemPitch = w * 4;
    if (SUCCEEDED(dev->CreateTexture2D(&td, &sd, &t))) {
        dev->CreateShaderResourceView(t, NULL, &v);
        t->Release();
    }
    return v;
}

/* A PNG read with WIC on a thread of its own (COM is set up there, not on the
 * overlay's thread; overlay.cpp pubx_read does the same): grey, or RGBA. */
struct PngJob {
    wchar_t path[MAX_PATH * 2];
    std::vector<uint8_t> px;
    UINT w, h;
    HRESULT hr;
    bool rgba;
};

#ifndef _WIN32
/* Native Linux: SDL_LoadPNG instead of WIC (winui_posix.cpp, as overlay.cpp's
 * pubx_read); grey is the picture's red (the sharp sheets are grey). */
static DWORD WINAPI png_read(void *arg)
{
    PngJob *j = (PngJob *)arg;
    char p[MAX_PATH * 4];
    BYTE *rgba = conker_wpath_utf8(j->path, p, sizeof p) ? conker_png_read_rgba(p, &j->w, &j->h)
                                                         : NULL;
    j->hr = rgba ? S_OK : E_FAIL;
    if (rgba && (j->w < 8 || j->h < 8 || j->w > 8192 || j->h > 8192))
        j->hr = E_FAIL;
    if (SUCCEEDED(j->hr)) {
        const size_t n = (size_t)j->w * j->h;
        if (j->rgba) {
            j->px.assign(rgba, rgba + n * 4);
        } else {
            j->px.resize(n);
            for (size_t i = 0; i < n; i++)
                j->px[i] = rgba[i * 4];
        }
    }
    free(rgba);
    return 0;
}
#else
static DWORD WINAPI png_read(void *arg)
{
    PngJob *j = (PngJob *)arg;
    HRESULT com = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    IWICImagingFactory *fac = NULL;
    IWICBitmapDecoder *dec = NULL;
    IWICBitmapFrameDecode *fr = NULL;
    IWICFormatConverter *cv = NULL;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&fac));

    if (SUCCEEDED(hr))
        hr = fac->CreateDecoderFromFilename(j->path, NULL, GENERIC_READ,
                                            WICDecodeMetadataCacheOnDemand, &dec);
    if (SUCCEEDED(hr))
        hr = dec->GetFrame(0, &fr);
    if (SUCCEEDED(hr))
        hr = fac->CreateFormatConverter(&cv);
    if (SUCCEEDED(hr))
        hr = cv->Initialize(fr, j->rgba ? GUID_WICPixelFormat32bppRGBA : GUID_WICPixelFormat8bppGray,
                            WICBitmapDitherTypeNone, NULL, 0.0, WICBitmapPaletteTypeCustom);
    if (SUCCEEDED(hr))
        hr = cv->GetSize(&j->w, &j->h);
    if (SUCCEEDED(hr) && (j->w < 8 || j->h < 8 || j->w > 8192 || j->h > 8192))
        hr = E_FAIL;
    if (SUCCEEDED(hr)) {
        const UINT bpp = j->rgba ? 4u : 1u;
        j->px.resize((size_t)j->w * j->h * bpp);
        hr = cv->CopyPixels(NULL, j->w * bpp, (UINT)j->px.size(), j->px.data());
    }
    release(cv);
    release(fr);
    release(dec);
    release(fac);
    if (SUCCEEDED(com))
        CoUninitialize();
    j->hr = hr;
    return 0;
}
#endif

/* ── The game's fonts ──────────────────────────────────────────────────── */

enum { F_TEXT, F_TITLE, F_TEXT_JA, F_TITLE_JA, F_COUNT };
static const char *const s_font_names[F_COUNT] = {
    GAME_FONT_TEXT, GAME_FONT_TITLE, GAME_FONT_TEXT_JA, GAME_FONT_TITLE_JA,
};

struct KitFont {
    GameFont *f;
    ID3D11ShaderResourceView *srv;
    int state;              /* 0 not tried, 1 ready, -1 none */
    bool sharp;
};
static KitFont s_font[F_COUNT];

/* The sheet: the sharp 4x PNG the carve made from this very sheet (its name
 * starts with the sheet's hash), else the font file's own. */
static void font_load(int i)
{
    KitFont &k = s_font[i];
    char why[160];
    const DWORD t0 = GetTickCount();

    k.state = -1;
    int rc = game_font_load(conker_GameDir(), s_font_names[i], &k.f, why, sizeof why);
    if (rc != GAME_FONT_OK) {
        fprintf(stderr, "[GPAGE] font %s: %s (%s)\n", s_font_names[i], game_font_strerror(rc),
                why);
        return;
    }
    const GameFont *f = k.f;
    const uint64_t hash = texkit_hash(f->atlas, (size_t)f->atlas_w * f->atlas_h, TEXKIT_HASH_SEED);
    PngJob *j = new PngJob();
    char path[MAX_PATH * 2];
    snprintf(path, sizeof path, "%s\\assets\\sharp\\%016llX_%s.png", settings_save_dir(),
             (unsigned long long)hash, s_font_names[i]);
    j->hr = E_FAIL;
    if (MultiByteToWideChar(CP_UTF8, 0, path, -1, j->path, MAX_PATH * 2)
        && GetFileAttributesW(j->path) != INVALID_FILE_ATTRIBUTES) {
        HANDLE th = CreateThread(NULL, 0, png_read, j, 0, NULL);
        if (th) {
            const DWORD waited = WaitForSingleObject(th, 10000);
            CloseHandle(th);
            if (waited != WAIT_OBJECT_0) {      /* still reading: the job is its now */
                fprintf(stderr, "[GPAGE] font %s: its sharp sheet took over 10 s\n",
                        s_font_names[i]);
                j = NULL;
            }
        }
    }
    if (j && SUCCEEDED(j->hr) && j->w == f->atlas_w * 4 && j->h == f->atlas_h * 4) {
        k.srv = r8_texture(s_f.dev, j->px.data(), j->w, j->h);
        k.sharp = k.srv != NULL;
    }
    delete j;
    if (!k.srv)
        k.srv = r8_texture(s_f.dev, f->atlas, f->atlas_w, f->atlas_h);
    if (!k.srv) {
        fprintf(stderr, "[GPAGE] font %s: no texture\n", s_font_names[i]);
        return;
    }
    k.state = 1;
    fprintf(stderr, "[GPAGE] font %s: %u glyphs, %s sheet %ux%u, %lu ms\n", s_font_names[i],
            f->glyph_count, k.sharp ? "sharp" : "the game's", f->atlas_w * (k.sharp ? 4 : 1),
            f->atlas_h * (k.sharp ? 4 : 1), (unsigned long)(GetTickCount() - t0));
}

static const KitFont *font(int i)
{
    if (s_font[i].state == 0)
        font_load(i);
    return s_font[i].state > 0 ? &s_font[i] : NULL;
}

/* ── Windows fonts for characters the game's fonts lack ────────────────── */

/* Japanese: Yu Gothic Bold, else Meiryo Bold, else MS Gothic (none bundled);
 * Latin (the German quotes, oe): the overlay's bold italic serif for the page
 * and title fonts (FrontendTitle's look), its default (Segoe UI merged) for the
 * text font. */
enum { WIN_SERIF, WIN_SANS, WIN_CJK };
static ImFont *s_win_ja;
static int s_win_ja_state;

static ImFont *win_font(int kind)
{
    if (kind == WIN_SERIF && overlay_title_font())
        return overlay_title_font();
    if (kind != WIN_CJK)
        return ImGui::GetIO().Fonts->Fonts[0];
#ifndef _WIN32
    /* Native Linux: the desktop's Japanese font through fontconfig (Noto Sans
     * CJK on SteamOS), bold first as Yu Gothic Bold is, when it has Japanese
     * (overlay.cpp's add_system_fonts does the same for the menus). */
    if (!s_win_ja_state) {
        static const char *const patterns[] = { "sans-serif:bold:lang=ja", "sans-serif:lang=ja" };
        char path[MAX_PATH * 4];
        s_win_ja_state = -1;
        for (size_t i = 0; i < sizeof patterns / sizeof *patterns && !s_win_ja; i++) {
            if (!conker_font_file(patterns[i], path, sizeof path)
                || !conker_font_has(patterns[i], "lang", "ja"))
                continue;
            ImFontConfig cfg;
            cfg.PixelSnapH = false;
            if ((s_win_ja = ImGui::GetIO().Fonts->AddFontFromFileTTF(path, 0.0f, &cfg))) {
                s_win_ja_state = 1;
                fprintf(stderr, "[GPAGE] Japanese characters the game's fonts lack: %s\n", path);
            }
        }
        if (!s_win_ja)
            fprintf(stderr, "[GPAGE] no Japanese font (fontconfig): missing characters as the "
                    "overlay's font\n");
    }
#else
    if (!s_win_ja_state) {
        static const char *const files[] = { "YuGothB.ttc", "meiryob.ttc", "msgothic.ttc" };
        wchar_t wdir[MAX_PATH];
        char dir[MAX_PATH * 3], path[MAX_PATH * 3 + 32];
        UINT n = GetWindowsDirectoryW(wdir, MAX_PATH);
        s_win_ja_state = -1;
        if (n && n < MAX_PATH
            && WideCharToMultiByte(CP_UTF8, 0, wdir, -1, dir, sizeof dir, NULL, NULL))
            for (size_t i = 0; i < sizeof files / sizeof *files && !s_win_ja; i++) {
                snprintf(path, sizeof path, "%s\\Fonts\\%s", dir, files[i]);
                if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES)
                    continue;
                ImFontConfig cfg;
                cfg.PixelSnapH = false;
                if ((s_win_ja = ImGui::GetIO().Fonts->AddFontFromFileTTF(path, 0.0f, &cfg))) {
                    s_win_ja_state = 1;
                    fprintf(stderr, "[GPAGE] Japanese characters the game's fonts lack: %s\n",
                            files[i]);
                }
            }
        if (!s_win_ja)
            fprintf(stderr, "[GPAGE] no Japanese Windows font: missing characters as the "
                    "overlay's font\n");
    }
#endif
    return s_win_ja ? s_win_ja : ImGui::GetIO().Fonts->Fonts[0];
}

static bool is_cjk(uint32_t c)
{
    return (c >= 0x2E80 && c <= 0x9FFF) || (c >= 0xF900 && c <= 0xFAFF)
           || (c >= 0xFF00 && c <= 0xFFEF) || (c >= 0x3000 && c <= 0x303F);
}

/* ── Noise (the game's) ────────────────────────────────────────────────── */

static uint32_t nhash(uint32_t n)
{
    n ^= n << 13;
    return ((n * n * 0x3D73u + 0xC0AE5u) * n - 0x2DF722F3u) & 0x7FFFFFFFu;
}

static float nval(uint32_t n)
{
    return 1.0f - (float)(int32_t)nhash(n) * 9.3132257e-10f;
}

/* 0x00247DA0: 1D, smoothstep between whole numbers (recomp_manual.c pubp_noise). */
static float noise1(float v)
{
    const float fl = floorf(v), f = v - fl, s = (3.0f - 2.0f * f) * f * f;
    const uint32_t a = (uint32_t)(int32_t)fl + 0x3EE2D9BCu;
    return nval(a) * (1.0f - s) + nval(a + 1u) * s;
}

/* 0x00247BD0: 2D, rows 3249 apart, smoothstep both ways. */
static float noise2(float x, float y)
{
    const float fx0 = floorf(x), fy0 = floorf(y), fx = x - fx0, fy = y - fy0;
    const float sx = (3.0f - 2.0f * fx) * fx * fx, sy = (3.0f - 2.0f * fy) * fy * fy;
    const uint32_t n = (uint32_t)(int32_t)fx0 + (uint32_t)(int32_t)fy0 * 0xCB1u;
    const float top = nval(n) * (1.0f - sx) + nval(n + 1u) * sx;
    const float bot = nval(n + 0xCB1u) * (1.0f - sx) + nval(n + 0xCB2u) * sx;
    return top * (1.0f - sy) + bot * sy;
}

static float pulse_of(float x, float y, float k)
{
    const float n = noise2(s_f.clock * 0.1f + x * 0.01f, y * 0.01f - s_f.clock);
    return ((n + 1.0f) * k * 127.5f + (1.0f - k) * 128.0f) / 255.0f;
}

static float drift_of(float c, float k)
{
    return k * GP_DRIFT * noise1(c * 0.05f + s_f.clock * 0.5f);
}

/* ── Text ──────────────────────────────────────────────────────────────── */

/* One letter laid out: its source and its quad in page units (y up). */
struct Glyph {
    int src;                /* a font F_*, or -1: a Windows font */
    float x0, y0, x1, y1;   /* y0 top */
    float u0, v0, u1, v1;
};

struct Run {
    std::vector<Glyph> g;
    float width;            /* the pen's travel, page units */
};

/* The fonts a text tries in turn, then a Windows font (win: its kind). */
static int chain_of(int which, int out[3], int *win)
{
    const bool ja = lang_ja();
    int n = 0;
    *win = which == GP_FONT_TEXT ? WIN_SANS : WIN_SERIF;
    if (which == GP_FONT_PAGE || which == GP_FONT_TITLE) {
        if (ja)
            out[n++] = F_TITLE_JA;
        out[n++] = ja ? F_TEXT_JA : F_TITLE;
        out[n++] = F_TEXT;
    } else {
        if (ja)
            out[n++] = F_TEXT_JA;
        out[n++] = F_TEXT;
    }
    return n;
}

/* A Windows glyph sized to stand in the game font's place: CJK on the box
 * U+25A1 (full width: what the game draws for a character its font lacks),
 * Latin on the capital H; drawn at the size it lands on the screen. */
static bool win_glyph(const GameFont *ref, int win, float s, uint32_t c, float pen_x,
                      float pen_y, Glyph *out, float *adv)
{
    const bool cjk = is_cjk(c) || c == 0x25A1;
#ifndef _WIN32
    /* Native Linux: the desktop's Japanese font may lack the box (Droid Sans Fallback, WSL's,
     * does; Noto Sans CJK has it): then a full-height kanji both fonts have sizes it, 開 or 中
     * (ConkerFontJapanese has no 口 or 国); without one the character is left out as before. */
    uint32_t rc = cjk ? 0x25A1u : 'H';
    if (cjk) {
        static const uint32_t alt[] = { 0x958B, 0x4E2D };
        ImFont *wq = win_font(WIN_CJK);
        ImFontBaked *bq = wq ? wq->GetFontBaked(64.0f) : NULL;
        if (bq && !bq->FindGlyphNoFallback((ImWchar)0x25A1))
            for (size_t i = 0; i < sizeof alt / sizeof *alt; i++)
                if (game_font_find(ref, alt[i]) >= 0 && bq->FindGlyphNoFallback((ImWchar)alt[i])) {
                    rc = alt[i];
                    break;
                }
    }
#else
    const uint32_t rc = cjk ? 0x25A1u : 'H';
#endif
    const int ri = game_font_find(ref, rc);
    ImFont *wf = win_font(cjk ? WIN_CJK : win);
    if (ri < 0 || !wf)
        return false;
    const GameFontGlyph &r = ref->glyphs[ri];
    ImFontBaked *b64 = wf->GetFontBaked(64.0f);
    ImFontGlyph *w64 = b64 ? b64->FindGlyphNoFallback((ImWchar)rc) : NULL;
    if (!w64 || w64->Y1 <= w64->Y0)
        return false;
    const float ref_h = (float)r.h * s;                     /* page units */
    float size = 64.0f * ref_h * s_f.ky * s_f.persp / (w64->Y1 - w64->Y0);
    size = size < 12.0f ? 12.0f : size > 160.0f ? 160.0f : ceilf(size / 8.0f) * 8.0f;
    ImFontBaked *bk = wf->GetFontBaked(size);
    ImFontGlyph *wr = bk ? bk->FindGlyphNoFallback((ImWchar)rc) : NULL;
    ImFontGlyph *wg = bk ? bk->FindGlyphNoFallback((ImWchar)c) : NULL;
    if (!wr || !wg || wr->Y1 <= wr->Y0)
        return false;
    const float f = ref_h / (wr->Y1 - wr->Y0);              /* page units per baked pixel */
    const float fx = f * s_f.tx;
    /* the reference glyph's top-left in both: the game's at pen + off x s */
    const float gx = pen_x + (float)r.off_x * s * s_f.tx, gy = pen_y - (float)r.off_y * s;
    out->src = -1;
    out->x0 = gx + (wg->X0 - wr->X0) * fx;
    out->x1 = gx + (wg->X1 - wr->X0) * fx;
    out->y0 = gy - (wg->Y0 - wr->Y0) * f;
    out->y1 = gy - (wg->Y1 - wr->Y0) * f;
    out->u0 = wg->U0;
    out->v0 = wg->V0;
    out->u1 = wg->U1;
    out->v1 = wg->V1;
    *adv = cjk ? (float)r.advance * s * s_f.tx : wg->AdvanceX * fx;
    return wg->Visible != 0;
}

/* Lay out one line (no line breaks) with the pen at (pen_x, pen_y): page
 * units, y up, the pen at the line's top as the game's (0x003D30C0). */
static void layout(Run *run, int which, float size, float wide, const char *utf8, float pen_x, float pen_y)
{
    int ch[3], win;
    const int nch = chain_of(which, ch, &win);
    const KitFont *k0 = font(ch[0]);
    const float s = size / GP_TEXT_DIV, tx = s_f.tx * (wide > 0.0f ? wide : 1.0f), sx = s * tx;
    const float x_start = pen_x;
    uint32_t c;

    run->g.clear();
    run->width = 0.0f;
    if (!k0)
        return;
    while ((c = game_font_utf8_next(&utf8))) {
        if (c == ' ') {                 /* the font's own (0x003D4270); U+3000 is a glyph */
            pen_x += (float)k0->f->space_width * sx;
            continue;
        }
        Glyph g = {};
        float adv = 0.0f;
        bool placed = false, drawn = false;
        for (int i = 0; i < nch && !placed; i++) {
            const KitFont *k = font(ch[i]);
            const int gi = k ? game_font_find(k->f, c) : -1;
            if (gi < 0)
                continue;
            const GameFontGlyph &q = k->f->glyphs[gi];
            /* a later font's letters at the first font's line height */
            const float si = i ? s * (float)k0->f->line_height / (float)k->f->line_height : s;
            const float six = si * tx;
            placed = true;
            adv = (float)q.advance * six;
            if (!q.drawable)
                break;
            g.src = ch[i];
            g.x0 = pen_x + (float)q.off_x * six;
            g.y0 = pen_y - (float)q.off_y * si;
            g.x1 = g.x0 + (float)q.w * six;
            g.y1 = g.y0 - (float)q.h * si;
            g.u0 = q.u0 / (float)k->f->atlas_w;
            g.v0 = q.v0 / (float)k->f->atlas_h;
            g.u1 = q.u1 / (float)k->f->atlas_w;
            g.v1 = q.v1 / (float)k->f->atlas_h;
            drawn = true;
        }
        if (!placed) {
            drawn = win_glyph(k0->f, win, s, c, pen_x, pen_y, &g, &adv);
            if (!adv)
                adv = (float)k0->f->space_width * sx;
        }
        if (drawn)
            run->g.push_back(g);
        pen_x += adv;
    }
    run->width = pen_x - x_start;
}

extern "C" float gp_text_width(const char *utf8, const GpText *t)
{
    Run r;
    layout(&r, t->font, t->size, t->wide, utf8 ? utf8 : "", 0.0f, 0.0f);
    return r.width;
}

static ImU32 rgba(float r, float g, float b, float a)
{
    r = r < 0.0f ? 0.0f : r > 1.0f ? 1.0f : r;
    g = g < 0.0f ? 0.0f : g > 1.0f ? 1.0f : g;
    b = b < 0.0f ? 0.0f : b > 1.0f ? 1.0f : b;
    a = a < 0.0f ? 0.0f : a > 1.0f ? 1.0f : a;
    return IM_COL32((int)(r * 255.0f + 0.5f), (int)(g * 255.0f + 0.5f),
                    (int)(b * 255.0f + 0.5f), (int)(a * 255.0f + 0.5f));
}

/* One quad: corners top-left, top-right, bottom-right, bottom-left. */
static void quad(const ImVec2 p[4], const ImVec2 uv[4], const ImU32 col[4])
{
    ImDrawList *dl = s_f.dl;
    dl->PrimReserve(6, 4);
    const ImDrawIdx i0 = (ImDrawIdx)dl->_VtxCurrentIdx;
    dl->PrimWriteIdx(i0);
    dl->PrimWriteIdx((ImDrawIdx)(i0 + 1));
    dl->PrimWriteIdx((ImDrawIdx)(i0 + 2));
    dl->PrimWriteIdx(i0);
    dl->PrimWriteIdx((ImDrawIdx)(i0 + 2));
    dl->PrimWriteIdx((ImDrawIdx)(i0 + 3));
    for (int k = 0; k < 4; k++)
        dl->PrimWriteVtx(p[k], uv[k], col[k]);
}

/* The corners of every letter after the glow's callbacks (pulse on the alpha,
 * then the drift), in page units, as the game's letter draw hands them on. */
struct Corner {
    float x[4], y[4], a[4];
};

static void corners(const Run &run, const GpText *t, float alpha, std::vector<Corner> *out)
{
    out->resize(run.g.size());
    for (size_t i = 0; i < run.g.size(); i++) {
        const Glyph &g = run.g[i];
        Corner &c = (*out)[i];
        const float xs[4] = { g.x0, g.x1, g.x1, g.x0 }, ys[4] = { g.y0, g.y0, g.y1, g.y1 };
        for (int k = 0; k < 4; k++) {
            c.x[k] = xs[k];
            c.y[k] = ys[k];
            c.a[k] = alpha;
            if (t->glow & 1)
                c.a[k] *= pulse_of(xs[k], ys[k], t->strength);
            if (t->glow & 2) {
                c.x[k] += drift_of(xs[k], t->strength);
                c.y[k] += drift_of(ys[k], t->strength);
            }
        }
    }
}

/* One pass over the letters: the game's sheets (their own shader), then the
 * Windows glyphs (ImGui's); dx, dy: page units. */
static void pass(const Run &run, const std::vector<Corner> &cs, float r, float g, float b,
                 float amul, float dx, float dy)
{
    const int mode = CB_SHEET;
    bool any_win = false;
    for (int f = 0; f < F_COUNT; f++) {
        bool begun = false;
        for (size_t i = 0; i < run.g.size(); i++) {
            const Glyph &gl = run.g[i];
            if (gl.src < 0)
                any_win = true;
            if (gl.src != f)
                continue;
            if (!begun) {
                state_set(mode);
                s_f.dl->PushTexture(ImTextureRef((ImTextureID)(intptr_t)s_font[f].srv));
                begun = true;
            }
            const Corner &c = cs[i];
            ImVec2 p[4], uv[4] = { ImVec2(gl.u0, gl.v0), ImVec2(gl.u1, gl.v0),
                                   ImVec2(gl.u1, gl.v1), ImVec2(gl.u0, gl.v1) };
            ImU32 col[4];
            for (int k = 0; k < 4; k++) {
                p[k] = to_px(c.x[k] + dx, c.y[k] + dy);
                col[k] = rgba(r, g, b, c.a[k] * amul);
            }
            quad(p, uv, col);
        }
        if (begun) {
            s_f.dl->PopTexture();
            state_reset();
        }
    }
    if (!any_win)
        return;
    s_f.dl->PushTexture(ImGui::GetIO().Fonts->TexRef);
    for (size_t i = 0; i < run.g.size(); i++) {
        const Glyph &gl = run.g[i];
        if (gl.src >= 0)
            continue;
        const Corner &c = cs[i];
        ImVec2 p[4], uv[4] = { ImVec2(gl.u0, gl.v0), ImVec2(gl.u1, gl.v0),
                               ImVec2(gl.u1, gl.v1), ImVec2(gl.u0, gl.v1) };
        ImU32 col[4];
        for (int k = 0; k < 4; k++) {
            p[k] = to_px(c.x[k] + dx, c.y[k] + dy);
            col[k] = rgba(r, g, b, c.a[k] * amul);
        }
        quad(p, uv, col);
    }
    s_f.dl->PopTexture();
}

/* The halo: the game's own screen glow. At F2's Glow 0 the 298 box has none
 * (look gate, _work\menus\kit\look\*_glow0.png): it is the glare pass
 * (recomp_manual.c "glow strength": the glow wrappers tag their letters in the
 * stencil, the tagged pixels are streaked and added back), which our page,
 * drawn after it, never gets. Imitated: each letter gets two soft spots added
 * (a near one GP_HALO_M1 text units past its box and a wide faint one
 * GP_HALO_M2 past), whitened, scaled by Glow. Measured round the 298 lines
 * (scripts\test\menus\glare_rings.py, window pixels at 720 lines): +42 luma on the
 * letters, +57 2 px out, +31 at 6, +19 at 10, +13 at 16, +12 at 20; ours with
 * the values below +33 / 65 / 35 / 26 / 17 / 13 (RECOMP_GPAGE_TUNE tunes them
 * live). The rows get less (Yes 0.8 of the lines', lit No ~0.6). */
static float halo_scale(void)
{
    const char *g = settings_env_override("glow") ? getenv("RECOMP_GLOW") : settings_get("glow");
    float v = g && *g ? (float)atof(g) / 100.0f : 1.0f;
    return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
}

static float s_halo = -1.0f;            /* the demo's H: < 0 = Glow's */
static float s_halo_k[4] = { GP_HALO_A1, GP_HALO_M1, GP_HALO_A2, GP_HALO_M2 };

/* --debug tuning: RECOMP_GPAGE_TUNE = a file of "a1 m1 a2 m2", read again each second. */
static void halo_tune(void)
{
    static double at;
    const char *path = getenv("RECOMP_GPAGE_TUNE");
    FILE *f;
    float k[4];
    if (!path || ImGui::GetTime() - at < 1.0)
        return;
    at = ImGui::GetTime();
    if (fopen_s(&f, path, "r") || !f)
        return;
    if (fscanf_s(f, "%f %f %f %f", &k[0], &k[1], &k[2], &k[3]) == 4
        && memcmp(k, s_halo_k, sizeof k)) {
        memcpy(s_halo_k, k, sizeof k);
        fprintf(stderr, "[GPAGE] halo %.3f %.1f %.3f %.1f\n", k[0], k[1], k[2], k[3]);
    }
    fclose(f);
}

/* A soft white spot (alpha a Gaussian, 0 at the edge), made once. */
static ID3D11ShaderResourceView *s_blob;

static void blob_make(void)
{
    std::vector<uint8_t> px(64 * 64 * 4, 255);
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 64; x++) {
            const float u = (x + 0.5f) / 32.0f - 1.0f, v = (y + 0.5f) / 32.0f - 1.0f;
            const float d2 = u * u + v * v;
            const float a = d2 >= 1.0f ? 0.0f : expf(-3.0f * d2) * (1.0f - d2);
            px[(y * 64 + x) * 4 + 3] = (uint8_t)(a * 255.0f + 0.5f);
        }
    s_blob = rgba_texture(s_f.dev, px.data(), 64, 64);
}

/* One layer of spots: each letter's box grown by `m` page units, light added
 * at `amul`, a little more where the letter is brighter. */
static void halo_pass(const Run &run, const std::vector<Corner> &cs, float r, float g, float b,
                      float amul, float m, float a_text)
{
    if (!s_blob)
        blob_make();
    if (!s_blob || amul <= 0.0f)
        return;
    state_set(CB_IMGUI | CB_ADD);
    s_f.dl->PushTexture(ImTextureRef((ImTextureID)(intptr_t)s_blob));
    for (size_t i = 0; i < run.g.size(); i++) {
        const Corner &c = cs[i];
        const float mx = 0.25f * (c.x[0] + c.x[1] + c.x[2] + c.x[3]);
        const float my = 0.25f * (c.y[0] + c.y[1] + c.y[2] + c.y[3]);
        const float hh = 0.5f * fabsf(c.y[0] - c.y[3]), hw = 0.5f * fabsf(c.x[1] - c.x[0]);
        const float ex = hw + m * s_f.tx, ey = hh + m;
        static const float sx[4] = { -1, 1, 1, -1 }, sy[4] = { 1, 1, -1, -1 };
        static const ImVec2 uv[4] = { ImVec2(0, 0), ImVec2(1, 0), ImVec2(1, 1), ImVec2(0, 1) };
        ImVec2 p[4];
        ImU32 col[4];
        for (int k = 0; k < 4; k++) {
            p[k] = to_px(mx + sx[k] * ex, my + sy[k] * ey);
            col[k] = rgba(r, g, b, (0.4f * a_text + 0.6f * c.a[k]) * amul);
        }
        quad(p, uv, col);
    }
    s_f.dl->PopTexture();
    state_reset();
}

static void draw_run(const Run &run, const GpText *t)
{
    std::vector<Corner> cs;
    const float a = t->a * s_f.alpha;
    if (run.g.empty() || a <= 0.0f)
        return;
    corners(run, t, a, &cs);
    if (t->shadow > 0.0f) {
        /* the text draw's first pass: black, moved by the style's direction x
         * (depth - its +0x70): (3.5, 3.5) for a text at depth 0 */
        const float d = t->z - STY_SH_Z;
        pass(run, cs, 0.0f, 0.0f, 0.0f, t->shadow, STY_SH_X * d, -STY_SH_Y * d);
    }
    const float halo = (s_halo >= 0.0f ? s_halo : halo_scale()) * t->halo;
    if (halo > 0.0f) {
        /* the glare's light: the letters' colour, whitened; its size by the text's scale */
        const float s = t->size / GP_TEXT_DIV;
        const float hr = 0.5f + 0.5f * t->r, hg = 0.5f + 0.5f * t->g, hb = 0.5f + 0.5f * t->b;
        halo_pass(run, cs, hr, hg, hb, s_halo_k[2] * halo, s_halo_k[3] * s, a);
        halo_pass(run, cs, hr, hg, hb, s_halo_k[0] * halo, s_halo_k[1] * s, a);
    }
    pass(run, cs, t->r, t->g, t->b, 1.0f, 0.0f, 0.0f);
}

/* The screen box of a laid-out run (pixels; no drift). */
static void run_box(const Run &run, ImVec2 *mn, ImVec2 *mx)
{
    *mn = ImVec2(FLT_MAX, FLT_MAX);
    *mx = ImVec2(-FLT_MAX, -FLT_MAX);
    for (const Glyph &g : run.g) {
        const ImVec2 a = to_px(g.x0, g.y0), b = to_px(g.x1, g.y1);
        mn->x = a.x < mn->x ? a.x : mn->x;
        mn->y = a.y < mn->y ? a.y : mn->y;
        mx->x = b.x > mx->x ? b.x : mx->x;
        mx->y = b.y > mx->y ? b.y : mx->y;
    }
}

/* The text element's place to the pen, as the text draw 0x00248C10: the pen
 * STY_PEN x s left of and above (x, y); a centred text moves left by half its
 * width and back half the pen's offset. */
static void place(Run *r, const GpText *t, float x, float y, const char *utf8)
{
    const float o = STY_PEN * t->size / GP_TEXT_DIV;
    layout(r, t->font, t->size, t->wide, utf8, 0.0f, 0.0f);
    const float w = r->width;
    const float px = t->align == GP_ALIGN_CENTRE ? x - 0.5f * w - 0.5f * o
                   : t->align == GP_ALIGN_RIGHT ? x - w : x - o;
    layout(r, t->font, t->size, t->wide, utf8, px, y + o);
}

extern "C" float gp_text(float x, float y, const char *utf8, const GpText *t)
{
    Run r;
    if (!utf8 || !*utf8 || !s_f.dl)
        return 0.0f;
    s_f.persp = persp_of(t->z);
    place(&r, t, x, y, utf8);
    draw_run(r, t);
    s_f.persp = 1.0f;
    return r.width;
}

extern "C" GpText gp_mp_style(float size, int look, float a, int align)
{
    GpText t = {};
    t.font = GP_FONT_TEXT;
    t.size = size;
    t.wide = look == GP_MP_TITLE ? 1.25f * GP_MP_WIDE : GP_MP_WIDE;
    t.r = 1.0f;
    t.g = look == GP_MP_TITLE ? 175.0f / 255.0f : 1.0f;
    t.b = look == GP_MP_TITLE ? 0.0f : 1.0f;
    t.a = a;
    t.shadow = 0.9f;
    t.align = align;
    return t;
}

extern "C" float gp_mp_text(float x, float mid, const char *utf8, const GpText *t)
{
    const float o = STY_PEN * t->size / GP_TEXT_DIV;    /* place() moves the pen by it */
    if (t->align == GP_ALIGN_LEFT)
        x += o;
    else if (t->align == GP_ALIGN_CENTRE)
        x += 0.5f * o;
    return gp_text(x, mid + 0.055f * t->size, utf8, t);
}

/* Words wrapped to `width` page units (Latin at spaces; Japanese between any
 * two characters, not before closing marks); lines line_gap x the font's line
 * height apart. Returns the height used. */
static bool no_break_before(uint32_t c)
{
    return c == 0x3001 || c == 0x3002 || c == 0xFF0C || c == 0xFF0E || c == 0x30FC
           || c == 0xFF09 || c == 0x300D || c == 0x300F || c == 0xFF01 || c == 0xFF1F
           || c == '!' || c == '?' || c == ')' || c == ',' || c == '.';
}

/* The lines `utf8` wraps to at `width` (gp_text_wrapped's breaks; gp_text_lines counts them). */
static void wrap_lines(float width, const char *utf8, const GpText *t, std::vector<std::string> *out)
{
    std::string rest(utf8);
    while (!rest.empty()) {
        /* the longest head that fits, ending at a break */
        const char *p = rest.c_str(), *q = p;
        size_t best = 0;
        uint32_t c, prev = 0;
        while (*q) {
            const char *at = q;
            c = game_font_utf8_next(&q);
            if (c == '\n') {
                best = (size_t)(at - p);
                break;
            }
            std::string head(p, (size_t)(q - p));
            if (best && gp_text_width(head.c_str(), t) > width)
                break;
            if (at > p && (c == ' ' || ((is_cjk(c) || is_cjk(prev)) && !no_break_before(c))))
                best = (size_t)(at - p);
            if (!*q)
                best = (size_t)(q - p);
            prev = c;
        }
        if (!best)
            best = rest.size();
        out->push_back(rest.substr(0, best));
        size_t skip = best;
        while (skip < rest.size() && (rest[skip] == ' ' || rest[skip] == '\n'))
            skip++;
        rest = rest.substr(skip);
    }
}

extern "C" float gp_text_wrapped(float x, float y, float width, const char *utf8,
                                 const GpText *t, float line_gap)
{
    int ch[3], win;
    chain_of(t->font, ch, &win);
    const KitFont *k0 = font(ch[0]);
    if (!k0 || !utf8)
        return 0.0f;
    const float line = (float)k0->f->line_height * t->size / GP_TEXT_DIV * line_gap;
    std::vector<std::string> lines;
    wrap_lines(width, utf8, t, &lines);
    float yy = y;
    for (const std::string &ln : lines) {
        gp_text(x, yy, ln.c_str(), t);
        yy -= line;
    }
    return y - yy;
}

/* To-do 354: how many lines gp_text_wrapped makes of it at `width` (nothing drawn). */
extern "C" int gp_text_lines(float width, const char *utf8, const GpText *t)
{
    if (!utf8)
        return 0;
    std::vector<std::string> lines;
    wrap_lines(width, utf8, t, &lines);
    return (int)lines.size();
}

/* ── The backdrop (the game's picture, drawn by code) ──────────────────── */

/* The game draws the same picture behind every page: aid\texture\frontend\
 * rectangular_blur (128 x 128, black, alpha 224 in a rounded square fading out to
 * its edges; Options at half size 720, opacity 1). It lives in the packed
 * Frontend package, which only the game's own unpacker reads, so it is drawn by
 * code to its measured shape (_work\menus\kit\backprof.py): a rounded square
 * (|u|^2.3 + |v|^2.3), alpha 224 out to 0.44 of the half size, down to 0 at
 * 0.87 by the measured steps, a little narrower top to bottom (1.07). */
static ID3D11ShaderResourceView *s_back;
static int s_back_state;                /* 0 not made, 1 made, -1 failed */

static float back_alpha(float d)
{
    static const float at[] = { 0.4375f, 0.5f, 0.5625f, 0.625f, 0.6875f, 0.75f, 0.8125f, 0.875f };
    static const float a[] = { 224, 222, 205, 168, 122, 69, 24, 0 };
    if (d <= at[0])
        return a[0];
    for (int i = 1; i < 8; i++)
        if (d <= at[i])
            return a[i - 1] + (a[i] - a[i - 1]) * (d - at[i - 1]) / (at[i] - at[i - 1]);
    return 0.0f;
}

static void back_make(void)
{
    std::vector<uint8_t> px(128 * 128 * 4, 0);
    for (int y = 0; y < 128; y++)
        for (int x = 0; x < 128; x++) {
            const float u = fabsf((x + 0.5f) / 64.0f - 1.0f);
            const float v = fabsf((y + 0.5f) / 64.0f - 1.0f) * 1.07f;
            const float d = powf(powf(u, 2.3f) + powf(v, 2.3f), 1.0f / 2.3f);
            px[(y * 128 + x) * 4 + 3] = (uint8_t)(back_alpha(d) + 0.5f);
        }
    s_back = rgba_texture(s_f.dev, px.data(), 128, 128);
    s_back_state = s_back ? 1 : -1;
}

extern "C" void gp_backdrop(float half, float alpha)
{
    gp_backdrop_rect(half, half, alpha);
}

/* The same picture stretched: a list page is wider than the game's own. */
extern "C" void gp_backdrop_rect(float half_w, float half_h, float alpha)
{
    if (!s_f.dl)
        return;
    if (!s_back_state)
        back_make();
    if (!s_back)
        return;
    s_f.persp = 1.0f;
    if (alpha * s_f.alpha > s_f.shade)
        s_f.shade = alpha * s_f.alpha;
    const ImVec2 a = to_px(-half_w, half_h), b = to_px(half_w, -half_h);
    s_f.dl->AddImage(ImTextureRef((ImTextureID)(intptr_t)s_back), a, b, ImVec2(0, 0),
                     ImVec2(1, 1), rgba(1.0f, 1.0f, 1.0f, alpha * s_f.alpha));
}

/* To-do 355: the picture as a box (game_page.h). Nine pieces: the corners are the picture's
 * own quarters (from its outer edge, alpha 0 at 0.875 of the half size, to its middle: twice
 * `fade` across, the inner half dark), the edges its middle line stretched along, the middle
 * one texel of its dark centre. In the whole picture's units (no column). */
extern "C" void gp_backdrop_box(float x0, float y0, float x1, float y1, float fade, float alpha)
{
    if (!s_f.dl || s_f.kx0 <= 0.0f)
        return;
    if (!s_back_state)
        back_make();
    if (!s_back)
        return;
    if (x1 < x0) { const float t = x0; x0 = x1; x1 = t; }
    if (y1 < y0) { const float t = y0; y0 = y1; y1 = t; }
    fade = fminf(fade, fminf(0.5f * (x1 - x0), 0.5f * (y1 - y0)));
    if (fade <= 0.0f)
        return;
    if (alpha * s_f.alpha > s_f.shade)
        s_f.shade = alpha * s_f.alpha;
    /* page units across / up -> pixels, and the texture's places (u: 0.875 of the half size
     * at 0.0625 from the edge; v: the picture is 1.07 narrower top to bottom) */
    const float px[4] = { x0 - fade, x0 + fade, x1 - fade, x1 + fade };
    const float py[4] = { y1 + fade, y1 - fade, y0 + fade, y0 - fade };       /* top to bottom */
    const float us[4] = { 0.0625f, 0.5f, 0.5f, 0.9375f };
    const float ve = 0.5f - 0.5f * 0.875f / 1.07f;
    const float vs[4] = { ve, 0.5f, 0.5f, 1.0f - ve };
    const ImU32 col = rgba(1.0f, 1.0f, 1.0f, alpha * s_f.alpha);
    for (int j = 0; j < 3; j++)
        for (int i = 0; i < 3; i++) {
            const ImVec2 a(0.5f * (float)s_f.w + px[i] * s_f.kx0, 0.5f * (float)s_f.h - py[j] * s_f.ky0);
            const ImVec2 b(0.5f * (float)s_f.w + px[i + 1] * s_f.kx0, 0.5f * (float)s_f.h - py[j + 1] * s_f.ky0);
            if (b.x <= a.x || b.y <= a.y)
                continue;
            s_f.dl->AddImage(ImTextureRef((ImTextureID)(intptr_t)s_back), a, b, ImVec2(us[i], vs[j]),
                             ImVec2(us[i + 1], vs[j + 1]), col);
        }
}

/* ── Input (as overlay.cpp ask_quit_game) ──────────────────────────────── */

static bool key(ImGuiKey k)
{
    return ImGui::IsKeyPressed(k, false);
}

/* Up / down held keep moving (the user, 2026-12-02: "make it so you can hold up/down
 * to keep scrolling menu options"): a step at the press, then after GP_REPEAT_DELAY
 * one every GP_REPEAT_RATE (the kit's own timing; F2's ImGui repeat is untouched). */
#define GP_REPEAT_DELAY 0.35f
#define GP_REPEAT_RATE  0.07f
static bool key_rep(ImGuiKey k)
{
    return ImGui::GetKeyPressedAmount(k, GP_REPEAT_DELAY, GP_REPEAT_RATE) > 0;
}

extern "C" int gp_input(void)
{
    int in = 0;
    if (key(ImGuiKey_GamepadDpadLeft) || key(ImGuiKey_LeftArrow) || key(ImGuiKey_A))
        in |= GP_IN_LEFT;
    if (key(ImGuiKey_GamepadDpadRight) || key(ImGuiKey_RightArrow) || key(ImGuiKey_D))
        in |= GP_IN_RIGHT;
    if (key_rep(ImGuiKey_GamepadDpadUp) || key_rep(ImGuiKey_UpArrow) || key_rep(ImGuiKey_W)) {
        in |= GP_IN_UP;
        if (!key(ImGuiKey_GamepadDpadUp) && !key(ImGuiKey_UpArrow) && !key(ImGuiKey_W))
            in |= GP_IN_REPEAT;
    }
    if (key_rep(ImGuiKey_GamepadDpadDown) || key_rep(ImGuiKey_DownArrow) || key_rep(ImGuiKey_S)) {
        in |= GP_IN_DOWN;
        if (!key(ImGuiKey_GamepadDpadDown) && !key(ImGuiKey_DownArrow) && !key(ImGuiKey_S))
            in |= GP_IN_REPEAT;
    }
    if (key(ImGuiKey_GamepadFaceDown) || key(ImGuiKey_Enter) || key(ImGuiKey_KeypadEnter)
        || key(ImGuiKey_Space) || key(ImGuiKey_E))
        in |= GP_IN_CHOOSE;
    if (key(ImGuiKey_GamepadFaceRight) || key(ImGuiKey_Escape) || key(ImGuiKey_Q)
        || key(ImGuiKey_Backspace) || ImGui::IsMouseClicked(ImGuiMouseButton_Right))
        in |= GP_IN_BACK;
    return in;
}

extern "C" void gp_sound(int cue)
{
    conker_PlayCueQueued(cue);
}

/* ── The Yes / No question (298's box) ─────────────────────────────────── */

static float approach(float v, float to, float step)
{
    return v < to ? (v + step > to ? to : v + step) : (v - step < to ? to : v - step);
}

/* Any thread (no ImGui here): the clock starts at its first frame. */
extern "C" void gp_question_open_at(GpQuestion *q, int yes_first)
{
    memset(q, 0, sizeof *q);
    q->opened_at = -1.0;
    q->answered_at = -1.0;
    q->yes = yes_first != 0;
    q->level[q->yes] = 1.0f;            /* the row with the cursor lit from the start */
    q->last_mx = q->last_my = -FLT_MAX;
}

extern "C" void gp_question_open(GpQuestion *q)
{
    gp_question_open_at(q, 0);
}

/* A text of the page's style (298's lines and rows). */
static GpText page_text(float size, int glow, float strength, float a)
{
    GpText t = {};
    t.font = GP_FONT_PAGE;
    t.size = size;
    t.r = STY_RGB[0];
    t.g = STY_RGB[1];
    t.b = STY_RGB[2];
    t.a = a;
    t.glow = glow;
    t.strength = strength;
    t.shadow = STY_SHADOW_A;
    t.halo = 1.0f;
    return t;
}

/* One row of a list as the game's row draw 0x00249620 ('N' rows): lit level L
 * lerps the colour to white, moves it by the style's lit move (z: nearer),
 * grows it by L / 8, pulses its alpha. The game moves a row left by characters
 * x size / 16 (its growth roughly about its middle); ours grows about its middle
 * `cx` (its words centred there). */
static void row_draw(float cx, float y, float size, const char *word, float L, float a,
                     ImVec2 *bmin, ImVec2 *bmax)
{
    GpText t = page_text(size * (1.0f + L * 0.125f), 1, 0.5f,
                         a * (0.7f + 0.3f * cosf(s_f.clock * 7.0f) * L));
    for (int c = 0; c < 3; c++)
        (&t.r)[c] = STY_RGB[c] + (STY_LIT[c] - STY_RGB[c]) * L;
    t.z = QP_ROW_Z + STY_MOVE[2] * L;
    t.halo = 0.8f - 0.25f * L;          /* the glare round the rows (glare_rings.py) */
    t.align = GP_ALIGN_CENTRE;
    Run r;
    s_f.persp = persp_of(t.z);
    place(&r, &t, cx + STY_MOVE[0] * L, y + STY_MOVE[1] * L, word);
    draw_run(r, &t);
    run_box(r, bmin, bmax);
    s_f.persp = 1.0f;
}

/* The 298 box's model in the page's language. */
static const QpLang *qp_lang(void)
{
    const char *c = gp_lang();
    for (const QpLang &l : s_qp_langs)
        if (!strcmp(l.code, c))
            return &l;
    return &s_qp_langs[0];
}

/* Yes on the left, No on the right (298's rows 1 / 0), placed by their widths. */
extern "C" int gp_question(GpQuestion *q, const char *text, const char *yes, const char *no)
{
    const QpLang *ql = qp_lang();
    ImGuiIO &io = ImGui::GetIO();
    if (q->opened_at < 0.0)
        q->opened_at = ImGui::GetTime();
    const double now = ImGui::GetTime(), age = now - q->opened_at;
    const float dt = io.DeltaTime > 0.0f && io.DeltaTime < 0.5f ? io.DeltaTime : 1.0f / 60.0f;
    const bool going = q->answered_at >= 0.0;

    /* the box's alpha: in over 0.25 s, out as long after an answer */
    q->alpha = approach(q->alpha, going ? 0.0f : 1.0f, dt / GP_FADE_SEC);
    if (going && q->alpha <= 0.0f)
        return q->answer;

    /* the two lines, centred ("\n" between; one line sits between the two places);
     * a line wider than the picture gets smaller letters */
    const float fit_w = 2.0f * QP_FIT * page_half_width();
    GpText lt = page_text(ql->line, 3, 0.9f, q->alpha);
    lt.align = GP_ALIGN_CENTRE;
    {
        const char *nl = strchr(text, '\n');
        const std::string a = nl ? std::string(text, (size_t)(nl - text)) : std::string(text);
        GpText l1 = lt, l2 = lt;
        const float w1 = gp_text_width(a.c_str(), &l1), w2 = nl ? gp_text_width(nl + 1, &l2) : 0.0f;
        if (w1 > fit_w)
            l1.size *= fit_w / w1;
        if (w2 > fit_w)
            l2.size *= fit_w / w2;
        if (nl) {
            gp_text(0.0f, QP_LINE1_Y, a.c_str(), &l1);
            gp_text(0.0f, QP_LINE2_Y, nl + 1, &l2);
        } else {
            gp_text(0.0f, 0.5f * (QP_LINE1_Y + QP_LINE2_Y), text, &l1);
        }
    }

    /* the rows: 0 No, 1 Yes, by their unlit widths: Yes's left edge at -(pair) / 2,
     * the gap, No; each grows about its own middle when lit */
    const char *words[2] = { no, yes };
    GpText mt = page_text(ql->row, 1, 0.5f, 1.0f);
    float wn = gp_text_width(no, &mt), wy = gp_text_width(yes, &mt), row = ql->row;
    /* too wide for the picture (the lit one 1/8 bigger and nearer): all smaller */
    const float pair = wy + QP_GAP * row + wn, room = fit_w / 1.2f;
    if (pair > room) {
        const float k = room / pair;
        row *= k;
        wn *= k;
        wy *= k;
    }
    const float gap = QP_GAP * row, left = -0.5f * (wy + gap + wn);
    const float xs[2] = { left + wy + gap + 0.5f * wn, left + 0.5f * wy };
    const float ys[2] = { QP_NO_Y, QP_YES_Y };
    ImVec2 bmin[2], bmax[2];
    for (int k = 0; k < 2; k++) {
        q->level[k] = approach(q->level[k], (k == 1) == (q->yes != 0) ? 1.0f : 0.0f,
                               dt / STY_EASE);
        row_draw(xs[k], ys[k], row, words[k], q->level[k], q->alpha, &bmin[k], &bmax[k]);
    }
    if (going)
        return GP_ANSWER_NONE;

    /* input: as ask_quit_game (pad, the menus' keys, the mouse on the words) */
    const int in = gp_input();
    int click = -1;
    const ImVec2 m = io.MousePos;
    const bool moved = ImGui::IsMousePosValid(&m) && q->last_mx != -FLT_MAX
                       && (m.x != q->last_mx || m.y != q->last_my);
    q->last_mx = m.x;
    q->last_my = m.y;
    for (int k = 0; k < 2 && ImGui::IsMousePosValid(&m); k++) {
        const float g = (bmax[k].y - bmin[k].y) / 3.0f;
        if (m.x >= bmin[k].x - g && m.x <= bmax[k].x + g && m.y >= bmin[k].y - g
            && m.y <= bmax[k].y + g) {
            if (moved && q->yes != k && age >= GP_ARM_SEC) {
                q->yes = k;
                if (q->yes || !q->quiet_no)
                    gp_sound(GP_CUE_MOVE);
            }
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
                click = k;
        }
    }
    if (age < GP_ARM_SEC) {
        if ((in & (GP_IN_CHOOSE | GP_IN_BACK)) || click >= 0)
            fprintf(stderr, "[GPAGE] question: an answer %.0f ms after it opened, ignored\n",
                    age * 1000.0);
        return GP_ANSWER_NONE;
    }
    if (((in & GP_IN_LEFT) && !q->yes) || ((in & GP_IN_RIGHT) && q->yes)) {
        q->yes = (in & GP_IN_LEFT) != 0;
        if (q->yes || !q->quiet_no)
            gp_sound(GP_CUE_MOVE);
    }
    int ans = GP_ANSWER_NONE;
    if (click >= 0)
        ans = click ? GP_ANSWER_YES : GP_ANSWER_NO;
    else if (in & GP_IN_CHOOSE)
        ans = q->yes ? GP_ANSWER_YES : GP_ANSWER_NO;
    else if (in & GP_IN_BACK)
        ans = GP_ANSWER_BACK;
    if (ans != GP_ANSWER_NONE) {
        if (ans != GP_ANSWER_BACK)
            q->yes = ans == GP_ANSWER_YES;
        q->answer = ans;
        q->answered_at = now;
        gp_sound(GP_CUE_CHOOSE);
        fprintf(stderr, "[GPAGE] question: %s\n", ans == GP_ANSWER_YES ? "Yes"
                : ans == GP_ANSWER_NO ? "No" : "back (B / Esc / right click)");
    }
    return GP_ANSWER_NONE;
}

/* ── To-do 320: a question with several answers (the setup's pages) ──────── */

extern "C" void gp_choice_open(GpChoice *c, int cursor)
{
    memset(c, 0, sizeof *c);
    c->opened_at = -1.0;
    c->answered_at = -1.0;
    c->answer = GP_CHOICE_NONE;
    c->cursor = cursor < 0 ? 0 : cursor >= GP_CHOICE_MAX ? GP_CHOICE_MAX - 1 : cursor;
    c->level[c->cursor] = 1.0f;         /* lit from the start, as gp_question's */
    c->last_mx = c->last_my = -FLT_MAX;
}

/* gp_question's two lines ("\n" between), in its places (dy higher) and look. */
static void qp_lines(const QpLang *ql, const char *text, float alpha, float dy)
{
    const float fit_w = 2.0f * QP_FIT * page_half_width();
    GpText lt = page_text(ql->line, 3, 0.9f, alpha);
    lt.align = GP_ALIGN_CENTRE;
    const char *nl = strchr(text, '\n');
    const std::string a = nl ? std::string(text, (size_t)(nl - text)) : std::string(text);
    GpText l1 = lt, l2 = lt;
    const float w1 = gp_text_width(a.c_str(), &l1), w2 = nl ? gp_text_width(nl + 1, &l2) : 0.0f;
    if (w1 > fit_w)
        l1.size *= fit_w / w1;
    if (w2 > fit_w)
        l2.size *= fit_w / w2;
    if (nl) {
        gp_text(0.0f, QP_LINE1_Y + dy, a.c_str(), &l1);
        gp_text(0.0f, QP_LINE2_Y + dy, nl + 1, &l2);
    } else {
        gp_text(0.0f, 0.5f * (QP_LINE1_Y + QP_LINE2_Y) + dy, text, &l1);
    }
}

extern "C" int gp_choice(GpChoice *c, const char *text, const char *const *answers, int n)
{
    const QpLang *ql = qp_lang();
    ImGuiIO &io = ImGui::GetIO();
    if (n < 1 || !answers)
        return GP_CHOICE_NONE;
    if (n > GP_CHOICE_MAX)
        n = GP_CHOICE_MAX;
    if (c->cursor >= n)
        c->cursor = n - 1;
    if (c->opened_at < 0.0)
        c->opened_at = ImGui::GetTime();
    const double now = ImGui::GetTime(), age = now - c->opened_at;
    const float dt = io.DeltaTime > 0.0f && io.DeltaTime < 0.5f ? io.DeltaTime : 1.0f / 60.0f;
    const bool going = c->answered_at >= 0.0;

    c->alpha = approach(c->alpha, going ? 0.0f : 1.0f, dt / GP_FADE_SEC);
    if (going && c->alpha <= 0.0f)
        return c->answer;

    /* the answers in a row by their unlit widths, QP_GAP x the rows' size apart,
     * centred as a group; all smaller when too wide (the lit one 1/8 bigger). A row
     * that would be under 0.8 of its size (a narrow column: the setup's pages at
     * 4:3) stands as a column instead, the lines moved up to make room. */
    const float fit_w = 2.0f * QP_FIT * page_half_width(), room = fit_w / 1.2f;
    GpText mt = page_text(ql->row, 1, 0.5f, 1.0f);
    float w[GP_CHOICE_MAX], all = 0.0f, row = ql->row;
    for (int k = 0; k < n; k++) {
        w[k] = gp_text_width(answers[k] ? answers[k] : "", &mt);
        all += w[k];
    }
    all += (float)(n - 1) * QP_GAP * row;
    const bool stack = n > 1 && all > room && room / all < 0.8f;
    const float pitch = 1.35f * ql->row;
    const float dy = stack ? 0.5f * (float)(n - 1) * pitch : 0.0f;
    if (text && *text)
        qp_lines(ql, text, c->alpha, dy);
    if (!stack && all > room) {
        const float k = room / all;
        row *= k;
        for (int i = 0; i < n; i++)
            w[i] *= k;
        all = room;
    }
    const float gap = QP_GAP * row;
    float x = -0.5f * all;
    ImVec2 bmin[GP_CHOICE_MAX], bmax[GP_CHOICE_MAX];
    for (int k = 0; k < n; k++) {
        const char *word = answers[k] ? answers[k] : "";
        c->level[k] = approach(c->level[k], k == c->cursor ? 1.0f : 0.0f, dt / STY_EASE);
        if (stack) {
            const float rk = w[k] > room ? room / w[k] : 1.0f;
            c->bottom = QP_YES_Y + dy - (float)k * pitch;
            row_draw(0.0f, c->bottom, row * rk, word, c->level[k], c->alpha, &bmin[k], &bmax[k]);
            continue;
        }
        row_draw(x + 0.5f * w[k], QP_YES_Y, row, word, c->level[k], c->alpha, &bmin[k], &bmax[k]);
        x += w[k] + gap;
    }
    if (!stack)
        c->bottom = QP_YES_Y;
    c->lift = dy;
    if (going)
        return GP_CHOICE_NONE;

    const int in = gp_input();
    int click = -1;
    const ImVec2 m = io.MousePos;
    const bool moved = ImGui::IsMousePosValid(&m) && c->last_mx != -FLT_MAX
                       && (m.x != c->last_mx || m.y != c->last_my);
    c->last_mx = m.x;
    c->last_my = m.y;
    for (int k = 0; k < n && ImGui::IsMousePosValid(&m); k++) {
        const float g = (bmax[k].y - bmin[k].y) / 3.0f;
        if (m.x >= bmin[k].x - g && m.x <= bmax[k].x + g && m.y >= bmin[k].y - g
            && m.y <= bmax[k].y + g) {
            if (moved && c->cursor != k && age >= GP_ARM_SEC) {
                c->cursor = k;
                if (!(c->quiet >> k & 1))
                    gp_sound(GP_CUE_MOVE);
            }
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
                click = k;
        }
    }
    if (age < GP_ARM_SEC) {
        if ((in & (GP_IN_CHOOSE | GP_IN_BACK)) || click >= 0)
            fprintf(stderr, "[GPAGE] choice: an answer %.0f ms after it opened, ignored\n",
                    age * 1000.0);
        return GP_CHOICE_NONE;
    }
    /* left / right; up / down too (the answers stacked) */
    if ((in & (GP_IN_LEFT | GP_IN_UP)) && c->cursor > 0) {
        c->cursor--;
        if (!(c->quiet >> c->cursor & 1))
            gp_sound(GP_CUE_MOVE);
    } else if ((in & (GP_IN_RIGHT | GP_IN_DOWN)) && c->cursor < n - 1) {
        c->cursor++;
        if (!(c->quiet >> c->cursor & 1))
            gp_sound(GP_CUE_MOVE);
    }
    int ans = GP_CHOICE_NONE;
    if (click >= 0)
        ans = click;
    else if (in & GP_IN_CHOOSE)
        ans = c->cursor;
    else if (in & GP_IN_BACK)
        ans = GP_CHOICE_BACK;
    if (ans != GP_CHOICE_NONE) {
        if (ans >= 0)
            c->cursor = ans;
        c->answer = ans;
        c->answered_at = now;
        gp_sound(GP_CUE_CHOOSE);
        if (ans >= 0)
            fprintf(stderr, "[GPAGE] choice: answer %d (%s)\n", ans, answers[ans] ? answers[ans] : "");
        else
            fprintf(stderr, "[GPAGE] choice: back (B / Esc / right click)\n");
    }
    return GP_CHOICE_NONE;
}

/* ── The frame ─────────────────────────────────────────────────────────── */

static void gpu_free(void)
{
    for (int i = 0; i < F_COUNT; i++) {
        release(s_font[i].srv);
        game_font_free(s_font[i].f);
        s_font[i] = KitFont();
    }
    release(s_back);
    s_back_state = 0;
    release(s_blob);
    release(s_ps_r8);
    release(s_samp);
    release(s_blend_add);
    s_gpu_state = 0;
}

extern "C" int game_page_frame(void *dev, unsigned w, unsigned h)
{
    GamePageFn fn = s_fn;
    if (!fn || !dev || !w || !h)
        return 0;
    if ((ID3D11Device *)dev != s_gpu_dev) {
        gpu_free();
        s_gpu_dev = (ID3D11Device *)dev;
    }
    s_f.dev = (ID3D11Device *)dev;
    if (!s_gpu_state)
        s_gpu_state = gpu_make(s_f.dev) ? 1 : -1;
    if (s_gpu_state < 0)
        return 0;
    s_f.w = w;
    s_f.h = h;
    s_f.cx = 0.5f * (float)w;
    s_f.cy = 0.5f * (float)h;
    s_f.ky = 0.5f * (float)h * GP_P11 * GP_UNIT;
    s_f.kx = 0.5f * (float)w * gp_p00((float)w / (float)h) * GP_UNIT;
    s_f.tx = (4.0f / 3.0f) * gp_p00((float)w / (float)h) / GP_P11;
    s_f.kx0 = s_f.kx;                   /* to-do 320: no column until a builder sets one */
    s_f.ky0 = s_f.ky;
    s_f.half = 0.0f;
    s_f.col = 0;
    s_f.clock = (float)fmod(ImGui::GetTime(), 4096.0);
    s_f.alpha = 1.0f;
    s_f.persp = 1.0f;
    s_f.shade = 0.0f;
    s_f.prompt_y = 0.0f;
    s_f.prompt_w = 0.0f;
    s_f.prompt_x = 0.0f;
    s_f.prompt_lit = 0;
    s_f.prompt_k = s_f.prompt_gap = 0.0f;
    memset(s_f.prompt_keys, 0, sizeof s_f.prompt_keys);
    s_f.dl = ImGui::GetForegroundDrawList();
    halo_tune();
    s_building = 1;
    const int keep = fn(s_user, w, h);
    s_building = 0;
    s_f.dl = NULL;
    conker_GamePageShade(keep ? s_f.shade : 0.0f);
    return keep;
}

/* To-do 66 (the multiplayer branch's online menus): draw with the kit's widgets over the game while
 * no page is up (no input taken, no shade): fn runs inside the ImGui frame as a builder would. */
extern "C" void game_page_passive(void *dev, unsigned w, unsigned h, GamePageFn fn, void *user)
{
    if (s_fn || !fn || !dev || !w || !h)
        return;                         /* a page is up: it owns the kit this frame */
    if ((ID3D11Device *)dev != s_gpu_dev) {
        gpu_free();
        s_gpu_dev = (ID3D11Device *)dev;
    }
    s_f.dev = (ID3D11Device *)dev;
    if (!s_gpu_state)
        s_gpu_state = gpu_make(s_f.dev) ? 1 : -1;
    if (s_gpu_state < 0)
        return;
    s_f.w = w;
    s_f.h = h;
    s_f.cx = 0.5f * (float)w;
    s_f.cy = 0.5f * (float)h;
    s_f.ky = 0.5f * (float)h * GP_P11 * GP_UNIT;
    s_f.kx = 0.5f * (float)w * gp_p00((float)w / (float)h) * GP_UNIT;
    s_f.tx = (4.0f / 3.0f) * gp_p00((float)w / (float)h) / GP_P11;
    s_f.clock = (float)fmod(ImGui::GetTime(), 4096.0);
    s_f.alpha = 1.0f;
    s_f.persp = 1.0f;
    s_f.shade = 0.0f;
    s_f.dl = ImGui::GetForegroundDrawList();
    fn(user, w, h);
    s_f.dl = NULL;
}

/* Inside a builder (or game_page_passive's fn): page units to the picture's pixels. */
extern "C" void gp_to_px(float x, float y, float *px, float *py)
{
    ImVec2 p = to_px(x, y);
    if (px) *px = p.x;
    if (py) *py = p.y;
}

/* To-do 341 (the user 2026-12-03: "Add a timer at the bottom right corner ... Use our game font/black
 * background that we've been using"): the kit's HUD while no game page is up, from overlay.cpp each
 * frame: the boss rush's timer, the page font in white on a black box at the bottom right, behind our
 * menus (the background draw list: F2 covers it). */
extern "C" int boss_rush_timer_text(char *buf, size_t n);  /* boss_rush.c: 1 while it shows */
#define HUD_TIMER_SIZE 34.0f
extern "C" void game_page_hud(void *dev, unsigned w, unsigned h)
{
    char text[32];
    if (s_fn || !dev || !w || !h || !boss_rush_timer_text(text, sizeof text))
        return;
    if ((ID3D11Device *)dev != s_gpu_dev) {
        gpu_free();
        s_gpu_dev = (ID3D11Device *)dev;
    }
    s_f.dev = (ID3D11Device *)dev;
    if (!s_gpu_state)
        s_gpu_state = gpu_make(s_f.dev) ? 1 : -1;
    if (s_gpu_state < 0)
        return;
    s_f.w = w;
    s_f.h = h;
    s_f.cx = 0.5f * (float)w;
    s_f.cy = 0.5f * (float)h;
    s_f.ky = 0.5f * (float)h * GP_P11 * GP_UNIT;
    s_f.kx = 0.5f * (float)w * gp_p00((float)w / (float)h) * GP_UNIT;
    s_f.tx = (4.0f / 3.0f) * gp_p00((float)w / (float)h) / GP_P11;
    s_f.kx0 = s_f.kx;
    s_f.ky0 = s_f.ky;
    s_f.half = 0.0f;
    s_f.col = 0;
    s_f.clock = (float)fmod(ImGui::GetTime(), 4096.0);
    s_f.alpha = 1.0f;
    s_f.persp = 1.0f;
    s_f.dl = ImGui::GetBackgroundDrawList();
    GpText t = page_text(HUD_TIMER_SIZE, 0, 0.0f, 1.0f);
    t.r = t.g = t.b = 1.0f;
    t.halo = 0.0f;
    t.align = GP_ALIGN_CENTRE;
    /* the box from the text with its digits as 8s (the widest): it holds still as the time runs */
    char wide[32];
    for (size_t i = 0; i < sizeof wide; i++) {
        wide[i] = text[i] >= '0' && text[i] <= '9' ? '8' : text[i];
        if (!text[i])
            break;
    }
    wide[sizeof wide - 1] = 0;
    /* The pages' own soft dark backdrop (Advanced, the first-time setup; the user 2026-12-03: "the subtle
     * black backdrop similar to that of our advanced options screen"), the numbers in its middle (the
     * user: they sat too high in the first, hard-edged box). The picture fades out towards its edges, so
     * it is drawn well past the numbers. */
    if (!s_back_state)
        back_make();
    const float half_w = s_f.cx / s_f.kx, half_h = s_f.cy / s_f.ky;
    const float tw = gp_text_width(wide, &t), rw = 0.5f * tw + 70.0f, rh = HUD_TIMER_SIZE + 34.0f;
    const float cx = half_w - 40.0f - 0.5f * tw, cy = -half_h + 52.0f;  /* the numbers' middle */
    if (s_back)
        s_f.dl->AddImage(ImTextureRef((ImTextureID)(intptr_t)s_back), to_px(cx - rw, cy + rh),
                         to_px(cx + rw, cy - rh), ImVec2(0, 0), ImVec2(1, 1), rgba(1.0f, 1.0f, 1.0f, 0.95f));
    /* lowered and moved right towards the backdrop's middle, still a little up and left of it (the user
     * 2026-12-03: "Lower/center it a little bit more (while still being slightly up/to the left)") */
    gp_text(cx + 8.0f, cy + 0.42f * HUD_TIMER_SIZE - 7.0f, text, &t);
    s_f.dl = NULL;
}

/* To-do 192 (the Weapon Selector's wheel, src/weapon_wheel.cpp): the kit's widgets outside a page, for a
 * HUD of another feature. Behind our menus (the background draw list), as the boss rush's timer. */
extern "C" int gp_hud_begin(void *dev, unsigned w, unsigned h)
{
    if (s_fn || !dev || !w || !h)
        return 0;
    if ((ID3D11Device *)dev != s_gpu_dev) {
        gpu_free();
        s_gpu_dev = (ID3D11Device *)dev;
    }
    s_f.dev = (ID3D11Device *)dev;
    if (!s_gpu_state)
        s_gpu_state = gpu_make(s_f.dev) ? 1 : -1;
    if (s_gpu_state < 0)
        return 0;
    s_f.w = w;
    s_f.h = h;
    s_f.cx = 0.5f * (float)w;
    s_f.cy = 0.5f * (float)h;
    s_f.ky = 0.5f * (float)h * GP_P11 * GP_UNIT;
    s_f.kx = 0.5f * (float)w * gp_p00((float)w / (float)h) * GP_UNIT;
    s_f.tx = (4.0f / 3.0f) * gp_p00((float)w / (float)h) / GP_P11;
    s_f.kx0 = s_f.kx;
    s_f.ky0 = s_f.ky;
    s_f.half = 0.0f;
    s_f.col = 0;
    s_f.clock = (float)fmod(ImGui::GetTime(), 4096.0);
    s_f.alpha = 1.0f;
    s_f.persp = 1.0f;
    s_f.dl = ImGui::GetBackgroundDrawList();
    if (!s_back_state)
        back_make();
    return 1;
}

extern "C" void gp_hud_end(void)
{
    s_f.dl = NULL;
}

extern "C" void *gp_draw_list(void)
{
    return s_f.dl;
}

/* gp_to_px: the one above game_page_hud (the multiplayer branch's, for game_page_passive too) */

extern "C" float gp_px_per_unit(void)
{
    return s_f.ky;
}

extern "C" void game_page_closed(void)
{
    if (s_fn)
        fprintf(stderr, "[GPAGE] closed: %s\n", s_name);
    s_fn = NULL;
    conker_GamePageShade(0.0f);
    s_lang_force = -1;
}

/* ── Stage 2: lists, prompts, the options list (game_page_list.cpp) ────── */

/* Built here, in this translation unit (its statics are the renderer's). */
#define GAME_PAGE_INTERNAL
#include "game_page_list.cpp"

/* ── The demo page (console `gamepage demo`, --debug) ──────────────────── */

/* Four views, Tab / pad Y to the next: the question alone, laid out as the 298
 * box (the look gate's side-by-side); a page of every font (a title, a wrapped
 * description, a line in each of the four fonts, the characters the game's fonts
 * lack drawn by Windows' in their place); the options list (F2's own rows through
 * gp_options: tabs, choices, toggles, sliders, greyed rows, headings, a long
 * scrolling list; a tab of keys with a value left out and a side effect, as the
 * setup's Gameplay Look); a plain list (action rows, a toggle, a slider, a greyed
 * row). L / pad X steps the page's language (not the game's), H the halo (Glow's,
 * off, full), K the question's answers (298's Yes / No, or the setup's "Yeah,
 * alright" / "Bug off" with the cursor on the first). The words are existing
 * translated texts (lang\*.txt); the debug labels stay English. The options view
 * changes the real settings, as F2 does. */
enum { DEMO_QUESTION, DEMO_FONTS, DEMO_OPTIONS, DEMO_LIST, DEMO_VIEWS };
static struct {
    int view;
    int words;              /* 1: the setup's answers */
    GpQuestion q;
    GpOptions opt;
    GpList list;
    int toggle;             /* the plain list's own toggle and slider */
    float slider;
} s_demo;

static const GpOptTab s_demo_tabs[] = {
    { N_("Display"), "Display", NULL, NULL },
    { N_("Graphics"), "Graphics", NULL, NULL },
    { N_("Sound"), "Sound", NULL, NULL },
    { N_("Fixes"), "Fixes", NULL, NULL },
    { N_("Extras"), "Extras", NULL, NULL },
    { N_("Unload Reloaded"), "Extras", "Unload Reloaded", NULL },
    { N_("Water"), NULL, NULL, "water|water_detail|water_ripples|screen_drops|underwater_fog|"
                              "underwater_overlay|cutscene_blur|fog|screen_haze" },
};

/* As the setup's Gameplay Look: Cutscene blur without Original ... */
static int demo_hide(const char *key, const char *value, void *user)
{
    (void)user;
    return !strcmp(key, "cutscene_blur") && !strcmp(value, "original");
}

/* ... and Underwater Shimmer on also sets Poo Tint. */
static void demo_changed(const char *key, const char *value, void *user)
{
    (void)user;
    fprintf(stderr, "[GPAGE] demo: %s = %s\n", key, value);
    if (!strcmp(key, "underwater_overlay") && !strcmp(value, "1"))
        options_set("poo_fix", "1");
}

static void demo_samples(void)
{
    GpText t = page_text(72.0f, 3, 0.9f, 1.0f);
    t.font = GP_FONT_TITLE;
    t.align = GP_ALIGN_CENTRE;
    t.r = 0.866f; t.g = 0.735f; t.b = 0.452f;       /* the board titles' gold */
    gp_text(0.0f, 380.0f, gp_tr("Options"), &t);

    t = page_text(26.0f, 1, 0.5f, 1.0f);
    t.font = GP_FONT_TEXT;
    gp_text_wrapped(-440.0f, 270.0f, 880.0f,
                    gp_tr("The game's letters and button pictures made sharper on this PC from "
                          "your own game files. Texture packs you turn on still win"), &t, 1.0f);

    /* one line in each of the four fonts, whatever the language */
    static const struct { bool ja; int font; const char *label; } rows[] = {
        { false, GP_FONT_TITLE, "FrontendTitle" }, { false, GP_FONT_TEXT, "ConkerFont" },
        { true, GP_FONT_TITLE, "FrontendTitleJapanese" }, { true, GP_FONT_TEXT, "ConkerFontJapanese" },
    };
    const int keep = s_lang_force;
    const char *code = gp_lang();
    const int latin = !strcmp(code, "ja") ? 0 : page_lang();
    float y = 140.0f;
    for (const auto &r : rows) {
        GpText l = page_text(16.0f, 0, 0.0f, 0.8f);
        l.font = GP_FONT_TEXT;
        l.shadow = 0.0f;
        l.halo = 0.0f;
        l.r = l.g = l.b = 0.6f;
        s_lang_force = 0;
        gp_text(-440.0f, y - 18.0f, r.label, &l);
        s_lang_force = r.ja ? 5 : latin;
        GpText v = page_text(r.font == GP_FONT_TITLE ? 44.0f : 34.0f, 3, 0.9f, 1.0f);
        v.font = r.font;
        const char *en = r.font == GP_FONT_TITLE ? "Options" : "Sharper Text and Buttons";
        gp_text(-160.0f, y, r.ja ? ui_text_in("ja", en) : gp_tr(en), &v);
        s_lang_force = keep;
        y -= 66.0f;
    }
    /* characters the fonts lack: 閉 and 画像優先 (not in ConkerFontJapanese) beside
     * 終了 (in it); the German quotes and oe (not in FrontendTitle / ConkerFont) */
    GpText f = page_text(36.0f, 3, 0.9f, 1.0f);
    s_lang_force = 5;
    gp_text(-440.0f, y - 20.0f, "\xE7\xB5\x82\xE4\xBA\x86 \xE9\x96\x89\xE3\x81\x98\xE3\x82\x8B "
                                "\xE7\x94\xBB\xE5\x83\x8F\xE5\x84\xAA\xE5\x85\x88", &f);
    s_lang_force = 1;
    gp_text(80.0f, y - 20.0f, "\xE2\x80\x9E" "Zur\xC3\xBC" "ck\xE2\x80\x9C \xC5\x93uvre", &f);
    s_lang_force = keep;
}

/* The plain list: what the save list and New Game will be made of. */
static int demo_list(void)
{
    static const char *const tabs_en[] = { "Saves", "Chapters" };
    const char *tabs[2] = { gp_tr(tabs_en[0]), gp_tr(tabs_en[1]) };
    char pct[32];
    gp_list_begin(&s_demo.list, gp_tr("Play"), tabs, 2);
    GpRow r = {};
    r.kind = GP_ROW_HEADING;
    r.label = gp_tr("Saves");
    gp_list_row(&s_demo.list, &r);
    static const char *const games[] = { "Game 1", "Game 2", "Game 3" };
    for (int i = 0; i < 3; i++) {
        r = GpRow();
        r.kind = GP_ROW_ACTION;
        r.label = gp_tr(games[i]);
        r.desc = gp_tr("Play");
        r.id = 10 + i;
        gp_list_row(&s_demo.list, &r);
    }
    r = GpRow();
    r.kind = GP_ROW_ACTION;
    r.label = gp_tr("Delete");
    r.greyed = 1;
    r.desc = gp_tr("Delete");
    r.id = 20;
    gp_list_row(&s_demo.list, &r);
    r = GpRow();
    r.kind = GP_ROW_TOGGLE;
    r.label = gp_tr("Fast Load");
    r.on = s_demo.toggle;
    r.id = 30;
    gp_list_row(&s_demo.list, &r);
    r = GpRow();
    r.kind = GP_ROW_SLIDER;
    r.label = gp_tr("Music");
    r.frac = s_demo.slider;
    snprintf(pct, sizeof pct, "%.0f %%", s_demo.slider * 100.0f);
    r.value = pct;
    r.id = 31;
    gp_list_row(&s_demo.list, &r);
    const GpEvent e = gp_list_end(&s_demo.list);
    if (e.id == 30 && (e.kind == GP_EV_CHOOSE || e.kind == GP_EV_LEFT || e.kind == GP_EV_RIGHT))
        s_demo.toggle = e.kind == GP_EV_CHOOSE ? !s_demo.toggle : e.kind == GP_EV_RIGHT;
    if (e.id == 31 && (e.kind == GP_EV_LEFT || e.kind == GP_EV_RIGHT || e.kind == GP_EV_SET)) {
        s_demo.slider = e.kind == GP_EV_SET ? e.frac : s_demo.slider + (e.kind == GP_EV_LEFT ? -0.05f : 0.05f);
        s_demo.slider = s_demo.slider < 0.0f ? 0.0f : s_demo.slider > 1.0f ? 1.0f : s_demo.slider;
    }
    if (e.kind == GP_EV_CHOOSE && e.id >= 10 && e.id < 13)
        fprintf(stderr, "[GPAGE] demo: %s chosen\n", games[e.id - 10]);
    return e.kind != GP_EV_BACK;
}

static int demo_page(void *user, unsigned w, unsigned h)
{
    (void)user;
    (void)w;
    (void)h;
    if (key(ImGuiKey_L) || key(ImGuiKey_GamepadFaceLeft)) {
        s_lang_force = (page_lang() + 1) % GP_LANGS;
        fprintf(stderr, "[GPAGE] demo: language %s\n", s_langs[s_lang_force].name);
    }
    if (key(ImGuiKey_Tab) || key(ImGuiKey_GamepadFaceUp)) {
        s_demo.view = (s_demo.view + 1) % DEMO_VIEWS;
        gp_question_open(&s_demo.q);
        fprintf(stderr, "[GPAGE] demo: view %d\n", s_demo.view);
    }
    if (key(ImGuiKey_H)) {
        s_halo = s_halo < 0.0f ? 0.0f : s_halo == 0.0f ? 1.0f : -1.0f;
        fprintf(stderr, "[GPAGE] demo: halo %s\n",
                s_halo < 0.0f ? "as Glow" : s_halo > 0.0f ? "full" : "off");
    }
    if (key(ImGuiKey_K)) {              /* the setup's answers (to-do 320): any widths */
        s_demo.words = !s_demo.words;
        gp_question_open_at(&s_demo.q, s_demo.words);
    }
    if (s_demo.view == DEMO_OPTIONS || s_demo.view == DEMO_LIST)
        gp_backdrop_rect(GP_LIST_BACK_W, GP_LIST_BACK_H, 1.0f);
    else
        gp_backdrop(GP_BACKDROP_HALF, s_demo.view != DEMO_QUESTION ? 1.0f : s_demo.q.alpha);
    switch (s_demo.view) {
    case DEMO_FONTS:
        demo_samples();
        return !(gp_input() & GP_IN_BACK);
    case DEMO_OPTIONS: {
        GpOptSpec spec = {};
        spec.title = N_("Options");
        spec.tabs = s_demo_tabs;
        spec.ntabs = (int)(sizeof s_demo_tabs / sizeof *s_demo_tabs);
        spec.hide_value = demo_hide;
        spec.changed = demo_changed;
        return gp_options(&s_demo.opt, &spec) != GP_EV_BACK;
    }
    case DEMO_LIST:
        return demo_list();
    default:
        return gp_question(&s_demo.q, gp_tr("Do you want to\nclose the game?"),
                           gp_tr(s_demo.words ? "Yeah, alright" : "Yes"),
                           gp_tr(s_demo.words ? "Bug off" : "No")) == GP_ANSWER_NONE;
    }
}

/* Any thread (the console's): no ImGui here. `view` 0..3 (-1: the question). */
extern "C" int game_page_demo_view(int view)
{
    if (overlay_game_page_up())
        return 0;
    gp_options_close(&s_demo.opt);      /* (the last demo's rows: overlay thread only ever
                                           reads them while a demo is up, and none is) */
    memset(&s_demo, 0, sizeof s_demo);
    s_demo.view = view >= 0 && view < DEMO_VIEWS ? view : DEMO_QUESTION;
    s_demo.slider = 0.6f;
    s_demo.toggle = 1;
    gp_question_open(&s_demo.q);
    gp_options_open(&s_demo.opt);
    gp_list_open(&s_demo.list);
    return game_page_open(demo_page, NULL, "demo");
}

extern "C" int game_page_demo(void)
{
    const char *e = getenv("RECOMP_GPAGE_DEMO_VIEW");     /* shots: the view to start on */
    return game_page_demo_view(e && *e ? atoi(e) : 0);
}
