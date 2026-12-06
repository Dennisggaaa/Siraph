#pragma once
// Box ESP: projects a 3D AABB from the renderer bounds to screen and draws
// a 2D bounding box using ImGui draw list.
// Called once per visible enemy from the ESP loop in menu.cpp.

#include "esp_runtime.hpp"
#include "../../game/offsets.hpp"
#include <imgui.h>

namespace astra::esp {

using namespace detail;

// AABB representation matching Unity Bounds (center + extents).
struct Bounds {
    Vector3 center{};
    Vector3 extents{};
};

// Project all 8 AABB corners and return the min/max screen rect.
// Returns false if any corner is behind the camera (z<=0).
inline bool boundsToBox2D(const Bounds& b,
                           float& outX, float& outY,
                           float& outW, float& outH) {
    // 8 corners
    const Vector3 corners[8] = {
        {b.center.x - b.extents.x, b.center.y - b.extents.y, b.center.z - b.extents.z},
        {b.center.x + b.extents.x, b.center.y - b.extents.y, b.center.z - b.extents.z},
        {b.center.x - b.extents.x, b.center.y + b.extents.y, b.center.z - b.extents.z},
        {b.center.x + b.extents.x, b.center.y + b.extents.y, b.center.z - b.extents.z},
        {b.center.x - b.extents.x, b.center.y - b.extents.y, b.center.z + b.extents.z},
        {b.center.x + b.extents.x, b.center.y - b.extents.y, b.center.z + b.extents.z},
        {b.center.x - b.extents.x, b.center.y + b.extents.y, b.center.z + b.extents.z},
        {b.center.x + b.extents.x, b.center.y + b.extents.y, b.center.z + b.extents.z},
    };

    float minX = 1e9f, minY = 1e9f, maxX = -1e9f, maxY = -1e9f;
    int valid = 0;

    for (const auto& c : corners) {
        Vector2 s{};
        if (!worldToScreen(c, s)) continue;
        ++valid;
        if (s.x < minX) minX = s.x;
        if (s.y < minY) minY = s.y;
        if (s.x > maxX) maxX = s.x;
        if (s.y > maxY) maxY = s.y;
    }

    if (valid < 4) return false;  // at least half the box visible
    outX = minX;
    outY = minY;
    outW = maxX - minX;
    outH = maxY - minY;
    return outW > 4.f && outH > 4.f;
}

struct BoxEspConfig {
    bool enabled{true};
    ImU32 colorEnemy{IM_COL32(255, 50,  50,  255)};  // red
    ImU32 colorTeam {IM_COL32(50,  255, 100, 255)};  // green
    float thickness{1.5f};
    bool  cornerOnly{false};  // corner-bracket style
};

inline BoxEspConfig g_boxCfg;

// cornerFraction: how much of the edge to draw for corner style [0..0.5]
static constexpr float kCornerFrac = 0.25f;

inline void drawBox(ImDrawList* dl,
                    float x, float y, float w, float h,
                    ImU32 col, float thick) {
    if (g_boxCfg.cornerOnly) {
        float cx = w * kCornerFrac, cy = h * kCornerFrac;
        // TL
        dl->AddLine({x,    y},    {x+cx, y},    col, thick);
        dl->AddLine({x,    y},    {x,    y+cy}, col, thick);
        // TR
        dl->AddLine({x+w,  y},    {x+w-cx,y},  col, thick);
        dl->AddLine({x+w,  y},    {x+w,  y+cy},col, thick);
        // BL
        dl->AddLine({x,    y+h},  {x+cx, y+h}, col, thick);
        dl->AddLine({x,    y+h},  {x,    y+h-cy},col,thick);
        // BR
        dl->AddLine({x+w,  y+h},  {x+w-cx,y+h},col,thick);
        dl->AddLine({x+w,  y+h},  {x+w,  y+h-cy},col,thick);
    } else {
        dl->AddRect({x, y}, {x+w, y+h}, col, 0.f, 0, thick);
    }
}

// Draw a health bar to the left of the box.
inline void drawHealthBar(ImDrawList* dl,
                           float x, float y, float h,
                           float hp, float maxHp) {
    if (maxHp <= 0.f) return;
    float ratio = hp / maxHp;
    if (ratio < 0.f) ratio = 0.f;
    if (ratio > 1.f) ratio = 1.f;
    float barX  = x - 6.f;
    float barW  = 3.f;
    // Background
    dl->AddRectFilled({barX, y}, {barX+barW, y+h}, IM_COL32(30,30,30,200));
    // HP fill (green → yellow → red)
    ImU32 fillCol;
    if (ratio > 0.6f)       fillCol = IM_COL32(50, 220, 80,  255);
    else if (ratio > 0.3f)  fillCol = IM_COL32(220,200, 20,  255);
    else                    fillCol = IM_COL32(220, 50,  50,  255);
    float fillTop = y + h * (1.f - ratio);
    dl->AddRectFilled({barX, fillTop}, {barX+barW, y+h}, fillCol);
}

// Distance label above the box.
inline void drawDistanceLabel(ImDrawList* dl, float x, float y,
                               float dist, bool enemy) {
    char buf[16];
    snprintf(buf, sizeof(buf), "%.0fm", dist);
    ImVec2 ts = ImGui::CalcTextSize(buf);
    ImU32 shadowCol = IM_COL32(0,0,0,180);
    ImVec2 pos{x - ts.x * 0.5f, y - ts.y - 2.f};
    dl->AddText({pos.x+1,pos.y+1}, shadowCol, buf);
    dl->AddText(pos, enemy ? IM_COL32(255,80,80,255) : IM_COL32(80,255,120,255), buf);
}

// Main entry: render box ESP for one player.
// playerPos: 3D world position (Vector3)
// bounds:    cached renderer AABB
// hp/maxHp: from ylw fields
// dist:      distance from local player in meters
// isEnemy:   team check result
inline void renderBoxEsp(ImDrawList* dl,
                          const Bounds& bounds,
                          float hp, float maxHp,
                          float dist,
                          bool isEnemy) {
    if (!g_boxCfg.enabled || !dl) return;
    float x, y, w, h;
    if (!boundsToBox2D(bounds, x, y, w, h)) return;

    ImU32 col = isEnemy ? g_boxCfg.colorEnemy : g_boxCfg.colorTeam;
    drawBox(dl, x, y, w, h, col, g_boxCfg.thickness);
    drawHealthBar(dl, x, y, h, hp, maxHp);
    drawDistanceLabel(dl, x + w * 0.5f, y, dist, isEnemy);
}

}  // namespace astra::esp
