/*
 * The game-style page kit, stage 2 (game_page.h): lists (tabs, rows, the
 * description line, scrolling), button prompts and the options list built on
 * F2's rows (options.h). Built inside game_page.cpp (#include at its end: one
 * translation unit with the renderer's internals, so CMakeLists needs no line of
 * its own); compiled alone it is empty.
 *
 * The look follows the game's own Options page (_work\t298\look\options_open.png):
 * the page's title in the board titles' gold, rows in the page font, the row with
 * the cursor lit as the game lights a list's row (white, 1/8 bigger, nearer, its
 * alpha pulsing; game_page.cpp row_draw), on / off rows as the game's own pair
 * ("Off \ On", the value bright, the other at 0.3 as 0x00249620 draws 'O' rows).
 * The game has no tabs, sliders, scrolling or prompts on a page of its own: those
 * are drawn in the letters' style (the tab titles as dim / lit rows, the bar in the
 * text colour, chevrons with the letters' glow), the prompts with the game's
 * button pictures (the sharp set, as the Pub Menu's X; pubx_load in overlay.cpp).
 */
#ifdef GAME_PAGE_INTERNAL

#include "hud_colour.h"
#include "options.h"

extern "C" int overlay_pad_last(void);   /* overlay.cpp: the pad was pressed last */
extern "C" int prompt_set_file(const char *name, char *out, size_t size);   /* prompt_set.c: the set that shows */
extern "C" int prompt_set_generation(void);
extern "C" int prompt_set_pick(void);

/* ── Layout (page units; the picture is about +-447 tall, +-745 across at 16:9) ── */
/* To-do 320: in a column narrower than the rows need (gp_page_column; the setup's
 * pages beside Berri) the places across close up by s_lk (list_squeeze); 1 else. */
static float s_lk = 1.0f;
/* To-do 354: this list's row spacing and description room (GpList.row_pitch / desc_h, set at
 * gp_list_end's start; every use is inside it). */
static float s_pitch = 42.0f, s_desc_h;
#define GL_HALF_NEED    600.0f          /* half the width the rows span (labels to values) */
#define GL_TITLE_Y      372.0f
#define GL_TITLE_SIZE   64.0f
#define GL_TAB_SIZE     32.0f
#define GL_TAB_GAP      64.0f
#define GL_DESC_SIZE    24.0f
#define GL_DESC_W       (1000.0f * s_lk)
#define GL_ROW_SIZE     28.0f
#define GL_ROW_PITCH    s_pitch
#define GL_HEAD_SIZE    24.0f
#define GL_LABEL_X      (-470.0f * s_lk)
#define GL_INDENT       (36.0f * s_lk)
#define GL_LABEL_W      (590.0f * s_lk)
#define GL_VALUE_X      (310.0f * s_lk) /* the value column's middle */
#define GL_VALUE_W      (270.0f * s_lk)
#define GL_CHEV_DX      (165.0f * s_lk) /* the chevrons this far either side of it */
#define GL_BAR_X0       (150.0f * s_lk)
#define GL_BAR_X1       (420.0f * s_lk)
#define GL_LIST_BOTTOM  (-292.0f)
#define GL_PROMPT_Y     (-365.0f)
#define GL_PROMPT_SIZE  26.0f
#define GL_PROMPT_ICON  50.0f           /* a button picture's size */
#define GL_SCROLL_RATE  14.0f           /* rows a second the view eases at */

static const float GOLD[3] = { 0.866f, 0.735f, 0.452f };   /* the board titles' (style +0x2C) */

static ImVec2 from_px(ImVec2 p)
{
    return ImVec2((p.x - s_f.cx) / s_f.kx, (s_f.cy - p.y) / s_f.ky);
}

/* ── Button pictures (the game's own, the sharp set) ─────────────────────── */

/* The Boot package's pictures (r3-looks.md C1: the pause screen's); L / R are the
 * original pad's triggers, the game's own pictures for its shoulder buttons;
 * joystick100 the stick (left / right). */
static const struct { const char *file; const char *letter; ImU32 col; } s_btn_pic[] = {
    { "C6BBCBD6733AA0EE_A_BUTT", "A", IM_COL32(60, 170, 60, 255) },
    { "1375621266E95999_B_BUTT", "B", IM_COL32(200, 50, 40, 255) },
    { "7769E76DF4A39526_X_BUTT", "X", IM_COL32(52, 115, 214, 255) },
    { "25A2CEF4D4D12F37_Y_BUTT", "Y", IM_COL32(220, 190, 40, 255) },
    { "1F4C57215C3E1C5F_L_BUTT", "L", IM_COL32(30, 30, 30, 255) },
    { "D75F0DD10C3D18A2_R_BUTT", "R", IM_COL32(30, 30, 30, 255) },
    { "27602D00CABA401F_joystick100", "", IM_COL32(30, 30, 30, 255) },
};
enum { PIC_A, PIC_B, PIC_X, PIC_Y, PIC_L, PIC_R, PIC_STICK, PIC_COUNT };
static ID3D11ShaderResourceView *s_pic[PIC_COUNT];
static int s_pic_state[PIC_COUNT];      /* 0 not tried, 1 read, -1 none (drawn instead) */

/* RGBA with every mip level (colour weighted by alpha, as overlay.cpp pubx_halve). */
static ID3D11ShaderResourceView *rgba_mips_texture(const uint8_t *px, UINT w, UINT h)
{
    std::vector<std::vector<uint8_t>> lv;
    std::vector<D3D11_SUBRESOURCE_DATA> sd;
    UINT lw = w, lh = h;

    lv.emplace_back(px, px + (size_t)w * h * 4);
    while (lw > 1 && lh > 1) {
        const UINT nw = lw / 2, nh = lh / 2;
        const std::vector<uint8_t> &a = lv.back();
        std::vector<uint8_t> b((size_t)nw * nh * 4);
        for (UINT y = 0; y < nh; y++)
            for (UINT x = 0; x < nw; x++) {
                unsigned sa = 0, sc[3] = { 0, 0, 0 };
                for (UINT k = 0; k < 4; k++) {
                    const uint8_t *q = &a[((size_t)(2 * y + k / 2) * lw + 2 * x + k % 2) * 4];
                    sa += q[3];
                    for (int c = 0; c < 3; c++)
                        sc[c] += (unsigned)q[c] * q[3];
                }
                uint8_t *o = &b[((size_t)y * nw + x) * 4];
                for (int c = 0; c < 3; c++)
                    o[c] = (uint8_t)(sa ? (sc[c] + sa / 2) / sa : 0);
                o[3] = (uint8_t)((sa + 2) / 4);
            }
        lv.push_back(std::move(b));
        lw = nw;
        lh = nh;
    }
    lw = w;
    for (size_t i = 0; i < lv.size(); i++) {
        D3D11_SUBRESOURCE_DATA d = {};
        d.pSysMem = lv[i].data();
        d.SysMemPitch = lw * 4;
        sd.push_back(d);
        lw /= 2;
    }
    D3D11_TEXTURE2D_DESC td = {};
    td.Width = w;
    td.Height = h;
    td.MipLevels = (UINT)lv.size();
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_IMMUTABLE;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    ID3D11Texture2D *t = NULL;
    ID3D11ShaderResourceView *v = NULL;
    if (SUCCEEDED(s_f.dev->CreateTexture2D(&td, sd.data(), &t))) {
        s_f.dev->CreateShaderResourceView(t, NULL, &v);
        t->Release();
    }
    return v;
}

static void pic_load(int i)
{
    char path[MAX_PATH * 2];
    PngJob *j = new PngJob();

    s_pic_state[i] = -1;
    j->rgba = true;
    j->hr = E_FAIL;
    /* the button set that shows (the controller used last, or the player's pick: prompt_set.c), else the
     * sharper set's */
    if (!prompt_set_file(s_btn_pic[i].file, path, sizeof path))
        snprintf(path, sizeof path, "%s\\assets\\sharp\\%s.png", settings_save_dir(), s_btn_pic[i].file);
    for (char *q = path; *q; q++)
        if (*q == '/')
            *q = '\\';
    if (MultiByteToWideChar(CP_UTF8, 0, path, -1, j->path, MAX_PATH * 2)
        && GetFileAttributesW(j->path) != INVALID_FILE_ATTRIBUTES) {
        HANDLE th = CreateThread(NULL, 0, png_read, j, 0, NULL);
        if (th) {
            const DWORD waited = WaitForSingleObject(th, 5000);
            CloseHandle(th);
            if (waited != WAIT_OBJECT_0)
                j = NULL;                       /* still reading: the job is its now */
        }
    }
    if (j && SUCCEEDED(j->hr) && j->w == j->h && !(j->w & (j->w - 1)))
        s_pic[i] = rgba_mips_texture(j->px.data(), j->w, j->h);
    delete j;
    s_pic_state[i] = s_pic[i] ? 1 : -1;
    if (!s_pic[i])
        fprintf(stderr, "[GPAGE] no sharp %s picture (drawn instead)\n", s_btn_pic[i].file);
}

/* A button picture centred at (x, y), `size` page units tall; without the sharp
 * set a coloured disc with its letter. */
static void pic_draw(int i, float x, float y, float size, float a)
{
    /* Another button set shows: every picture read again. The ones in use may be in this frame's draw list
     * still, so they are let go one change later. */
    static int gen = -1;
    static ID3D11ShaderResourceView *old[PIC_COUNT];
    const int now = prompt_set_generation();
    if (now != gen) {
        gen = now;
        for (int k = 0; k < PIC_COUNT; k++) {
            if (old[k])
                old[k]->Release();
            old[k] = s_pic[k];
            s_pic[k] = NULL;
            s_pic_state[k] = 0;
        }
    }
    if (!s_pic_state[i])
        pic_load(i);
    const float hw = 0.5f * size * s_f.tx * 1.15f, hh = 0.5f * size;   /* square on the screen */
    const ImVec2 p0 = to_px(x - hw, y + hh), p1 = to_px(x + hw, y - hh);
    /* a soft warm glow behind it, as the Pub Menu's X has (overlay.cpp pub_x_prompt):
     * the game's trigger pictures are black, made for the pause screen's light frame */
    if (!s_blob)
        blob_make();
    if (s_blob) {
        const ImVec2 g0 = to_px(x - 1.5f * hw, y + 1.5f * hh), g1 = to_px(x + 1.5f * hw, y - 1.5f * hh);
        s_f.dl->AddImage(ImTextureRef((ImTextureID)(intptr_t)s_blob), g0, g1, ImVec2(0, 0),
                         ImVec2(1, 1), rgba(1.0f, 0.886f, 0.627f, a * (i >= PIC_L ? 0.55f : 0.3f)));
    }
    if (s_pic[i]) {
        state_set(CB_IMGUI | CB_MIPS);
        s_f.dl->AddImage(ImTextureRef((ImTextureID)(intptr_t)s_pic[i]), p0, p1, ImVec2(0, 0),
                         ImVec2(1, 1), rgba(1.0f, 1.0f, 1.0f, a));
        state_reset();
        return;
    }
    const ImVec2 c((p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f);
    const float r = (p1.y - p0.y) * 0.42f;
    const ImU32 col = s_btn_pic[i].col;
    s_f.dl->AddCircleFilled(c, r, (col & 0x00FFFFFFu) | ((ImU32)(a * 230.0f) << 24), 24);
    s_f.dl->AddCircle(c, r, IM_COL32(255, 255, 255, (int)(a * 120.0f)), 24, r * 0.1f);
    if (*s_btn_pic[i].letter) {
        ImFont *f = ImGui::GetIO().Fonts->Fonts[0];
        const ImVec2 ts = f->CalcTextSizeA(r * 1.3f, FLT_MAX, 0.0f, s_btn_pic[i].letter);
        s_f.dl->AddText(f, r * 1.3f, ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f),
                        IM_COL32(255, 255, 255, (int)(a * 255.0f)), s_btn_pic[i].letter);
    }
}

/* A key's name in a small box (the keyboard's prompts), centred at (x, y); its width. */
static float keycap(const char *name, float x, float y, float a, bool draw)
{
    GpText t = page_text(19.0f, 0, 0.0f, a);
    t.font = GP_FONT_TEXT;
    t.shadow = 0.0f;
    t.halo = 0.0f;
    t.r = t.g = t.b = 0.92f;
    const float w = gp_text_width(name, &t), pad = 12.0f * s_f.tx, bw = w + 2.0f * pad;
    if (draw) {
        /* the box follows the nearness in force (gp_prompts' smaller prompts set it); gp_text
         * sets its own from t.z, so the name is placed and sized by it here (2026-12-05: in
         * the narrow Back + Start box, German at 4:3, the names sat under empty boxes) */
        const float k = s_f.persp;
        const ImVec2 p0 = to_px(x - 0.5f * bw, y + 17.0f), p1 = to_px(x + 0.5f * bw, y - 17.0f);
        s_f.dl->AddRectFilled(p0, p1, rgba(0.08f, 0.07f, 0.05f, 0.75f * a), (p1.y - p0.y) * 0.25f);
        s_f.dl->AddRect(p0, p1, rgba(STY_RGB[0], STY_RGB[1], STY_RGB[2], 0.8f * a),
                        (p1.y - p0.y) * 0.25f, 0, 1.5f);
        t.align = GP_ALIGN_CENTRE;
        t.size *= k;
        /* half the pen's offset back (place() takes it off a centred text): the name stood left in its box */
        gp_text(x * k + 0.5f * STY_PEN * t.size / GP_TEXT_DIV, (y - 0.17f * t.size / k) * k, name, &t);     /* ConkerFont's
                                                                                                             * capitals centred */
    }
    return bw;
}

extern "C" float gp_keycap(const char *name, float x, float y, float a, int draw)
{
    if (!s_f.dl || !name)
        return 0.0f;
    return keycap(name, x, y, a, draw != 0);
}

/* ── Prompts ──────────────────────────────────────────────────────────── */

static int s_prompt_pad = -1;           /* this frame's: the pad's pictures (1) or key names */

/* One prompt's icon (a picture or a key box) at x (its left), its width. key: the key name to show while the keys
 * are shown (gp_prompts_keys, to-do 481), NULL = the kit's own. */
static float prompt_icon(int b, float x, float y, float a, bool draw, const char *key = NULL)
{
    if (b == GP_BTN_LB_F || (b == GP_BTN_BUMPERS && s_prompt_pad)) {
        /* to-do 367: a small box either way (no picture of the shoulder buttons); 481: LB and RB */
        const char *name = b == GP_BTN_BUMPERS ? "LB  RB" : s_prompt_pad ? "LB" : key ? key : "F";
        const float w = keycap(name, 0.0f, y, a, false);
        if (draw)
            keycap(name, x + 0.5f * w, y, a, true);
        return w;
    }
    if (!s_prompt_pad && (key || b == GP_BTN_BUMPERS)) {
        const char *name = key ? key : "\xE2\x86\x90 \xE2\x86\x92";   /* GP_BTN_BUMPERS: the arrow keys */
        const float w = keycap(name, 0.0f, y, a, false);
        if (draw)
            keycap(name, x + 0.5f * w, y, a, true);
        return w;
    }
    if (s_prompt_pad) {
        const float s = GL_PROMPT_ICON, w = s * s_f.tx * 1.15f;
        if (b == GP_BTN_TABS) {             /* the triggers: bigger, their shape is narrow */
            const float st = s * 1.3f, wt = st * s_f.tx * 1.15f * 0.7f;
            if (draw) {
                pic_draw(PIC_L, x + 0.5f * wt, y, st, a);
                pic_draw(PIC_R, x + 1.5f * wt + 4.0f, y, st, a);
            }
            return 2.0f * wt + 4.0f;
        }
        static const int pics[] = { PIC_A, PIC_B, PIC_X, PIC_Y, -1, PIC_STICK };
        if (draw)
            pic_draw(pics[b], x + 0.5f * w, y, s, a);
        return w;
    }
    /* key names: the menus' keys (controls.c s_menu), Page Up / Page Down for tabs */
    static const char *const keys[] = { "Enter", "Esc", "X", "Y", "PgUp  PgDn",
                                        "\xE2\x86\x90 \xE2\x86\x92" };
    const float w = keycap(keys[b], 0.0f, y, a, false);
    if (draw)
        keycap(keys[b], x + 0.5f * w, y, a, true);
    return w;
}

/* Where each prompt was drawn this frame (pixels), for clicks. */
struct PromptBox {
    int btn;
    ImVec2 mn, mx;
};
static std::vector<PromptBox> s_prompt_boxes;

extern "C" void gp_prompts(const int *buttons, const char *const *words, int n)
{
    if (!s_f.dl || n <= 0)
        return;
    if (s_prompt_pad < 0)
        s_prompt_pad = prompt_set_pick() >= 0 ? prompt_set_pick() : overlay_pad_last() ? 1 : 0;
    const float py = s_f.prompt_y != 0.0f ? s_f.prompt_y : GL_PROMPT_Y;   /* to-do 355: gp_prompts_y */
    GpText t = page_text(GL_PROMPT_SIZE, 1, 0.5f, 0.9f);
    t.halo = 0.4f;
    if (s_f.prompt_lit) {               /* to-do 367: gp_prompts_bright: no pulse, full strength */
        t.glow = 0;
        t.strength = 0.0f;
        t.a = 1.0f;
    }
    /* to-do 354: gp_prompts_size (smaller, closer together) */
    const float k0 = s_f.prompt_k > 0.0f ? s_f.prompt_k : 1.0f;
    const float gap_icon = 12.0f, gap = s_f.prompt_gap > 0.0f ? s_f.prompt_gap : 54.0f;
    t.size *= k0;
    float total = 0.0f;
    std::vector<float> wi((size_t)n), ww((size_t)n);
    for (int i = 0; i < n; i++) {
        wi[i] = prompt_icon(buttons[i], 0.0f, py, 1.0f, false, i < 8 ? s_f.prompt_keys[i] : NULL) * k0;
        ww[i] = gp_text_width(words[i], &t);
        total += wi[i] + gap_icon * k0 + ww[i] + (i ? gap * k0 : 0.0f);
    }
    /* to-do 355: placed by gp_prompts_y in a column and wider than it (Japanese, four
     * prompts): smaller, to fit (other pages as before) */
    const float fitw = s_f.prompt_w > 0.0f ? s_f.prompt_w   /* to-do 354: gp_prompts_fit */
                     : s_f.col && s_f.prompt_y != 0.0f ? 1.9f * page_half_width() : 0.0f;
    if (fitw > 0.0f && total > fitw) {
        const float k = fitw / total;
        t.size *= k;
        total = 0.0f;
        for (int i = 0; i < n; i++) {
            wi[i] *= k;
            ww[i] = gp_text_width(words[i], &t);
            total += wi[i] + gap_icon * k0 * k + ww[i] + (i ? gap * k0 * k : 0.0f);
        }
    }
    const float kk = t.size < GL_PROMPT_SIZE ? t.size / GL_PROMPT_SIZE : 1.0f;   /* = k0 x the fit's */
    float x = s_f.prompt_x - 0.5f * total;
    s_prompt_boxes.clear();
    for (int i = 0; i < n; i++) {
        const float x0 = x;
        if (kk < 1.0f) {
            /* the pictures smaller too: drawn as prompt_icon does, at the smaller size */
            const float save = s_f.persp;
            s_f.persp = kk;
            prompt_icon(buttons[i], x / kk, py / kk, s_f.alpha, true, i < 8 ? s_f.prompt_keys[i] : NULL);
            s_f.persp = save;
        } else
            prompt_icon(buttons[i], x, py, s_f.alpha, true, i < 8 ? s_f.prompt_keys[i] : NULL);
        x += wi[i] + gap_icon * kk;
        t.align = GP_ALIGN_LEFT;
        /* the pen offset (24 x s) brought back: the word starts where asked */
        gp_text(x + STY_PEN * t.size / GP_TEXT_DIV, py + 2.0f, words[i], &t);
        x += ww[i];
        PromptBox b;
        b.btn = buttons[i];
        b.mn = to_px(x0, py + 28.0f);
        b.mx = to_px(x, py - 28.0f);
        s_prompt_boxes.push_back(b);
        x += gap * kk;
    }
}

extern "C" int gp_prompt_clicked(void)
{
    const ImVec2 m = ImGui::GetIO().MousePos;
    if (ImGui::IsMouseClicked(0))
        for (const PromptBox &pb : s_prompt_boxes)
            if (m.x >= pb.mn.x && m.x <= pb.mx.x && m.y >= pb.mn.y && m.y <= pb.mx.y)
                return pb.btn;
    return -1;
}

/* ── Lists ────────────────────────────────────────────────────────────── */

struct RowCopy {
    GpRow r;
    std::string label, value, value_off, desc;
};
static std::vector<RowCopy> s_lrows;
static std::string s_ltitle;
static std::vector<std::string> s_ltabs;
static std::string s_word_off, s_word_on;

static bool row_stop(const GpRow &r)
{
    return r.kind == GP_ROW_ACTION || r.kind == GP_ROW_CHOICE || r.kind == GP_ROW_TOGGLE
           || r.kind == GP_ROW_SLIDER || (r.kind == GP_ROW_TEXT && !r.inert);
}

static bool row_changes(const GpRow &r)
{
    return r.kind == GP_ROW_CHOICE || r.kind == GP_ROW_TOGGLE || r.kind == GP_ROW_SLIDER;
}

extern "C" void gp_list_open(GpList *l)
{
    memset(l, 0, sizeof *l);
    l->cursor = -1;
    l->opened_at = -1.0;
    l->last_mx = l->last_my = -FLT_MAX;
    l->pad_last = -1;
}

/* To-do 320: s_lk for this frame's column (1 without one: other pages as before). */
static void list_squeeze(void)
{
    const float half = page_half_width();
    s_lk = s_f.col && half < GL_HALF_NEED ? half / GL_HALF_NEED : 1.0f;
}

extern "C" void gp_list_begin(GpList *l, const char *title, const char *const *tabs, int ntabs)
{
    list_squeeze();
    if (l->opened_at < 0.0)
        l->opened_at = ImGui::GetTime();
    s_lrows.clear();
    s_ltitle = title ? title : "";
    s_ltabs.clear();
    for (int i = 0; i < ntabs && tabs; i++)
        s_ltabs.push_back(tabs[i] ? tabs[i] : "");
    if (l->tab >= (int)s_ltabs.size())
        l->tab = 0;
}

extern "C" void gp_list_row(GpList *l, const GpRow *r)
{
    (void)l;
    if (!r || s_lrows.size() >= GP_LIST_MAX)
        return;
    RowCopy c;
    c.r = *r;
    c.label = r->label ? r->label : "";
    c.value = r->value ? r->value : "";
    c.value_off = r->value_off ? r->value_off : "";
    c.desc = r->desc ? r->desc : "";
    s_lrows.push_back(std::move(c));
}

/* To-do 354 (the centred descriptions of the Back + Start list and the cheat menu): lines of
 * even length, no word alone on the last (a narrow box's "the F2 / menu."): the narrowest width
 * that still wraps to as few lines as `width` does. The last answer kept (a description
 * changes only with the cursor); one line: `width`, worked out each time. */
static float balanced_width(const std::string &d, const GpText *t, float width)
{
    static std::string s_text;
    static float s_w, s_size, s_res;
    const int n = gp_text_lines(width, d.c_str(), t);
    if (n <= 1)
        return width;
    if (d == s_text && s_w == width && s_size == t->size)
        return s_res;
    float lo = 0.3f * width, hi = width;
    for (int i = 0; i < 14; i++) {
        const float mid = 0.5f * (lo + hi);
        if (gp_text_lines(mid, d.c_str(), t) > n)
            lo = mid;
        else
            hi = mid;
    }
    s_text = d;
    s_w = width;
    s_size = t->size;
    s_res = hi;
    return hi;
}

/* The pad or the keys pressed this frame: the prompts follow the last. */
static void input_kind(GpList *l)
{
    static const ImGuiKey pads[] = {
        ImGuiKey_GamepadFaceDown, ImGuiKey_GamepadFaceRight, ImGuiKey_GamepadFaceLeft,
        ImGuiKey_GamepadFaceUp, ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadDpadDown,
        ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadL2,
        ImGuiKey_GamepadR2, ImGuiKey_GamepadL1, ImGuiKey_GamepadR1, ImGuiKey_GamepadStart,
    };
    static const ImGuiKey keys[] = {
        ImGuiKey_UpArrow, ImGuiKey_DownArrow, ImGuiKey_LeftArrow, ImGuiKey_RightArrow,
        ImGuiKey_W, ImGuiKey_A, ImGuiKey_S, ImGuiKey_D, ImGuiKey_E, ImGuiKey_Q, ImGuiKey_Enter,
        ImGuiKey_Space, ImGuiKey_Escape, ImGuiKey_Backspace, ImGuiKey_PageUp, ImGuiKey_PageDown,
    };
    static int forced = -2;
    if (forced == -2) {                 /* the Pub Menu prompt's test switch (overlay.cpp) */
        const char *e = getenv("RECOMP_PUB_PROMPT_PAD");
        forced = e && *e ? (*e == '1' ? 1 : 0) : -1;
    }
    if (l->pad_last < 0)
        l->pad_last = overlay_pad_last() ? 1 : 0;
    for (ImGuiKey k : pads)
        if (ImGui::IsKeyPressed(k, false))
            l->pad_last = 1;
    for (ImGuiKey k : keys)
        if (ImGui::IsKeyPressed(k, false))
            l->pad_last = 0;
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::GetIO().MouseWheel != 0.0f)
        l->pad_last = 0;
    if (forced >= 0)
        l->pad_last = forced;
    s_prompt_pad = prompt_set_pick() >= 0 ? prompt_set_pick() : l->pad_last;    /* the player's pick first (Button Prompts) */
}

/* To-do 367 (the Servers page, drawn by hand): the prompts follow the pad or the keys as a list's do. *pad_last
 * starts at -1 (then the overlay's last input decides) and is kept by the caller from frame to frame. */
extern "C" void gp_input_kind(int *pad_last)
{
    GpList tmp;
    memset(&tmp, 0, sizeof tmp);
    tmp.pad_last = *pad_last;
    input_kind(&tmp);
    *pad_last = tmp.pad_last;
}

/* A chevron (an arrow head) at (x, y) page units, pointing dir (-1 left, 1 right,
 * -2 up, 2 down), `size` tall, in the letters' colour with a soft glow. */
static void chevron(float x, float y, int dir, float size, float r, float g, float b, float a)
{
    const ImVec2 c = to_px(x, y);
    const float h = size * s_f.ky * 0.5f, w = h * 0.75f;
    ImVec2 p[3];
    if (dir == -1 || dir == 1) {
        p[0] = ImVec2(c.x + dir * w, c.y);
        p[1] = ImVec2(c.x - dir * w * 0.6f, c.y - h);
        p[2] = ImVec2(c.x - dir * w * 0.6f, c.y + h);
    } else {
        const float v = dir > 0 ? 1.0f : -1.0f;
        p[0] = ImVec2(c.x, c.y + v * w);
        p[1] = ImVec2(c.x - h, c.y - v * w * 0.6f);
        p[2] = ImVec2(c.x + h, c.y - v * w * 0.6f);
    }
    for (int k = 0; k < 8; k++) {       /* the glow */
        const float ang = (float)k * 0.785398f, d = h * 0.12f;
        const ImVec2 o(cosf(ang) * d, sinf(ang) * d);
        s_f.dl->AddTriangleFilled(ImVec2(p[0].x + o.x, p[0].y + o.y),
                                  ImVec2(p[1].x + o.x, p[1].y + o.y),
                                  ImVec2(p[2].x + o.x, p[2].y + o.y),
                                  rgba(1.0f, 0.86f, 0.6f, a * 0.08f));
    }
    s_f.dl->AddTriangleFilled(ImVec2(p[0].x + 1.5f, p[0].y + 2.0f),
                              ImVec2(p[1].x + 1.5f, p[1].y + 2.0f),
                              ImVec2(p[2].x + 1.5f, p[2].y + 2.0f), rgba(0, 0, 0, a * 0.5f));
    s_f.dl->AddTriangleFilled(p[0], p[1], p[2], rgba(r, g, b, a));
}

/* A text squeezed to `maxw` page units if it is wider (smaller letters). */
static float fit_size(const char *s, GpText *t, float maxw)
{
    const float w = gp_text_width(s, t);
    if (w > maxw && w > 0.0f)
        t->size *= maxw / w;
    return t->size;
}

static bool s_lflat;                    /* GpList.flat of the list drawn now */

/* The row's look as the game lights a list's row (row_draw in game_page.cpp). */
static GpText row_look(float size, float L, float a, bool greyed)
{
    GpText t = page_text(size * (1.0f + L * 0.125f), 1, 0.5f,
                         a * (greyed ? 0.38f : 0.7f + 0.3f * cosf(s_f.clock * 7.0f) * L));
    for (int c = 0; c < 3; c++)
        (&t.r)[c] = STY_RGB[c] + (STY_LIT[c] - STY_RGB[c]) * (greyed ? 0.3f * L : L);
    t.z = QP_ROW_Z + (s_lflat ? 0.0f : STY_MOVE[2] * L * 0.5f);     /* half the game's nearness: long lists */
    t.halo = 0.8f - 0.25f * L;
    return t;
}

struct ListGeo {
    float top;                  /* the list's top edge */
    int visible;                /* rows that fit */
    float tab_y, desc_y;
};

static ListGeo list_geo(void)
{
    ListGeo g;
    float y = GL_TITLE_Y;
    if (!s_ltitle.empty())
        y -= 86.0f;
    g.tab_y = y;
    if (s_ltabs.size() > 1)
        y -= 64.0f;
    g.desc_y = y;
    y -= s_desc_h > 0.0f ? s_desc_h     /* to-do 354: the list's own */
       : s_lk < 1.0f ? 110.0f : 84.0f;  /* two lines of description (to-do 320: a narrow
                                           column's, up to four smaller ones) */
    g.top = y;
    g.visible = (int)((g.top - GL_LIST_BOTTOM) / GL_ROW_PITCH);
    return g;
}

/* The tab bar: the titles in a row, the shown one lit; LT / RT (or Page Up / Page
 * Down) at its ends. Returns the tab clicked, or -1. */
static int draw_tabs(GpList *l, float y, bool clicked, ImVec2 m)
{
    const int n = (int)s_ltabs.size();
    std::vector<float> w((size_t)n);
    float total = 0.0f;
    GpText base = page_text(GL_TAB_SIZE, 1, 0.5f, 1.0f);
    for (int i = 0; i < n; i++) {
        w[i] = gp_text_width(s_ltabs[i].c_str(), &base);
        total += w[i] + (i ? GL_TAB_GAP : 0.0f);
    }
    /* between the switch's pictures at the ends, inside the picture */
    const float maxw = 2.0f * page_half_width() - 330.0f, k = total > maxw ? maxw / total : 1.0f;
    float x = -0.5f * total * k;
    int hit = -1;
    for (int i = 0; i < n; i++) {
        const bool on = i == l->tab;
        GpText t = page_text(GL_TAB_SIZE * k * (on ? 1.12f : 1.0f), on ? 3 : 1, on ? 0.9f : 0.5f,
                             s_f.alpha * (on ? 1.0f : 0.55f));
        if (on)
            t.r = t.g = t.b = 1.0f;
        t.halo = on ? 1.0f : 0.3f;
        t.align = GP_ALIGN_CENTRE;
        const float cx = x + 0.5f * w[i] * k;
        Run r;
        place(&r, &t, cx, y, s_ltabs[i].c_str());
        draw_run(r, &t);
        ImVec2 mn, mx;
        run_box(r, &mn, &mx);
        if (clicked && m.x >= mn.x - 8 && m.x <= mx.x + 8 && m.y >= mn.y - 10 && m.y <= mx.y + 10)
            hit = i;
        x += (w[i] + GL_TAB_GAP) * k;
    }
    /* the switch at the ends: the pad's L / R, or the keys */
    const float ends = 0.5f * total * k + 60.0f;
    if (s_prompt_pad) {
        pic_draw(PIC_L, -ends, y - 2.0f, 52.0f, 0.9f * s_f.alpha);
        pic_draw(PIC_R, ends, y - 2.0f, 52.0f, 0.9f * s_f.alpha);
    } else {
        keycap("PgUp", -ends - 10.0f, y - 4.0f, 0.85f * s_f.alpha, true);
        keycap("PgDn", ends + 10.0f, y - 4.0f, 0.85f * s_f.alpha, true);
    }
    return hit;
}

/* The heading rows: centred, gold, with a line either side. */
static void draw_heading(const RowCopy &rc, float yc, float a)
{
    GpText t = page_text(GL_HEAD_SIZE, 1, 0.5f, a * 0.95f);
    t.r = GOLD[0];
    t.g = GOLD[1];
    t.b = GOLD[2];
    t.align = GP_ALIGN_CENTRE;
    t.halo = 0.5f;
    fit_size(rc.label.c_str(), &t, 900.0f * s_lk);
    const float w = gp_text_width(rc.label.c_str(), &t);
    gp_text(0.0f, yc + 2.0f, rc.label.c_str(), &t);
    const float x0 = 0.5f * w + 40.0f, x1 = 480.0f * s_lk;
    if (x1 > x0) {
        const ImU32 c = rgba(GOLD[0], GOLD[1], GOLD[2], a * 0.35f);
        s_f.dl->AddLine(to_px(-x1, yc - 2.0f), to_px(-x0, yc - 2.0f), c, 1.5f);
        s_f.dl->AddLine(to_px(x0, yc - 2.0f), to_px(x1, yc - 2.0f), c, 1.5f);
    }
}

/* Where the value parts of a row were drawn (pixels), for clicks. */
struct RowHit {
    ImVec2 mn, mx;              /* the whole row */
    float off_x1, on_x0;        /* a toggle: Off's right edge, On's left edge */
    float bar_x0, bar_x1;       /* a slider's bar */
    float value_cx;             /* a choice: the value's middle */
};

static void draw_row(GpList *l, int i, float yc, float a, RowHit *hit)
{
    const RowCopy &rc = s_lrows[(size_t)i];
    const GpRow &r = rc.r;
    const float L = l->lit[i];
    hit->mn = to_px(GL_LABEL_X - 30.0f, yc + 0.5f * GL_ROW_PITCH);
    hit->mx = to_px(GL_BAR_X1 + 170.0f * s_lk, yc - 0.5f * GL_ROW_PITCH);
    hit->off_x1 = hit->on_x0 = hit->bar_x0 = hit->bar_x1 = hit->value_cx = 0.0f;
    if (r.kind == GP_ROW_HEADING) {
        draw_heading(rc, yc, a);
        return;
    }
    if (r.kind == GP_ROW_NOTE) {
        GpText t = page_text(22.0f, 0, 0.0f, a * 0.7f);
        t.font = GP_FONT_TEXT;
        t.halo = 0.0f;
        t.align = GP_ALIGN_CENTRE;
        fit_size(rc.label.c_str(), &t, 1000.0f * s_lk);
        gp_text(0.0f, yc + 6.0f, rc.label.c_str(), &t);
        return;
    }
    /* the label, left */
    GpText t = row_look(GL_ROW_SIZE, L, a, r.greyed != 0);
    const float lx = GL_LABEL_X + (r.indent ? GL_INDENT : 0.0f);
    float lw = (r.kind == GP_ROW_ACTION ? 2.0f * -GL_LABEL_X : GL_LABEL_W)
               - (r.indent ? GL_INDENT : 0.0f);
    /* to-do 320: closed up, the label (lit: 1/8 bigger) ends before the value's chevron */
    if (s_lk < 1.0f && r.kind != GP_ROW_ACTION) {
        const float room = (GL_VALUE_X - GL_CHEV_DX - 24.0f * s_lk - lx) / 1.15f;
        if (lw > room)
            lw = room;
    }
    fit_size(rc.label.c_str(), &t, lw);
    s_f.persp = persp_of(t.z);
    if (r.kind == GP_ROW_ACTION) {      /* a plain line: centred, as the game's 'N' rows */
        t.align = GP_ALIGN_CENTRE;
        gp_text(0.0f, yc + STY_MOVE[1] * L * 0.5f, rc.label.c_str(), &t);
        s_f.persp = 1.0f;
        return;
    }
    gp_text(lx + STY_PEN * t.size / GP_TEXT_DIV, yc + STY_MOVE[1] * L * 0.5f, rc.label.c_str(), &t);
    s_f.persp = 1.0f;
    /* to-do 59: a wide choice's value from the label's end (as lit: 1/8 bigger) to the
     * right chevron, which stays where every choice has it */
    float vx = GL_VALUE_X, cdx = GL_CHEV_DX, vw = GL_VALUE_W;
    if (r.kind == GP_ROW_CHOICE && r.wide) {
        const float x0 = lx + STY_PEN * t.size / GP_TEXT_DIV
                         + 1.15f * gp_text_width(rc.label.c_str(), &t) + 30.0f * s_lk;
        const float x1 = GL_VALUE_X + GL_CHEV_DX;
        if (x1 - x0 > 2.0f * GL_CHEV_DX) {
            vx = 0.5f * (x0 + x1);
            cdx = 0.5f * (x1 - x0);
            vw = 2.0f * cdx - 60.0f * s_lk;
        }
    }

    /* the value, right */
    GpText v = row_look(GL_ROW_SIZE * 0.88f, L, a, r.greyed != 0);
    v.z = QP_ROW_Z;                     /* the values stay put while lit */
    v.align = GP_ALIGN_CENTRE;
    const float chev_a = a * (r.greyed ? 0.25f : 0.45f + 0.45f * L);
    if (r.kind == GP_ROW_CHOICE) {
        fit_size(rc.value.c_str(), &v, vw);
        gp_text(vx, yc, rc.value.c_str(), &v);
        chevron(vx - cdx, yc, -1, 22.0f, v.r, v.g, v.b, chev_a);
        chevron(vx + cdx, yc, 1, 22.0f, v.r, v.g, v.b, chev_a);
        hit->value_cx = to_px(vx, yc).x;
    } else if (r.kind == GP_ROW_TEXT) {  /* to-dos 341 / 342: the value alone, as a choice's */
        if (r.swatch) {                 /* to-do 545: the colour itself */
            const ImVec2 p = to_px(GL_VALUE_X, yc + 8.0f), q = to_px(GL_VALUE_X, yc + 8.0f - 0.5f * GL_ROW_PITCH);
            hud_colour_splotch(s_f.dl, p.x, p.y, (q.y - p.y) * (1.0f + 0.12f * L), r.rgb, v.a * s_f.alpha);
        } else {
            fit_size(rc.value.c_str(), &v, GL_VALUE_W + 2.0f * GL_CHEV_DX - 60.0f * s_lk);
            gp_text(GL_VALUE_X, yc, rc.value.c_str(), &v);
        }
    } else if (r.kind == GP_ROW_TOGGLE) {
        /* "Off \ On" as the game's 'O' rows: the value bright, the rest at 0.3 */
        const char *w_off = rc.value_off.empty() ? s_word_off.c_str() : rc.value_off.c_str();
        const char *w_on = rc.value.empty() ? s_word_on.c_str() : rc.value.c_str();
        GpText p = v;
        p.align = GP_ALIGN_LEFT;
        const float o = STY_PEN * p.size / GP_TEXT_DIV;
        const float wo = gp_text_width(w_off, &p), ws = gp_text_width("\\", &p);
        const float wn = gp_text_width(w_on, &p), sp = 16.0f;
        float x = GL_VALUE_X - 0.5f * (wo + ws + wn + 2.0f * sp);
        const float va = v.a;
        p.a = r.on ? va * 0.3f : va;
        p.glow = r.on ? 0 : 1;
        gp_text(x + o, yc, w_off, &p);
        hit->off_x1 = to_px(x + wo + 0.5f * sp, yc).x;
        x += wo + sp;
        p.a = va * 0.3f;
        p.glow = 0;
        gp_text(x + o, yc, "\\", &p);
        x += ws + sp;
        hit->on_x0 = to_px(x - 0.5f * sp, yc).x;
        p.a = r.on ? va : va * 0.3f;
        p.glow = r.on ? 1 : 0;
        gp_text(x + o, yc, w_on, &p);
    } else if (r.kind == GP_ROW_SLIDER) {
        const float f = r.frac < 0.0f ? 0.0f : r.frac > 1.0f ? 1.0f : r.frac;
        const ImVec2 b0 = to_px(GL_BAR_X0, yc + 5.0f), b1 = to_px(GL_BAR_X1, yc - 5.0f);
        const float xf = b0.x + (b1.x - b0.x) * f, rad = (b1.y - b0.y) * 0.5f;
        s_f.dl->AddRectFilled(ImVec2(b0.x, b0.y + 1.0f), ImVec2(b1.x, b1.y + 1.0f),
                              rgba(0, 0, 0, a * 0.5f), rad);
        s_f.dl->AddRectFilled(b0, b1, rgba(v.r, v.g, v.b, a * 0.22f), rad);
        s_f.dl->AddRectFilled(b0, ImVec2(xf, b1.y), rgba(v.r, v.g, v.b, v.a * 0.9f), rad);
        const ImVec2 kc(xf, (b0.y + b1.y) * 0.5f);
        s_f.dl->AddCircleFilled(kc, rad * 2.2f, rgba(1.0f, 0.86f, 0.6f, a * 0.12f * (1.0f + L)), 20);
        s_f.dl->AddCircleFilled(kc, rad * 1.5f, rgba(v.r, v.g, v.b, a * (0.7f + 0.3f * L)), 20);
        hit->bar_x0 = b0.x;
        hit->bar_x1 = b1.x;
        GpText vt = v;
        vt.size = GL_ROW_SIZE * 0.75f;
        vt.align = GP_ALIGN_LEFT;
        gp_text(GL_BAR_X1 + 24.0f + STY_PEN * vt.size / GP_TEXT_DIV, yc + 2.0f, rc.value.c_str(),
                &vt);
    }
}

static int next_stop(int from, int dir)
{
    const int n = (int)s_lrows.size();
    for (int k = 1; k <= n; k++) {
        const int i = ((from + dir * k) % n + n) % n;
        if (row_stop(s_lrows[(size_t)i].r))
            return i;
    }
    return from;
}

/* To-do 320: after the wheel or a chevron scrolled the view, the cursor inside it with
 * the row of room the next frame keeps round it (inside the bare view, that frame
 * pulled the view back to the cursor: the list's last rows, the setup's Continue,
 * were out of the mouse's reach while the cursor sat high). */
static void cursor_into_view(GpList *l, int visible, int n)
{
    const int first = (int)(l->scroll_to + 0.5f), last = first + visible - 1;
    const int lo = first > 0 ? first + 1 : 0, hi = last < n - 1 ? last - 1 : n - 1;
    if (l->cursor < lo)
        l->cursor = next_stop(lo - 1, 1);
    else if (l->cursor > hi)
        l->cursor = next_stop(hi + 1, -1);
}

static GpEvent event_of(int kind, int row)
{
    GpEvent e = {};
    e.kind = kind;
    e.row = row;
    e.id = row >= 0 && row < (int)s_lrows.size() ? s_lrows[(size_t)row].r.id : 0;
    return e;
}

extern "C" GpEvent gp_list_end(GpList *l)
{
    ImGuiIO &io = ImGui::GetIO();
    const double now = ImGui::GetTime(), age = now - l->opened_at;
    const float dt = io.DeltaTime > 0.0f && io.DeltaTime < 0.5f ? io.DeltaTime : 1.0f / 60.0f;
    const int n = (int)s_lrows.size();
    GpEvent ev = {};
    ev.row = -1;

    s_lflat = l->flat != 0;
    s_word_off = gp_tr("Off");
    s_word_on = gp_tr("On");
    list_squeeze();
    s_pitch = l->row_pitch > 0.0f ? l->row_pitch : 42.0f;
    s_desc_h = l->desc_h;
    /* to-do 354: the widest action row's label, unlit and fitted as draw_row fits it */
    l->rows_w = 0.0f;
    for (const RowCopy &rc : s_lrows) {
        if (rc.r.kind != GP_ROW_ACTION || rc.label.empty())
            continue;
        GpText lt = row_look(GL_ROW_SIZE, 0.0f, 1.0f, rc.r.greyed != 0);
        fit_size(rc.label.c_str(), &lt, 2.0f * -GL_LABEL_X);
        l->rows_w = fmaxf(l->rows_w, gp_text_width(rc.label.c_str(), &lt));
    }
    input_kind(l);
    l->alpha = approach(l->alpha, 1.0f, dt / GP_FADE_SEC);
    const float A = l->alpha * s_f.alpha;
    ListGeo g = list_geo();
    if (l->max_rows > 0 && g.visible > l->max_rows)
        g.visible = l->max_rows;        /* to-do 355: a short list */
    /* the lowest shown row's lower edge, in the whole picture's units (a column scales y too) */
    l->bottom = (g.top - (float)(n < g.visible ? n : g.visible) * GL_ROW_PITCH)
                * (s_f.ky0 > 0.0f ? s_f.ky / s_f.ky0 : 1.0f);

    /* the cursor on a row that takes it */
    if (n && (l->cursor < 0 || l->cursor >= n || !row_stop(s_lrows[(size_t)l->cursor].r)))
        l->cursor = next_stop(l->cursor < 0 ? -1 : l->cursor, 1);

    /* input */
    const bool armed = age >= GP_ARM_SEC;
    const int in = armed ? gp_input() : 0;
    const ImVec2 m = io.MousePos;
    const bool mvalid = ImGui::IsMousePosValid(&m);
    const bool moved = mvalid && l->last_mx != -FLT_MAX && (m.x != l->last_mx || m.y != l->last_my);
    const bool clicked = armed && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    l->last_mx = m.x;
    l->last_my = m.y;

    if (in & GP_IN_BACK) {
        ev = event_of(GP_EV_BACK, l->cursor);
        gp_sound(GP_CUE_BACK);
    }
    const int ntabs = (int)s_ltabs.size();
    int tab_to = -1;
    if (ntabs > 1 && armed) {
        /* the triggers, as the prompt shows them (the user, 2026-12-02: "change our
         * binds to the triggers (l2/r2)"; LB / RB until then) */
        if (key(ImGuiKey_GamepadL2) || key(ImGuiKey_PageUp))
            tab_to = (l->tab + ntabs - 1) % ntabs;
        if (key(ImGuiKey_GamepadR2) || key(ImGuiKey_PageDown))
            tab_to = (l->tab + 1) % ntabs;
    }
    if (n && ev.kind == GP_EV_NONE && tab_to < 0) {
        const GpRow &cr = s_lrows[(size_t)l->cursor].r;
        if (in & (GP_IN_UP | GP_IN_DOWN)) {
            const int dir = (in & GP_IN_UP) ? -1 : 1;
            const int to = next_stop(l->cursor, dir);
            /* a held key's repeats stop at the list's end (a press still wraps round) */
            const bool wraps = dir > 0 ? to < l->cursor : to > l->cursor;
            if (to != l->cursor && !(wraps && (in & GP_IN_REPEAT))) {
                l->cursor = to;
                gp_sound(GP_CUE_VERT);
            }
        } else if (in & (GP_IN_LEFT | GP_IN_RIGHT)) {
            if (row_changes(cr)) {
                if (cr.greyed)
                    gp_sound(GP_CUE_CANT);
                else {
                    ev = event_of((in & GP_IN_LEFT) ? GP_EV_LEFT : GP_EV_RIGHT, l->cursor);
                    gp_sound(GP_CUE_HORIZ);
                }
            }
        } else if (in & GP_IN_CHOOSE) {
            if (cr.greyed)
                gp_sound(GP_CUE_CANT);
            else if (cr.kind != GP_ROW_SLIDER) {
                ev = event_of(GP_EV_CHOOSE, l->cursor);
                gp_sound(cr.kind == GP_ROW_ACTION ? GP_CUE_SELECT : GP_CUE_HORIZ);
            }
        }
    }

    /* the wheel scrolls the view; the cursor stays inside it */
    const int maxfirst = n > g.visible ? n - g.visible : 0;
    if (io.MouseWheel != 0.0f && n > g.visible) {
        l->scroll_to -= io.MouseWheel * 2.0f;
        l->scroll_to = l->scroll_to < 0.0f ? 0.0f : l->scroll_to > maxfirst ? (float)maxfirst
                                                                              : l->scroll_to;
        cursor_into_view(l, g.visible, n);
    } else if (n) {                     /* keep the cursor in view, a row of room */
        const int c = l->cursor, first = (int)(l->scroll_to + 0.5f);
        if (c < first + 1)
            l->scroll_to = (float)(c - 1 < 0 ? 0 : c - 1);
        else if (c > first + g.visible - 2)
            l->scroll_to = (float)(c - g.visible + 2 > maxfirst ? maxfirst : c - g.visible + 2);
        if (n <= g.visible)
            l->scroll_to = 0.0f;
    }
    l->scroll = approach(l->scroll, l->scroll_to, dt * GL_SCROLL_RATE *
                         (1.0f + fabsf(l->scroll_to - l->scroll)));

    /* title, tabs */
    if (!s_ltitle.empty()) {
        GpText t = page_text(GL_TITLE_SIZE, 3, 0.9f, A);
        t.font = GP_FONT_TITLE;
        t.r = GOLD[0];
        t.g = GOLD[1];
        t.b = GOLD[2];
        t.align = GP_ALIGN_CENTRE;
        fit_size(s_ltitle.c_str(), &t, s_f.col ? fminf(1100.0f, 1.9f * page_half_width()) : 1100.0f);
        gp_text(0.0f, GL_TITLE_Y, s_ltitle.c_str(), &t);
    }
    if (ntabs > 1) {
        const int hit = draw_tabs(l, g.tab_y, clicked, m);
        if (hit >= 0 && hit != l->tab)
            tab_to = hit;
    }
    if (tab_to >= 0 && ev.kind != GP_EV_BACK) {
        l->tab = tab_to;
        l->cursor = -1;
        l->scroll = l->scroll_to = 0.0f;
        memset(l->lit, 0, sizeof l->lit);
        ev = event_of(GP_EV_TAB, -1);
        ev.tab = tab_to;
        gp_sound(GP_CUE_HORIZ);
    }

    /* the description line: the row with the cursor */
    if (n && l->cursor >= 0 && !s_lrows[(size_t)l->cursor].desc.empty() && ev.kind != GP_EV_TAB) {
        GpText t = page_text(GL_DESC_SIZE, 0, 0.0f, A * 0.92f);
        t.font = GP_FONT_TEXT;
        t.halo = 0.0f;
        t.r = 0.86f;
        t.g = 0.84f;
        t.b = 0.72f;
        const std::string &d = s_lrows[(size_t)l->cursor].desc;
        const float dw = GL_DESC_W;
        /* two lines; a longer one gets smaller letters (three lines at most) */
        const float lines = gp_text_width(d.c_str(), &t) / dw;
        if (s_lk < 1.0f) {              /* to-do 320: a narrow column, four lines at most */
            if (lines > 2.0f)
                t.size *= fmaxf(0.62f, fminf(0.9f, 3.6f / lines));
        } else if (lines > 1.8f) {
            t.size *= lines > 2.6f ? 0.78f : 0.88f;
        }
        if (l->desc_centre)
            t.align = GP_ALIGN_CENTRE;  /* to-do 354: each line about the middle */
        gp_text_wrapped(l->desc_centre ? 0.0f : -0.5f * dw, g.desc_y,
                        l->desc_centre ? balanced_width(d, &t, dw) : dw, d.c_str(), &t, 1.0f);
    }

    /* the rows */
    std::vector<RowHit> hits((size_t)n);
    const float top = g.top, bottom = top - g.visible * GL_ROW_PITCH;
    for (int i = 0; i < n && i < GP_LIST_MAX; i++)
        l->lit[i] = approach(l->lit[i], i == l->cursor ? 1.0f : 0.0f, dt / STY_EASE);
    for (int i = 0; i < n; i++) {
        const float yc = top - ((float)i - l->scroll + 0.5f) * GL_ROW_PITCH;
        hits[(size_t)i].mn = hits[(size_t)i].mx = ImVec2(-1, -1);
        if (yc > top + GL_ROW_PITCH * 0.5f || yc < bottom - GL_ROW_PITCH * 0.5f)
            continue;
        /* edge fades: rows sliding out at the top or the bottom */
        float a = A;
        const float et = (top - yc) / (GL_ROW_PITCH * 0.5f), eb = (yc - bottom) / (GL_ROW_PITCH * 0.5f);
        a *= et < 1.0f ? (et < 0.0f ? 0.0f : et) : 1.0f;
        a *= eb < 1.0f ? (eb < 0.0f ? 0.0f : eb) : 1.0f;
        if (a <= 0.01f)
            continue;
        draw_row(l, i, yc, a, &hits[(size_t)i]);
    }
    /* more above / below: chevrons, clickable */
    const bool more_up = l->scroll > 0.05f, more_down = l->scroll < (float)maxfirst - 0.05f;
    const ImVec2 cu = to_px(0.0f, top + 14.0f), cd = to_px(0.0f, bottom - 14.0f);
    if (more_up)
        chevron(0.0f, top + 14.0f, -2, 22.0f, STY_RGB[0], STY_RGB[1], STY_RGB[2], A * 0.8f);
    if (more_down)
        chevron(0.0f, bottom - 14.0f, 2, 22.0f, STY_RGB[0], STY_RGB[1], STY_RGB[2], A * 0.8f);

    /* the mouse: hover moves the cursor, clicks change, drags the bar */
    if (mvalid && ev.kind == GP_EV_NONE && n) {
        if (clicked && more_up && fabsf(m.x - cu.x) < 40.0f && fabsf(m.y - cu.y) < 22.0f) {
            l->scroll_to = l->scroll_to - 3.0f < 0.0f ? 0.0f : l->scroll_to - 3.0f;
            cursor_into_view(l, g.visible, n);
        } else if (clicked && more_down && fabsf(m.x - cd.x) < 40.0f && fabsf(m.y - cd.y) < 22.0f) {
            l->scroll_to = l->scroll_to + 3.0f > maxfirst ? (float)maxfirst : l->scroll_to + 3.0f;
            cursor_into_view(l, g.visible, n);
        } else {
            for (int i = 0; i < n; i++) {
                const RowHit &h = hits[(size_t)i];
                const GpRow &r = s_lrows[(size_t)i].r;
                if (!row_stop(r) || h.mn.x < 0.0f || m.x < h.mn.x || m.x > h.mx.x || m.y < h.mn.y
                    || m.y > h.mx.y)
                    continue;
                if (moved && l->cursor != i) {
                    l->cursor = i;
                    gp_sound(GP_CUE_VERT);
                }
                if (!clicked)
                    break;
                l->cursor = i;
                if (r.greyed && r.kind != GP_ROW_ACTION) {
                    gp_sound(GP_CUE_CANT);
                    break;
                }
                if (r.kind == GP_ROW_SLIDER && h.bar_x1 > h.bar_x0 && m.x >= h.bar_x0 - 16.0f) {
                    l->drag = i + 1;
                } else if (r.kind == GP_ROW_TOGGLE && m.x <= h.off_x1 && m.x > to_px(0, 0).x) {
                    ev = event_of(GP_EV_LEFT, i);
                    gp_sound(GP_CUE_HORIZ);
                } else if (r.kind == GP_ROW_TOGGLE && m.x >= h.on_x0) {
                    ev = event_of(GP_EV_RIGHT, i);
                    gp_sound(GP_CUE_HORIZ);
                } else if (r.kind == GP_ROW_CHOICE && h.value_cx > 0.0f) {
                    ev = event_of(m.x < h.value_cx - 30.0f ? GP_EV_LEFT : GP_EV_RIGHT, i);
                    gp_sound(GP_CUE_HORIZ);
                } else if (r.kind != GP_ROW_SLIDER) {
                    ev = event_of(GP_EV_CHOOSE, i);
                    gp_sound(r.kind == GP_ROW_ACTION ? GP_CUE_SELECT : GP_CUE_HORIZ);
                }
                break;
            }
        }
        /* a held bar: its place follows the mouse */
        if (l->drag > 0 && l->drag <= n && ev.kind == GP_EV_NONE) {
            const RowHit &h = hits[(size_t)(l->drag - 1)];
            if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) || h.bar_x1 <= h.bar_x0) {
                l->drag = 0;
            } else {
                float f = (m.x - h.bar_x0) / (h.bar_x1 - h.bar_x0);
                f = f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f;
                if (fabsf(f - s_lrows[(size_t)(l->drag - 1)].r.frac) > 0.002f) {
                    ev = event_of(GP_EV_SET, l->drag - 1);
                    ev.frac = f;
                }
            }
        }
    }
    if (l->drag && !ImGui::IsMouseDown(ImGuiMouseButton_Left))
        l->drag = 0;

    /* the prompts for the row with the cursor */
    {
        int b[4], k = 0;
        const char *w[4];
        const GpRow *cr = n && l->cursor >= 0 ? &s_lrows[(size_t)l->cursor].r : NULL;
        if (cr && (cr->kind == GP_ROW_ACTION || (cr->kind == GP_ROW_TEXT && !cr->inert))
            && !cr->greyed) {
            b[k] = GP_BTN_A;
            w[k++] = gp_tr("Select");
        }
        if (cr && row_changes(*cr) && !cr->greyed) {
            b[k] = GP_BTN_LEFTRIGHT;
            w[k++] = gp_tr("Change");
        }
        if (ntabs > 1) {
            b[k] = GP_BTN_TABS;
            w[k++] = gp_tr("Tabs");
        }
        b[k] = GP_BTN_B;
        w[k++] = gp_tr("Back");
        gp_prompts(b, w, k);
        if (clicked && ev.kind == GP_EV_NONE)
            for (const PromptBox &pb : s_prompt_boxes)
                if (m.x >= pb.mn.x && m.x <= pb.mx.x && m.y >= pb.mn.y && m.y <= pb.mx.y
                    && pb.btn == GP_BTN_B) {
                    ev = event_of(GP_EV_BACK, l->cursor);
                    gp_sound(GP_CUE_BACK);
                }
    }
    return ev;
}

/* ── The options list (F2's rows, options.h) ──────────────────────────── */

struct OptCopy {
    int kind;
    std::string label, key, tip, tab, section, needs, parent, parent_value, off_tip, fmt;
    std::vector<std::string> needs_on, values, names, group_keys, group_on, group_off;
    int greyed, next_start;
    unsigned off;
    float lo, hi;
    std::string auto_fmt;               /* to-do 321: 0 = automatic (HDR), shown as F2 shows it */
    float auto_v;
    bool mute = false;                  /* a volume's Mute (F2's box beside its name): label = the volume's */
};

struct OptImpl {
    std::vector<OptCopy> rows;
    std::vector<int> shown;             /* this frame's rows: indices into rows */
    std::vector<std::string> titles;    /* the tabs' titles, translated */
    std::string drag_key, drag_value;   /* a bar dragged: its value not yet saved */
    double drag_saved_at;
};

static std::string str(const char *s)
{
    return s ? s : "";
}

/* A key's value now ("" when it has none). */
static const char *sget(const std::string &key)
{
    const char *v = settings_get(key.c_str());
    return v ? v : "";
}

static void opt_collect(OptImpl *im)
{
    const OptRow *rows = NULL;
    const int n = options_rows(&rows);
    im->rows.clear();
    for (int i = 0; i < n; i++) {
        const OptRow &r = rows[i];
        OptCopy c;
        c.kind = r.kind;
        c.label = str(r.label);
        c.key = str(r.key);
        c.tip = str(r.tip);
        c.tab = str(r.tab);
        c.section = str(r.section);
        c.needs = str(r.needs);
        c.parent = str(r.parent);
        c.parent_value = str(r.parent_value);
        c.off_tip = str(r.off_tip);
        c.fmt = str(r.fmt);
        c.auto_fmt = str(r.auto_fmt);
        c.auto_v = r.auto_v;
        for (int k = 0; k < r.needs_on_n && r.needs_on; k++)
            c.needs_on.push_back(str(r.needs_on[k]));
        for (int k = 0; k < r.count && r.values; k++) {
            c.values.push_back(str(r.values[k]));
            c.names.push_back(r.names ? str(r.names[k]) : str(r.values[k]));
        }
        for (int k = 0; k < r.group_n && r.group_keys; k++) {
            c.group_keys.push_back(str(r.group_keys[k]));
            c.group_on.push_back(r.group_on ? str(r.group_on[k]) : "1");
            c.group_off.push_back(r.group_off ? str(r.group_off[k]) : "0");
        }
        c.greyed = r.greyed;
        c.next_start = r.next_start;
        c.off = r.off;
        c.lo = r.lo;
        c.hi = r.hi;
        im->rows.push_back(std::move(c));
        if (r.kind == OPT_SLIDER && r.mute && *r.mute) {    /* the user 2026-12-25: the mutes here too */
            OptCopy m = im->rows.back();
            m.kind = OPT_CHECK;
            m.key = r.mute;
            m.tip.clear();
            m.mute = true;
            im->rows.push_back(std::move(m));
        }
    }
}

static const OptCopy *opt_by_key(const OptImpl *im, const std::string &key)
{
    for (const OptCopy &c : im->rows)
        if (!c.key.empty() && c.key == key)
            return &c;
    return NULL;
}

static bool val_is(const char *v, const char *want)
{
    return v && want && !_stricmp(v, want);
}

static bool in_list(const char *v, const std::string &list)
{
    size_t a = 0;
    while (a <= list.size()) {
        size_t b = list.find('|', a);
        if (b == std::string::npos)
            b = list.size();
        if (val_is(v, list.substr(a, b - a).c_str()))
            return true;
        a = b + 1;
    }
    return false;
}

/* A row whose parent is off (OptRow.parent / parent_value) isn't shown. */
static bool opt_parent_on(const OptCopy &c)
{
    if (c.parent.empty())
        return true;
    const char *v = sget(c.parent);
    if (c.parent_value.empty())
        return strcmp(v, "0") && *v;
    return in_list(v, c.parent_value);
}

/* A value's English name up to its explanation ("4x (sharper)" -> "4x"). */
static std::string short_name(const std::string &en)
{
    const std::string t = gp_tr(en.c_str());
    size_t p = t.find(" (");
    if (p == std::string::npos)         /* to-do 320: Japanese "オリジナル(Xboxと同じ)" */
        p = t.find('(');
    if (p == std::string::npos || p == 0)
        p = t.find("\xEF\xBC\x88");     /* a full-width ( */
    return p == std::string::npos || p == 0 ? t : t.substr(0, p);
}

/* Why a greyed row can't be changed now (its F2 "needs"). */
static std::string opt_reason(const OptImpl *im, const OptCopy &c)
{
    char buf[512];
    if (c.needs == "windows_hdr")
        return gp_tr(N_("Needs HDR turned on in Windows"));
    if (c.needs == "decensor")
        return gp_tr(N_("Needs the decensor patch in a \"decensor\" folder next to the game "
                        "(or paths.decensor_dir in settings.ini)"));
    if (c.needs == "milk_glass")
        return gp_tr(N_("Needs the milk glass, made from your game files at the start"));
    const OptCopy *n = c.needs.empty() ? NULL : opt_by_key(im, c.needs);
    if (!n)
        return "";
    const std::string label = gp_tr(n->label.c_str());
    if (!c.needs_on.empty() && n->kind == OPT_CHOICE) {
        std::string names;
        for (const std::string &v : c.needs_on)
            for (size_t k = 0; k < n->values.size(); k++)
                if (val_is(v.c_str(), n->values[k].c_str()))
                    names += (names.empty() ? "" : " / ") + short_name(n->names[k]);
        snprintf(buf, sizeof buf, gp_tr(N_("Needs %s: %s")), label.c_str(), names.c_str());
    } else {
        snprintf(buf, sizeof buf, gp_tr(N_("Needs %s on")), label.c_str());
    }
    return buf;
}

/* The rows of tab t: an F2 tab (all of it, or one heading's rows), or keys. */
static void opt_pick(OptImpl *im, const GpOptTab &t)
{
    const std::string skip = str(t.skip);
    im->shown.clear();
    if (t.keys && *t.keys) {
        std::string keys = t.keys;
        size_t a = 0;
        while (a <= keys.size()) {
            size_t b = keys.find('|', a);
            if (b == std::string::npos)
                b = keys.size();
            const std::string k = keys.substr(a, b - a);
            /* "#Heading": that F2 heading (of t.f2_tab when given: "Main menu" is in two
             * tabs) as a heading row (to-do 321: Advanced's tabs of several headings). */
            const bool head = k.size() > 1 && k[0] == '#';
            if (!head && !skip.empty() && in_list(k.c_str(), skip)) {
                a = b + 1;
                continue;
            }
            for (size_t i = 0; i < im->rows.size(); i++) {
                const OptCopy &c = im->rows[i];
                if (head ? c.kind == OPT_SECTION && c.label == k.substr(1)
                               && (!t.f2_tab || c.tab == t.f2_tab)
                         : k == GP_OPT_PRESET_KEY ? c.kind == OPT_PRESETS
                         : !k.empty() && c.key == k) {
                    im->shown.push_back((int)i);
                    break;
                }
            }
            a = b + 1;
        }
        return;
    }
    const std::string tab = str(t.f2_tab), sec = str(t.section);
    for (size_t i = 0; i < im->rows.size(); i++) {
        const OptCopy &c = im->rows[i];
        if (c.kind == OPT_TAB || c.tab != tab)
            continue;
        if (!skip.empty() && !c.key.empty() && in_list(c.key.c_str(), skip))
            continue;                   /* shown on another page (to-do 370) */
        if (!sec.empty()) {
            /* one heading: its rows, and a group row of that name (its switch) first */
            if (c.kind == OPT_SECTION)
                continue;
            if (c.section != sec && !(c.kind == OPT_GROUP && c.label == sec))
                continue;
        }
        im->shown.push_back((int)i);
    }
}

static float slider_value(const OptCopy &c)
{
    const char *v = sget(c.key);
    return *v ? (float)atof(v) : c.lo;
}

/* To-do 321: a slider whose 0 means automatic (HDR's Paper White / Peak) sits at
 * the automatic value, as F2's does ("200 nits (Windows)"); a step moves from it. */
static bool slider_auto(const OptCopy &c)
{
    return !c.auto_fmt.empty() && slider_value(c) == 0.0f;
}

static float slider_shown(const OptCopy &c)
{
    if (!slider_auto(c))
        return slider_value(c);
    return c.auto_v < c.lo ? c.lo : c.auto_v > c.hi ? c.hi : c.auto_v;
}

static int fmt_decimals(const std::string &fmt)
{
    const size_t p = fmt.find('.');
    return p == std::string::npos ? 0 : atoi(fmt.c_str() + p + 1);
}

/* The choice's values that can be picked (not hidden, not off now). */
static std::vector<int> choice_pickable(const OptCopy &c, const GpOptSpec *spec)
{
    std::vector<int> v;
    for (size_t k = 0; k < c.values.size(); k++) {
        if (k < 32 && (c.off >> k & 1u))
            continue;
        if (spec->hide_value && spec->hide_value(c.key.c_str(), c.values[k].c_str(), spec->user))
            continue;
        v.push_back((int)k);
    }
    return v;
}

static int choice_index(const OptCopy &c)
{
    const char *v = sget(c.key);
    for (size_t k = 0; k < c.values.size(); k++)
        if (val_is(v, c.values[k].c_str()))
            return (int)k;
    return -1;
}

static bool group_on(const OptCopy &c)
{
    for (size_t k = 0; k < c.group_keys.size(); k++)
        if (!val_is(sget(c.group_keys[k]), c.group_on[k].c_str()))
            return false;
    return !c.group_keys.empty();
}

static void opt_set(GpOptions *o, const GpOptSpec *spec, const std::string &key,
                    const std::string &value)
{
    if (!options_set(key.c_str(), value.c_str()))
        fprintf(stderr, "[GPAGE] options: %s = %s not saved\n", key.c_str(), value.c_str());
    if (spec->changed)
        spec->changed(key.c_str(), value.c_str(), spec->user);
    o->dirty = 1;
}

#define GP_OPT_DONE_ID 0x7FFF0000      /* to-do 320: the spec's done row (no option's index) */

extern "C" void gp_options_open(GpOptions *o)
{
    memset(o, 0, sizeof *o);
    gp_list_open(&o->list);
    o->dirty = 1;
}

extern "C" void gp_options_close(GpOptions *o)
{
    delete (OptImpl *)o->impl;
    o->impl = NULL;
}

extern "C" int gp_options(GpOptions *o, const GpOptSpec *spec)
{
    if (!o->impl)
        o->impl = new OptImpl();
    OptImpl *im = (OptImpl *)o->impl;
    if (o->dirty || im->rows.empty()) {
        opt_collect(im);
        o->dirty = 0;
    }
    const int ntabs = spec->ntabs > 0 ? spec->ntabs : 0;
    im->titles.clear();
    std::vector<const char *> tabp;
    for (int i = 0; i < ntabs; i++)
        im->titles.push_back(gp_tr(spec->tabs[i].title ? spec->tabs[i].title : ""));
    for (const std::string &s : im->titles)
        tabp.push_back(s.c_str());
    if (o->list.tab >= ntabs)
        o->list.tab = 0;
    if (ntabs)
        opt_pick(im, spec->tabs[o->list.tab]);

    /* this frame's rows */
    std::vector<int> ids;               /* GpRow id = index into im->rows */
    std::vector<std::string> texts;     /* kept alive until gp_list_end */
    texts.reserve(im->shown.size() * 3);
    gp_list_begin(&o->list, spec->title ? gp_tr(spec->title) : NULL, tabp.data(), ntabs);
    for (int idx : im->shown) {
        const OptCopy &c = im->rows[(size_t)idx];
        if (!opt_parent_on(c))
            continue;
        GpRow r = {};
        r.id = idx;
        r.label = gp_tr(c.label.c_str());
        r.indent = !c.parent.empty() || c.mute;
        if (c.mute) {
            char mb[256];
            snprintf(mb, sizeof mb, gp_tr(N_("Mute %s")), short_name(c.label).c_str());
            texts.push_back(mb);
            r.label = texts.back().c_str();
        }
        r.greyed = c.greyed;
        std::string desc = c.tip.empty() ? "" : gp_tr(c.tip.c_str());
        if (c.greyed) {
            const std::string why = opt_reason(im, c);
            if (!why.empty())
                desc = desc.empty() ? why : why + "\n" + desc;
        }
        char buf[128];
        switch (c.kind) {
        case OPT_SECTION:
            r.kind = GP_ROW_HEADING;
            break;
        case OPT_NOTE:
        case OPT_LINE:
            r.kind = GP_ROW_NOTE;
            break;
        case OPT_CHECK:
            r.kind = GP_ROW_TOGGLE;
            r.on = !val_is(sget(c.key), "0") && *sget(c.key);
            break;
        case OPT_GROUP:
            r.kind = GP_ROW_TOGGLE;
            r.on = group_on(c);
            r.greyed = 0;               /* F2 greys its rows, not the switch */
            break;
        case OPT_CHOICE: {
            r.kind = GP_ROW_CHOICE;
            const int k = choice_index(c);
            /* to-do 320: a narrow column shows a value's name without its explanation
             * ("Original (as on the Xbox)" -> "Original"; the row's description has it) */
            texts.push_back(k < 0 ? str(sget(c.key))
                            : s_lk < 0.9f ? short_name(c.names[(size_t)k])
                            : std::string(gp_tr(c.names[(size_t)k].c_str())));
            r.value = texts.back().c_str();
            if (k >= 0 && k < 32 && (c.off >> k & 1u) && !c.off_tip.empty())
                desc = gp_tr(c.off_tip.c_str()) + std::string("\n") + desc;
            break;
        }
        case OPT_SLIDER: {
            r.kind = GP_ROW_SLIDER;
            const bool dragged = !im->drag_key.empty() && im->drag_key == c.key;
            const bool is_auto = !dragged && slider_auto(c);
            const float v = dragged ? (float)atof(im->drag_value.c_str()) : slider_shown(c);
            const std::string &f = is_auto ? c.auto_fmt : c.fmt;
            r.frac = c.hi > c.lo ? (v - c.lo) / (c.hi - c.lo) : 0.0f;
            snprintf(buf, sizeof buf, f.empty() ? "%.0f" : gp_tr(f.c_str()), v);
            texts.push_back(buf);
            r.value = texts.back().c_str();
            break;
        }
        case OPT_COLOUR:                /* to-do 545 */
            r.kind = GP_ROW_TEXT;
            r.swatch = 1;
            hud_colour_now(r.rgb);
            break;
        case OPT_PRESETS: {
            r.kind = GP_ROW_CHOICE;
            const int p = settings_preset_current();
            texts.push_back(gp_tr(settings_preset_name(p)));     /* -1: "Custom" */
            r.value = texts.back().c_str();
            break;
        }
        default:
            continue;
        }
        texts.push_back(desc);
        r.desc = texts.back().c_str();
        gp_list_row(&o->list, &r);
    }
    /* to-do 320: the setup's "Continue" row, a blank line above it */
    if (spec->done && *spec->done) {
        GpRow gap = {};
        gap.kind = GP_ROW_NOTE;
        gap.label = "";
        gap.id = -1;
        gp_list_row(&o->list, &gap);
        GpRow r = {};
        r.kind = GP_ROW_ACTION;
        r.label = gp_tr(spec->done);
        r.id = GP_OPT_DONE_ID;
        gp_list_row(&o->list, &r);
    }
    const GpEvent ev = gp_list_end(&o->list);
    if (ev.kind == GP_EV_TAB)
        o->dirty = 1;

    /* a bar let go: its last place saved */
    if (!im->drag_key.empty() && !o->list.drag) {
        opt_set(o, spec, im->drag_key, im->drag_value);
        im->drag_key.clear();
    }
    if (ev.kind == GP_EV_BACK)
        return GP_EV_BACK;
    if (ev.kind == GP_EV_CHOOSE && ev.id == GP_OPT_DONE_ID)
        return GP_EV_CHOOSE;
    if (ev.kind < GP_EV_LEFT || ev.kind > GP_EV_SET || ev.id < 0 || ev.id >= (int)im->rows.size())
        return GP_EV_NONE;

    const OptCopy &c = im->rows[(size_t)ev.id];
    const int dir = ev.kind == GP_EV_LEFT ? -1 : 1;
    char buf[64];
    switch (c.kind) {
    case OPT_CHECK: {
        const bool on = !val_is(sget(c.key), "0") && *sget(c.key);
        const bool to = ev.kind == GP_EV_CHOOSE ? !on : ev.kind == GP_EV_RIGHT;
        if (to != on)
            opt_set(o, spec, c.key, to ? "1" : "0");
        break;
    }
    case OPT_GROUP: {
        const bool to = ev.kind == GP_EV_CHOOSE ? !group_on(c) : ev.kind == GP_EV_RIGHT;
        for (size_t k = 0; k < c.group_keys.size(); k++)
            opt_set(o, spec, c.group_keys[k], to ? c.group_on[k] : c.group_off[k]);
        break;
    }
    case OPT_CHOICE: {
        const std::vector<int> pick = choice_pickable(c, spec);
        if (pick.empty())
            break;
        const int cur = choice_index(c);
        size_t at = 0;
        while (at < pick.size() && pick[at] != cur)
            at++;
        size_t to = at >= pick.size() ? 0
                  : (at + pick.size() + (size_t)(dir > 0 ? 1 : pick.size() - 1)) % pick.size();
        /* to-do 320: the value now can't be picked (hidden: the setup's Cutscene blur
         * at Original): the next pickable one in the pressed direction from it */
        if (at >= pick.size() && cur >= 0) {
            to = dir > 0 ? 0 : pick.size() - 1;
            for (size_t k = 0; k < pick.size(); k++) {
                const size_t j = dir > 0 ? k : pick.size() - 1 - k;
                if (dir > 0 ? pick[j] > cur : pick[j] < cur) {
                    to = j;
                    break;
                }
            }
        }
        opt_set(o, spec, c.key, c.values[(size_t)pick[to]]);
        break;
    }
    case OPT_SLIDER: {
        const int dec = fmt_decimals(c.fmt);
        const float unit = powf(10.0f, (float)-dec);
        float step = (c.hi - c.lo) / 20.0f;
        step = step < unit ? unit : roundf(step / unit) * unit;
        float v = ev.kind == GP_EV_SET ? c.lo + ev.frac * (c.hi - c.lo)
                                       : slider_shown(c) + dir * step;
        v = v < c.lo ? c.lo : v > c.hi ? c.hi : v;
        snprintf(buf, sizeof buf, "%.*f", dec, v);
        if (ev.kind == GP_EV_SET) {     /* dragged: saved every 0.15 s and when let go */
            im->drag_key = c.key;
            im->drag_value = buf;
            if (ImGui::GetTime() - im->drag_saved_at > 0.15) {
                im->drag_saved_at = ImGui::GetTime();
                opt_set(o, spec, c.key, buf);
            }
        } else {
            opt_set(o, spec, c.key, buf);
        }
        break;
    }
    case OPT_COLOUR:
        if (ev.kind == GP_EV_CHOOSE && spec->open)
            spec->open(c.key.c_str(), spec->user);
        break;
    case OPT_PRESETS: {
        const int n = SETTINGS_PRESETS;
        const int cur = settings_preset_current();
        const int p = cur < 0 ? (dir > 0 ? 0 : n - 1) : (cur + n + dir) % n;
        for (int k = 0; k < settings_preset_key_count(); k++)
            opt_set(o, spec, settings_preset_key(k), str(settings_preset_value(p, k)));
        fprintf(stderr, "[GPAGE] options: preset %s\n", settings_preset_name(p));
        break;
    }
    default:
        break;
    }
    return GP_EV_NONE;
}

/* ── The on-screen keyboard (to-do 342: the boss rush's name) ──────────────
 * Keys 0-39 a grid of 10 across (A-J, K-T, U-Z - _ . !, 0-9), 40-43 a row of words
 * (Shift, Space, Delete, Done) under it.
 * To-do 355 (the Enter Cheat keyboard, the user 2026-12-05: "Test both Qwerty and
 * alphabetical keyboard with our gold letters, white when highighted, with typed cheat
 * above"): the letters-only layouts (GpKeyboard.layout), keys 0-25 the letters row by row,
 * 26 Delete and 27 Done under them; the letters typed as capitals, nothing else typed. */
#define GK_COLS      10
#define GK_DX        86.0f              /* the grid's pitch across (page units) */
#define GK_DY        66.0f              /* and down */
#define GK_TOP       112.0f             /* the first row's middle */
#define GK_TEXT_Y    232.0f             /* the text being typed */
#define GK_KEY_SIZE  34.0f
#define GK_WORD_SIZE 27.0f
#define GK_WORD_DX   250.0f             /* the words' row pitch */
#define GK_L_TOP     78.0f              /* the letter layouts' first row (room above for the note) */
#define GK_NOTE_Y    146.0f             /* their note ("Wrong code"), between the line and the letters */
#define GK_HALF_NEED 440.0f             /* half the width the full keyboard spans (the grid's and the words' ends) */
enum { GK_SHIFT = 40, GK_SPACE, GK_DELETE, GK_DONE };
static float s_gk_fit;                  /* gp_keyboard_fit's for this frame's keyboard (0 none) */
static const char GK_CHARS[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ-_.!0123456789";
static const char *const GK_ABC[3] = { "ABCDEFGHI", "JKLMNOPQR", "STUVWXYZ" };
enum { GK_K_CHAR, GK_K_SHIFT, GK_K_SPACE, GK_K_DELETE, GK_K_DONE };
/* Where each key was drawn last frame (pixels: x0 y0 x1 y1), for the mouse. */
static struct {
    float px[GP_KEYS_N][4];
    int n, layout;
} s_gk_boxes = { {{0}}, -1, -1 };

static bool gk_letters(const GpKeyboard *k)
{
    return k->layout == GP_KEYS_ABC;
}

static int gk_n(const GpKeyboard *k)
{
    return gk_letters(k) ? 28 : GP_KEYS_N;
}

static int gk_kind(const GpKeyboard *k, int i)
{
    if (gk_letters(k))
        return i < 26 ? GK_K_CHAR : i == 26 ? GK_K_DELETE : GK_K_DONE;
    return i < GK_SHIFT ? GK_K_CHAR : i == GK_SHIFT ? GK_K_SHIFT : i == GK_SPACE ? GK_K_SPACE
         : i == GK_DELETE ? GK_K_DELETE : GK_K_DONE;
}

/* A letter layout's key: its row (3 = the words) and place in the row. */
static void gk_rc(const GpKeyboard *k, int i, int *row, int *col)
{
    const char *const *rows = GK_ABC;
    for (int r = 0; r < 3; r++) {
        const int n = (int)strlen(rows[r]);
        if (i < n) {
            *row = r;
            *col = i;
            return;
        }
        i -= n;
    }
    *row = 3;
    *col = i;
}

static void gk_place(const GpKeyboard *k, int i, float *x, float *y)
{
    if (gk_letters(k)) {
        int row, col;
        gk_rc(k, i, &row, &col);
        if (row < 3) {
            const float n = (float)strlen(GK_ABC[row]);
            const float at = (float)col - 0.5f * (n - 1.0f);   /* each row centred */
            *x = at * GK_DX * s_lk;
            *y = GK_L_TOP - (float)row * GK_DY;
        } else {
            *x = ((float)col - 0.5f) * GK_WORD_DX * s_lk;
            *y = GK_L_TOP - 3.0f * GK_DY - 14.0f;
        }
        return;
    }
    if (i < GK_SHIFT) {
        *x = ((float)(i % GK_COLS) - 4.5f) * GK_DX * s_lk;
        *y = GK_TOP - (float)(i / GK_COLS) * GK_DY;
    } else {
        *x = ((float)(i - GK_SHIFT) - 1.5f) * GK_WORD_DX * s_lk;
        *y = GK_TOP - 4.0f * GK_DY - 14.0f;
    }
}

static char gk_char(const GpKeyboard *k, int i)
{
    if (gk_letters(k)) {
        int row, col;
        gk_rc(k, i, &row, &col);
        return row < 3 ? GK_ABC[row][col] : 0;
    }
    const char c = GK_CHARS[i];
    return !k->caps && c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
}

/* The cursor's next key from `from` going dx across or dy down (the grid wraps
 * across; down from the digits lands on the nearest word, up from a word on the
 * digit row above it). The letter layouts: across wraps in the row, up / down go to
 * the nearest key of the next row (the words under the letters, round to the top). */
static int gk_step(const GpKeyboard *k, int from, int dx, int dy)
{
    if (gk_letters(k)) {
        int row, col;
        gk_rc(k, from, &row, &col);
        if (dx) {
            const int start = from - col;
            const int n = row < 3 ? (int)strlen(GK_ABC[row]) : 2;
            return start + (col + dx + n) % n;
        }
        const int to_row = (row + dy + 4) % 4;
        float fx, fy, best = FLT_MAX;
        int pick = from;
        gk_place(k, from, &fx, &fy);
        for (int i = 0; i < 28; i++) {
            int r, c;
            float x, y;
            gk_rc(k, i, &r, &c);
            if (r != to_row)
                continue;
            gk_place(k, i, &x, &y);
            if (fabsf(x - fx) < best) {
                best = fabsf(x - fx);
                pick = i;
            }
        }
        return pick;
    }
    if (from < GK_SHIFT) {
        int row = from / GK_COLS, col = from % GK_COLS;
        if (dx)
            return row * GK_COLS + (col + dx + GK_COLS) % GK_COLS;
        row += dy;
        if (row < 0)
            return GK_SHIFT + col * 4 / GK_COLS;
        if (row > 3)
            return GK_SHIFT + col * 4 / GK_COLS;
        return row * GK_COLS + col;
    }
    const int w = from - GK_SHIFT;
    if (dx)
        return GK_SHIFT + (w + dx + 4) % 4;
    return (dy < 0 ? 3 : 0) * GK_COLS + w * GK_COLS / 4 + 1;
}

extern "C" void gp_keyboard_open(GpKeyboard *k, const char *text, int max)
{
    memset(k, 0, sizeof *k);
    k->max = max < 1 ? 1 : max > GP_KEYS_MAX ? GP_KEYS_MAX : max;
    if (text) {
        int n = 0;
        for (const char *p = text; *p && n < k->max; p++)
            if (*p >= 0x20 && *p < 0x7F)
                k->text[n++] = *p;
        k->text[n] = 0;
    }
    memcpy(k->was, k->text, sizeof k->was);
    k->caps = k->text[0] == 0;          /* a name starts with a capital */
    k->opened_at = -1.0;
    k->last_mx = k->last_my = -FLT_MAX;
    k->pad_last = -1;
}

/* Adds c (printable ASCII; the letter layouts: letters only, as capitals); 0 when the
 * text is full or c isn't taken. */
static int gk_add(GpKeyboard *k, char c)
{
    const size_t n = strlen(k->text);
    if (gk_letters(k)) {
        if (c >= 'a' && c <= 'z')
            c = (char)(c - 'a' + 'A');
        if (c < 'A' || c > 'Z')
            return 0;
    }
    if ((int)n >= k->max || c < 0x20 || c >= 0x7F || (c == ' ' && n == 0))
        return 0;
    k->text[n] = c;
    k->text[n + 1] = 0;
    if (k->caps && c >= 'A' && c <= 'Z' && n == 0)
        k->caps = 0;                    /* one capital, then small letters */
    return 1;
}

static int gk_done(GpKeyboard *k)
{
    size_t n = strlen(k->text);
    while (n && k->text[n - 1] == ' ')
        k->text[--n] = 0;
    gp_sound(GP_CUE_SELECT);
    return GP_KEYS_DONE;
}

extern "C" void gp_keyboard_fit(float half_width)
{
    s_gk_fit = half_width > 0.0f ? half_width : 0.0f;
}

extern "C" int gp_keyboard(GpKeyboard *k, const char *title)
{
    s_lflat = false;
    ImGuiIO &io = ImGui::GetIO();
    const double now = ImGui::GetTime();
    if (k->opened_at < 0.0)
        k->opened_at = now;
    const float dt = io.DeltaTime > 0.0f && io.DeltaTime < 0.5f ? io.DeltaTime : 1.0f / 60.0f;
    const float A = fminf(1.0f, (float)(now - k->opened_at) / GP_FADE_SEC) * s_f.alpha;
    const bool armed = now - k->opened_at >= GP_ARM_SEC;
    const bool letters = gk_letters(k);
    const int nkeys = gk_n(k);
    int res = GP_KEYS_NONE;

    InterlockedExchange(&s_typing_at, (LONG)GetTickCount());   /* to-do 355: keys that type are typing */
    list_squeeze();
    if (s_gk_fit > 0.0f && s_gk_fit * (1.0f / GK_HALF_NEED) < s_lk)
        s_lk = s_gk_fit * (1.0f / GK_HALF_NEED);     /* the keys closer together: they fit the room given */
    s_gk_fit = 0.0f;
    /* the pad or the keys pressed last: the prompts follow */
    {
        GpList tmp;
        memset(&tmp, 0, sizeof tmp);
        tmp.pad_last = k->pad_last;
        input_kind(&tmp);
        k->pad_last = tmp.pad_last;
    }
    if (k->cursor < 0 || k->cursor >= nkeys)
        k->cursor = 0;

    /* input: the pad and the arrows move, letters type */
    if (armed) {
        int dx = 0, dy = 0;
        if (key_rep(ImGuiKey_GamepadDpadLeft) || key_rep(ImGuiKey_GamepadLStickLeft)
            || key_rep(ImGuiKey_LeftArrow))
            dx = -1;
        else if (key_rep(ImGuiKey_GamepadDpadRight) || key_rep(ImGuiKey_GamepadLStickRight)
                 || key_rep(ImGuiKey_RightArrow))
            dx = 1;
        else if (key_rep(ImGuiKey_GamepadDpadUp) || key_rep(ImGuiKey_GamepadLStickUp)
                 || key_rep(ImGuiKey_UpArrow))
            dy = -1;
        else if (key_rep(ImGuiKey_GamepadDpadDown) || key_rep(ImGuiKey_GamepadLStickDown)
                 || key_rep(ImGuiKey_DownArrow))
            dy = 1;
        if (dx || dy) {
            k->cursor = gk_step(k, k->cursor, dx, dy);
            gp_sound(dx ? GP_CUE_HORIZ : GP_CUE_VERT);
        }
        for (int i = 0; i < io.InputQueueCharacters.Size; i++) {
            const ImWchar c = io.InputQueueCharacters[i];
            if (c >= 0x20 && c < 0x7F) {
                const int ok = gk_add(k, (char)c);
                gp_sound(ok ? GP_CUE_HORIZ : GP_CUE_CANT);
                if (ok && letters)
                    k->note[0] = 0;     /* a new code: the last one's note goes */
            }
        }
        int press = -1;
        const ImVec2 m = io.MousePos;
        if (ImGui::IsMousePosValid(&m) && k->last_mx != -FLT_MAX && (m.x != k->last_mx || m.y != k->last_my)
            && s_gk_boxes.layout == k->layout && s_gk_boxes.n == nkeys) {
            /* the key under the pointer: where each key was drawn last frame (its letters'
             * box), a pitch wide and tall round it (2026-12-05: places worked out from the grid
             * sat half a key right of the letters: the page style moves a text's pen left and
             * up, the letters are italic and drawn at their nearness) */
            float best = FLT_MAX;
            int hit = -1;
            for (int i = 0; i < nkeys; i++) {
                const float *b = s_gk_boxes.px[i];
                const float cx = 0.5f * (b[0] + b[2]), cy = 0.5f * (b[1] + b[3]);
                const float hw = (gk_kind(k, i) == GK_K_CHAR ? 0.5f * GK_DX : 0.5f * GK_WORD_DX) * s_lk * s_f.kx;
                const float hh = 0.5f * GK_DY * s_f.ky;
                const float dx = fabsf(m.x - cx) / hw, dy = fabsf(m.y - cy) / hh;
                if (dx < 1.0f && dy < 1.0f && dx + dy < best) {
                    best = dx + dy;
                    hit = i;
                }
            }
            if (hit >= 0)
                k->cursor = hit;
        }
        k->last_mx = m.x;
        k->last_my = m.y;
        if (key(ImGuiKey_GamepadFaceDown) || ImGui::IsMouseClicked(ImGuiMouseButton_Left))
            press = k->cursor;
        if (key(ImGuiKey_Enter) || key(ImGuiKey_KeypadEnter) || key(ImGuiKey_GamepadFaceUp))
            res = gk_done(k);
        else if (key(ImGuiKey_Escape) || (key(ImGuiKey_GamepadFaceRight) && !k->text[0])
                 || ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
            memcpy(k->text, k->was, sizeof k->text);
            gp_sound(GP_CUE_BACK);
            res = GP_KEYS_BACK;
        } else if (key_rep(ImGuiKey_Backspace) || key(ImGuiKey_GamepadFaceRight))
            press = letters ? 26 : GK_DELETE;
        if (press >= 0 && res == GP_KEYS_NONE) {
            const int kind = gk_kind(k, press);
            if (kind == GK_K_CHAR) {
                const int ok = gk_add(k, gk_char(k, press));
                gp_sound(ok ? GP_CUE_SELECT : GP_CUE_CANT);
                if (ok && letters)
                    k->note[0] = 0;
            } else if (kind == GK_K_SHIFT) {
                k->caps = !k->caps;
                gp_sound(GP_CUE_SELECT);
            } else if (kind == GK_K_SPACE)
                gp_sound(gk_add(k, ' ') ? GP_CUE_SELECT : GP_CUE_CANT);
            else if (kind == GK_K_DELETE) {
                const size_t n = strlen(k->text);
                if (n) {
                    k->text[n - 1] = 0;
                    gp_sound(GP_CUE_BACK);
                } else
                    gp_sound(GP_CUE_CANT);
            } else
                res = gk_done(k);
        }
    }

    /* the title, the text with its caret, the keys */
    if (title && *title) {
        GpText t = page_text(GL_TITLE_SIZE, 3, 0.9f, A);
        t.font = GP_FONT_TITLE;
        t.r = GOLD[0];
        t.g = GOLD[1];
        t.b = GOLD[2];
        t.align = GP_ALIGN_CENTRE;
        fit_size(title, &t, s_f.col ? fminf(1100.0f, 1.9f * page_half_width()) : 1100.0f);
        gp_text(0.0f, GL_TITLE_Y, title, &t);
    }
    {
        GpText t = page_text(44.0f, 1, 0.5f, A);
        t.r = t.g = t.b = 1.0f;
        t.align = GP_ALIGN_CENTRE;
        const bool caret = fmodf(s_f.clock, 1.0f) < 0.6f && (int)strlen(k->text) < k->max;
        std::string s = k->mask ? std::string(strlen(k->text), '*') : std::string(k->text);
        if (s_f.col)                    /* a long code in a column: smaller letters */
            fit_size(s.empty() ? "M" : s.c_str(), &t, 1.7f * page_half_width());
        const float w = gp_text_width(s.empty() ? "M" : s.c_str(), &t);
        gp_text(0.0f, GK_TEXT_Y, s.c_str(), &t);
        if (caret) {
            GpText c = t;
            c.align = GP_ALIGN_LEFT;
            gp_text((s.empty() ? 0.0f : 0.5f * w) + 4.0f, GK_TEXT_Y, "_", &c);
        }
        const ImU32 line = rgba(GOLD[0], GOLD[1], GOLD[2], A * 0.4f);
        s_f.dl->AddLine(to_px(-360.0f * s_lk, GK_TEXT_Y - 58.0f), to_px(360.0f * s_lk, GK_TEXT_Y - 58.0f),
                        line, 2.0f);
    }
    if (letters && k->note[0]) {        /* the caller's line above the letters */
        GpText t = page_text(GL_DESC_SIZE * 1.25f, 0, 0.0f, A * 0.95f);
        t.font = GP_FONT_TEXT;
        t.halo = 0.0f;
        t.align = GP_ALIGN_CENTRE;
        if (k->note_bad) {
            t.r = 1.0f;
            t.g = 0.42f;
            t.b = 0.36f;
        } else {
            t.r = 0.86f;
            t.g = 0.84f;
            t.b = 0.72f;
        }
        fit_size(k->note, &t, 1.8f * page_half_width());
        gp_text(0.0f, GK_NOTE_Y, k->note, &t);
    }
    for (int i = 0; i < nkeys; i++) {
        k->lit[i] = approach(k->lit[i], i == k->cursor ? 1.0f : 0.0f, dt * 8.0f);
        float x, y;
        gk_place(k, i, &x, &y);
        const int kind = gk_kind(k, i);
        char one[2] = { (char)(kind == GK_K_CHAR ? gk_char(k, i) : 0), 0 };   /* (clang: no narrowing) */
        const char *word = kind == GK_K_CHAR ? one
                         : kind == GK_K_SHIFT ? (k->caps ? gp_tr(N_("abc")) : gp_tr(N_("Shift")))
                         : kind == GK_K_SPACE ? gp_tr(N_("Space"))
                         : kind == GK_K_DELETE ? gp_tr(N_("Delete")) : gp_tr(N_("Done"));
        GpText t = row_look(kind == GK_K_CHAR ? GK_KEY_SIZE : GK_WORD_SIZE, k->lit[i], A, false);
        if (letters)                    /* gold, white with the cursor */
            for (int c = 0; c < 3; c++)
                (&t.r)[c] = GOLD[c] + (1.0f - GOLD[c]) * k->lit[i];
        t.align = GP_ALIGN_CENTRE;
        if (kind != GK_K_CHAR)
            fit_size(word, &t, (GK_WORD_DX - 30.0f) * s_lk);
        /* gp_text's steps, keeping where it went (the mouse's hit boxes, next frame) */
        Run run;
        s_f.persp = persp_of(t.z);
        place(&run, &t, x, y + 14.0f + STY_MOVE[1] * k->lit[i] * 0.5f, word);
        draw_run(run, &t);
        ImVec2 mn, mx;
        run_box(run, &mn, &mx);
        s_f.persp = 1.0f;
        if (mn.x <= mx.x) {
            s_gk_boxes.px[i][0] = mn.x;
            s_gk_boxes.px[i][1] = mn.y;
            s_gk_boxes.px[i][2] = mx.x;
            s_gk_boxes.px[i][3] = mx.y;
        }
    }
    s_gk_boxes.n = nkeys;
    s_gk_boxes.layout = k->layout;

    /* the prompts: the pad's (A types, B deletes, Y done) or the keys' (Enter done, Esc back) */
    s_prompt_pad = prompt_set_pick() >= 0 ? prompt_set_pick() : k->pad_last;
    if (s_prompt_pad) {
        static const int b[] = { GP_BTN_A, GP_BTN_B, GP_BTN_Y };
        const char *const w[] = { gp_tr(N_("Type")), gp_tr(N_("Delete")), gp_tr(N_("Done")) };
        gp_prompts(b, w, 3);
    } else {
        /* Backspace deletes (to-do 292, U31b: it wasn't shown) */
        static const int b[] = { GP_BTN_X, GP_BTN_A, GP_BTN_B };
        static const char *const names[] = { "Backspace", NULL, NULL };
        const char *const w[] = { gp_tr(N_("Delete")), gp_tr(N_("Done")), gp_tr(N_("Back")) };
        gp_prompts_keys(names, 3);
        gp_prompts(b, w, 3);
    }
    return res;
}

/* ── To-do 356: a picture of the game's from the asset cache, plain fills ──── */

/* Each picture asked for, decoded once (its mip chain) for the device it was made on. */
struct CachePic {
    std::string rel;
    ID3D11ShaderResourceView *srv;
    ID3D11Device *dev;
};
static std::vector<CachePic> s_cpics;

/* A carved picture's pixels (RGBA); why = the reason there are none. */
static bool cache_pic_pixels(const char *rel, std::vector<uint8_t> *out, uint32_t *w, uint32_t *h)
{
    char path[MAX_PATH * 2], why[200] = "";
    CaffPkg *k = NULL;
    TexkitPkg tp;
    bool read = false;
    memset(&tp, 0, sizeof tp);
#ifdef _WIN32
    snprintf(path, sizeof path, "%s\\assets\\%s", settings_save_dir(), rel);
#else
    snprintf(path, sizeof path, "%s/assets/%s", settings_save_dir(), rel);
    for (char *p = path; *p; p++)
        if (*p == '\\')
            *p = '/';
#endif
    if (caff_open(path, NULL, &k) == CAFF_OK && texkit_read(k, rel, &tp, why, sizeof why) == CAFF_OK) {
        read = true;
        uint8_t *px = NULL;
        *w = *h = 0;
        if (tp.nimg > 0 && texkit_decode(&tp, 0, &px, w, h, why, sizeof why) == CAFF_OK && *w && *h)
            out->assign(px, px + (size_t)*w * *h * 4);
        free(px);
    }
    if (read)
        texkit_free(&tp);
    if (k)
        caff_close(k);
    fprintf(stderr, "[GPAGE] picture %s: %s\n", rel, !out->empty() ? "loaded" : why[0] ? why : "not carved");
    return !out->empty();
}

static ID3D11ShaderResourceView *cache_pic(const char *rel)
{
    for (size_t i = 0; i < s_cpics.size(); i++) {
        if (s_cpics[i].rel != rel)
            continue;
        if (s_cpics[i].dev == s_f.dev)
            return s_cpics[i].srv;
        if (s_cpics[i].srv)             /* another device (a reset): made again below */
            s_cpics[i].srv->Release();
        s_cpics.erase(s_cpics.begin() + (long)i);
        break;
    }
    CachePic c;
    std::vector<uint8_t> px;
    uint32_t w = 0, h = 0;
    c.rel = rel;
    c.dev = s_f.dev;
    c.srv = cache_pic_pixels(rel, &px, &w, &h) ? rgba_mips_texture(px.data(), w, h) : NULL;
    s_cpics.push_back(c);
    return c.srv;
}

extern "C" int gp_cache_picture(const char *rel, float x0, float y0, float x1, float y1, float u0,
                                float v0, float u1, float v1, float r, float g, float b, float a)
{
    if (!s_f.dl || !rel)
        return 0;
    ID3D11ShaderResourceView *srv = cache_pic(rel);
    if (!srv)
        return 0;
    s_f.dl->AddImage(ImTextureRef((ImTextureID)(intptr_t)srv), to_px(x0, y0), to_px(x1, y1),
                     ImVec2(u0, v0), ImVec2(u1, v1), rgba(r, g, b, a * s_f.alpha));
    return 1;
}

/* To-do 545: the same in the HUD's colour: the pixels kept, a texture made of them for the colour asked for. */
struct TintPic {
    std::string rel;
    std::vector<uint8_t> px;
    uint32_t w, h;
    float to[3];
    ID3D11ShaderResourceView *srv;
    ID3D11Device *dev;
};
static std::vector<TintPic> s_tpics;

extern "C" int gp_cache_picture_tint(const char *rel, float x0, float y0, float x1, float y1, float u0,
                                     float v0, float u1, float v1, const float to[3], float a)
{
    if (!s_f.dl || !rel)
        return 0;
    TintPic *t = NULL;
    for (TintPic &p : s_tpics)
        if (p.rel == rel)
            t = &p;
    if (!t) {
        TintPic n = {};
        n.rel = rel;
        cache_pic_pixels(rel, &n.px, &n.w, &n.h);
        s_tpics.push_back(std::move(n));
        t = &s_tpics.back();
    }
    if (t->px.empty())
        return 0;
    if (!t->srv || t->dev != s_f.dev || memcmp(t->to, to, sizeof t->to)) {
        std::vector<uint8_t> q = t->px;
        for (size_t i = 0; i + 3 < q.size(); i += 4) {
            float c[3], o[3];
            if (!q[i + 3])
                continue;
            for (int k = 0; k < 3; k++)
                c[k] = (float)q[i + (size_t)k] / 255.0f;
            hud_colour_map(c, to, o);
            for (int k = 0; k < 3; k++)
                q[i + (size_t)k] = (uint8_t)(o[k] * 255.0f + 0.5f);
        }
        if (t->srv)
            t->srv->Release();
        t->srv = rgba_mips_texture(q.data(), t->w, t->h);
        t->dev = s_f.dev;
        memcpy(t->to, to, sizeof t->to);
    }
    if (!t->srv)
        return 0;
    s_f.dl->AddImage(ImTextureRef((ImTextureID)(intptr_t)t->srv), to_px(x0, y0), to_px(x1, y1),
                     ImVec2(u0, v0), ImVec2(u1, v1), rgba(1.0f, 1.0f, 1.0f, a * s_f.alpha));
    return 1;
}

extern "C" void gp_fill(float x0, float y0, float x1, float y1, float r, float g, float b,
                        float a_top, float a_bottom)
{
    if (!s_f.dl)
        return;
    const ImU32 top = rgba(r, g, b, a_top * s_f.alpha), bot = rgba(r, g, b, a_bottom * s_f.alpha);
    s_f.dl->AddRectFilledMultiColor(to_px(x0, y0), to_px(x1, y1), top, top, bot, bot);
}

#endif /* GAME_PAGE_INTERNAL */
