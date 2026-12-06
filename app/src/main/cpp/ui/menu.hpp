#pragma once
// Suraph menu — ImGui overlay with cyberpunk aesthetic.
// Opened/closed by double-tap on screen center.
// Draggable by header. Closeable by X button.

#include <cstdint>

namespace astra::ui {

// Apply Suraph's cyberpunk ImGui style.
void applyStyle();

// Called every frame from the EGL hook.
void onFrame();

// Touch event handlers (called from renderer/egl_hook.cpp).
void onTouchDown(float x, float y);
void onTouchMove(float x, float y);
void onTouchUp(float x, float y);

// ESP loop: collect players from game memory and populate draw lists.
void updateEsp();

// Settings state (toggled from menu)
struct Config {
    // ESP
    bool boxEsp{true};
    bool skeletonEsp{true};
    bool healthBar{true};
    bool distanceLabel{true};
    bool showTeam{false};  // hide team-mates by default
    float maxEspDistance{150.f};  // meters

    // Menu
    bool visible{false};
};

extern Config g_config;

}  // namespace astra::ui
