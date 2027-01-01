/* The ID Tool's box (to-do 173, --debug only; src/id_tool.c): a small cross in the middle of the picture (split screen:
 * the first player's half) and beside it what is there. Overlay thread, from overlay.cpp's frame. English only, as the
 * other debug tools. */
#include "imgui.h"
#include "id_tool.h"

extern "C" int xbox_GpuShownRect(float dst[4]);

void id_tool_draw(float w, float h)
{
    char line[ID_LINES][ID_LINE];
    float at[2] = { 0.5f, 0.5f }, r[4] = { 0.0f, 0.0f, w, h }, s[4];
    const int n = id_tool_get() ? id_tool_text(line, at) : -1;

    if (n < 0)
        return;
    if (xbox_GpuShownRect(s) && s[2] - s[0] > 1.0f && s[3] - s[1] > 1.0f)   /* black bars: the picture inside them */
        for (int i = 0; i < 4; i++)
            r[i] = s[i];
    ImDrawList *dl = ImGui::GetBackgroundDrawList();
    const float x = r[0] + (r[2] - r[0]) * at[0], y = r[1] + (r[3] - r[1]) * at[1];
    const float u = h / 480.0f, gap = 3.0f * u, len = 8.0f * u;
    const ImU32 dark = IM_COL32(0, 0, 0, 200), light = IM_COL32(255, 255, 255, 230);

    for (int pass = 0; pass < 2; pass++) {
        const ImU32 c = pass ? light : dark;
        const float t = pass ? u : 2.5f * u;
        dl->AddLine(ImVec2(x - len, y), ImVec2(x - gap, y), c, t);
        dl->AddLine(ImVec2(x + gap, y), ImVec2(x + len, y), c, t);
        dl->AddLine(ImVec2(x, y - len), ImVec2(x, y - gap), c, t);
        dl->AddLine(ImVec2(x, y + gap), ImVec2(x, y + len), c, t);
    }
    if (!n)
        return;

    const float step = ImGui::GetTextLineHeight(), pad = 5.0f * u;
    float wide = 0.0f;
    for (int i = 0; i < n; i++) {
        const float k = ImGui::CalcTextSize(line[i]).x;
        wide = k > wide ? k : wide;
    }
    const float high = step * (float)n;
    float left = x + 14.0f * u, top = y + 14.0f * u;
    if (left + wide + pad > r[2])
        left = r[2] - wide - pad;
    if (left < r[0] + pad)
        left = r[0] + pad;
    if (top + high + pad > r[3])
        top = y - 14.0f * u - high;
    dl->AddRectFilled(ImVec2(left - pad, top - pad), ImVec2(left + wide + pad, top + high + pad), IM_COL32(0, 0, 0, 170), 3.0f * u);
    for (int i = 0; i < n; i++)
        dl->AddText(ImVec2(left, top + step * (float)i), i ? IM_COL32(210, 210, 210, 255) : IM_COL32(255, 255, 255, 255), line[i]);
}
