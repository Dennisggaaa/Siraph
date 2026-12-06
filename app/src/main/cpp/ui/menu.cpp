// language: C++17, file: ui/menu.cpp, runtime: Android ARM64 NDK r25+
// Suraph overlay menu + ESP player loop.
// Cyberpunk neon aesthetic. Opened by double-tap screen center.

#include "menu.hpp"
#include "../features/visuals/esp_runtime.hpp"
#include "../features/visuals/box_esp.hpp"
#include "../features/visuals/skeleton_esp.hpp"
#include "../game/offsets.hpp"
#include "../game/il2cpp_meta.hpp"

#include <imgui.h>
#include <backends/imgui_impl_opengl3.h>
#include <android/log.h>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <cstdio>
#include <atomic>
#include <chrono>

#define LOG_TAG "Suraph_UI"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO,  LOG_TAG, __VA_ARGS__)

namespace astra::ui {

Config g_config{};

// ── Colour palette ────────────────────────────────────────────────────────

static constexpr ImVec4 kCyan       = {0.00f, 0.90f, 1.00f, 1.00f};
static constexpr ImVec4 kDarkBg     = {0.04f, 0.04f, 0.08f, 0.96f};
static constexpr ImVec4 kCardBg     = {0.06f, 0.06f, 0.12f, 1.00f};
static constexpr ImVec4 kBorder     = {0.00f, 0.55f, 0.70f, 0.60f};
static constexpr ImVec4 kText       = {0.85f, 0.95f, 1.00f, 1.00f};
static constexpr ImVec4 kDimText    = {0.40f, 0.50f, 0.60f, 1.00f};
static constexpr ImVec4 kGreen      = {0.10f, 1.00f, 0.55f, 1.00f};
static constexpr ImVec4 kRed        = {1.00f, 0.25f, 0.25f, 1.00f};
static constexpr ImVec4 kBtnActive  = {0.00f, 0.75f, 0.90f, 1.00f};
static constexpr ImVec4 kBtnHover   = {0.00f, 0.60f, 0.75f, 1.00f};
static constexpr ImVec4 kBtnBg      = {0.00f, 0.40f, 0.55f, 1.00f};
static constexpr ImVec4 kToggleOn   = {0.00f, 0.90f, 1.00f, 1.00f};
static constexpr ImVec4 kToggleOff  = {0.20f, 0.20f, 0.30f, 1.00f};
static constexpr ImVec4 kHeader     = {0.04f, 0.08f, 0.14f, 1.00f};

void applyStyle() {
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding    = 10.f;
    s.ChildRounding     = 8.f;
    s.FrameRounding     = 6.f;
    s.GrabRounding      = 6.f;
    s.PopupRounding     = 8.f;
    s.ScrollbarRounding = 6.f;
    s.TabRounding       = 6.f;
    s.WindowBorderSize  = 1.f;
    s.FrameBorderSize   = 0.f;
    s.WindowPadding     = {12.f, 10.f};
    s.FramePadding      = {8.f,  5.f};
    s.ItemSpacing       = {8.f,  7.f};
    s.ItemInnerSpacing  = {6.f,  4.f};
    s.IndentSpacing     = 18.f;
    s.ScrollbarSize     = 10.f;
    s.GrabMinSize       = 10.f;
    s.WindowTitleAlign  = {0.5f, 0.5f};

    ImVec4* c = s.Colors;
    c[ImGuiCol_WindowBg]         = kDarkBg;
    c[ImGuiCol_ChildBg]          = kCardBg;
    c[ImGuiCol_PopupBg]          = kDarkBg;
    c[ImGuiCol_Border]           = kBorder;
    c[ImGuiCol_BorderShadow]     = {0,0,0,0};
    c[ImGuiCol_FrameBg]          = {0.08f,0.08f,0.14f,1.f};
    c[ImGuiCol_FrameBgHovered]   = {0.10f,0.15f,0.22f,1.f};
    c[ImGuiCol_FrameBgActive]    = {0.12f,0.20f,0.28f,1.f};
    c[ImGuiCol_TitleBg]          = kHeader;
    c[ImGuiCol_TitleBgActive]    = kHeader;
    c[ImGuiCol_TitleBgCollapsed] = kHeader;
    c[ImGuiCol_MenuBarBg]        = kHeader;
    c[ImGuiCol_ScrollbarBg]      = {0.03f,0.03f,0.06f,1.f};
    c[ImGuiCol_ScrollbarGrab]    = {0.f,0.5f,0.65f,1.f};
    c[ImGuiCol_ScrollbarGrabHovered] = {0.f,0.65f,0.80f,1.f};
    c[ImGuiCol_ScrollbarGrabActive]  = {0.f,0.80f,1.f,1.f};
    c[ImGuiCol_CheckMark]        = kCyan;
    c[ImGuiCol_SliderGrab]       = kCyan;
    c[ImGuiCol_SliderGrabActive] = {0.f,1.f,1.f,1.f};
    c[ImGuiCol_Button]           = kBtnBg;
    c[ImGuiCol_ButtonHovered]    = kBtnHover;
    c[ImGuiCol_ButtonActive]     = kBtnActive;
    c[ImGuiCol_Header]           = {0.f,0.4f,0.55f,0.8f};
    c[ImGuiCol_HeaderHovered]    = {0.f,0.55f,0.72f,0.9f};
    c[ImGuiCol_HeaderActive]     = kBtnActive;
    c[ImGuiCol_Separator]        = {0.f,0.4f,0.55f,0.5f};
    c[ImGuiCol_SeparatorHovered] = kCyan;
    c[ImGuiCol_SeparatorActive]  = kCyan;
    c[ImGuiCol_ResizeGrip]       = {0.f,0.5f,0.65f,0.3f};
    c[ImGuiCol_ResizeGripHovered]= {0.f,0.65f,0.80f,0.7f};
    c[ImGuiCol_ResizeGripActive] = {0.f,0.80f,1.f,1.f};
    c[ImGuiCol_Tab]              = {0.06f,0.10f,0.16f,1.f};
    c[ImGuiCol_TabHovered]       = {0.f,0.55f,0.72f,1.f};
    c[ImGuiCol_TabActive]        = {0.f,0.4f,0.55f,1.f};
    c[ImGuiCol_Text]             = kText;
    c[ImGuiCol_TextDisabled]     = kDimText;
    c[ImGuiCol_PlotLines]        = kCyan;
    c[ImGuiCol_PlotLinesHovered] = {0.f,1.f,1.f,1.f};
    c[ImGuiCol_PlotHistogram]    = kCyan;
    c[ImGuiCol_PlotHistogramHovered] = {0.f,1.f,1.f,1.f};
    c[ImGuiCol_TableBorderLight] = {0.f,0.3f,0.4f,0.5f};
    c[ImGuiCol_TableBorderStrong]= {0.f,0.4f,0.55f,0.8f};
    c[ImGuiCol_NavHighlight]     = kCyan;
}

// ── Helper widgets ────────────────────────────────────────────────────────

static void toggleButton(const char* label, bool& val) {
    ImVec2 size{44.f, 22.f};
    float rounding = 11.f;
    ImVec2 pos = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // Click detection
    ImGui::InvisibleButton(label, size);
    if (ImGui::IsItemClicked()) val = !val;

    ImU32 bgCol = val ? IM_COL32(0, 220, 255, 220) : IM_COL32(35, 35, 55, 220);
    dl->AddRectFilled(pos, {pos.x + size.x, pos.y + size.y}, bgCol, rounding);
    dl->AddRect(pos, {pos.x + size.x, pos.y + size.y},
                val ? IM_COL32(0,230,255,255) : IM_COL32(60,70,90,200), rounding, 0, 1.2f);

    float knobX = val ? pos.x + size.x - 13.f : pos.x + 13.f;
    float knobY = pos.y + size.y * 0.5f;
    dl->AddCircleFilled({knobX, knobY}, 8.f, IM_COL32(255,255,255,240));
}

// Labeled toggle row
static void espToggle(const char* label, bool& val) {
    ImGui::PushID(label);
    ImGui::Text("%s", label);
    ImGui::SameLine(ImGui::GetContentRegionAvail().x - 48.f);
    toggleButton("##tog", val);
    ImGui::PopID();
}

// Neon separator
static void neonSeparator() {
    ImVec2 p = ImGui::GetCursorScreenPos();
    float w = ImGui::GetContentRegionAvail().x;
    ImGui::GetWindowDrawList()->AddLine(
        {p.x, p.y + 1.f}, {p.x + w, p.y + 1.f},
        IM_COL32(0, 180, 220, 80), 1.f);
    ImGui::Dummy({w, 3.f});
}

// ── Double-tap detection ──────────────────────────────────────────────────

static float g_lastTapX    = 0.f;
static float g_lastTapY    = 0.f;
static int64_t g_lastTapMs = 0;
static constexpr int64_t kDoubleTapMs  = 350;   // ms between taps
static constexpr float   kDoubleTapRadius = 120.f;  // pixel radius around center

static int64_t nowMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

void onTouchDown(float x, float y) {
    int64_t now = nowMs();
    float sw = esp::g_screenW.load(std::memory_order_relaxed);
    float sh = esp::g_screenH.load(std::memory_order_relaxed);
    float cx = sw * 0.5f, cy = sh * 0.5f;

    bool nearCenter = (std::abs(x - cx) < kDoubleTapRadius &&
                       std::abs(y - cy) < kDoubleTapRadius);
    bool nearLast   = (std::abs(x - g_lastTapX) < kDoubleTapRadius &&
                       std::abs(y - g_lastTapY) < kDoubleTapRadius);
    bool quick      = (now - g_lastTapMs) < kDoubleTapMs;

    if (nearCenter && nearLast && quick) {
        g_config.visible = !g_config.visible;
        g_lastTapMs = 0;  // reset so triple-tap doesn't toggle again
        return;
    }
    g_lastTapX  = x;
    g_lastTapY  = y;
    g_lastTapMs = now;
}

// ── Drag state ────────────────────────────────────────────────────────────
// ImGui handles window dragging natively when ImGuiWindowFlags_NoMove is NOT set.
// We just need to let through the touch when the menu is visible.

void onTouchMove(float /*x*/, float /*y*/) {}
void onTouchUp(float /*x*/, float /*y*/) {}

// ── ESP player loop ───────────────────────────────────────────────────────
// Traverses the ECS-like NetObject graph:
// ClientWorld → Registry → Store → yjk<krm> objects
// then reads per-player components (Stats, Model/Animator, etc.)
// and calls box/skeleton renderers.

struct PlayerInfo {
    esp::Bounds  bounds{};
    void*        animator{nullptr};
    float        hp{100.f};
    float        maxHp{100.f};
    float        dist{0.f};
    bool         enemy{true};
    bool         valid{false};
};

static constexpr int kMaxPlayers = 32;
static PlayerInfo g_players[kMaxPlayers]{};
static int        g_playerCount = 0;

using namespace offsets;

static std::uintptr_t g_unityBase = 0;

template <typename T = void*>
static T rp(const void* base, std::ptrdiff_t off) {
    return esp::detail::readPtr<T>(base, off);
}
template <typename T>
static bool rv(const void* addr, T& out) {
    return esp::detail::readValue(addr, out);
}

static void collectPlayers() {
    g_playerCount = 0;
    if (!g_unityBase) return;

    // Read ClientWorld static instance from kClientWorld typeinfo
    void* clientWorldTypeInfo = reinterpret_cast<void*>(g_unityBase + typeinfo::kClientWorld);
    void* clientWorldPtr = nullptr;
    if (!rv(clientWorldTypeInfo, clientWorldPtr) || !clientWorldPtr) return;

    void* clientWorld = nullptr;
    if (!rv(clientWorldPtr, clientWorld) || !clientWorld) return;

    // njh.registry (kRegistry offset)
    void* registry = rp(clientWorld, field::njh::kRegistry);
    if (!registry) return;

    // gat.store
    void* store = rp(registry, field::gat::kStore);
    if (!store) return;

    // gzx.objects
    void* objects = rp(store, field::gzx::kObjects);
    if (!objects) return;

    // yjk.items / count
    void* items = rp(objects, field::yjk::kItems);
    uint32_t count = 0;
    rv(reinterpret_cast<const void*>(
        reinterpret_cast<std::uintptr_t>(objects) + field::yjk::kCount), count);

    if (!items || count == 0 || count > 64) return;

    for (uint32_t i = 0; i < count && g_playerCount < kMaxPlayers; ++i) {
        // items[i] = NetObject*
        void* netObj = rp(reinterpret_cast<const void*>(
            reinterpret_cast<std::uintptr_t>(items) + managed::kArrayData + i * sizeof(void*)), 0);
        if (!netObj) continue;

        // ake component (Player)
        void* partsContainer = rp(netObj, field::mfc::kPartsContainer);
        if (!partsContainer) continue;
        void* partList = rp(partsContainer, field::part_container::kPartList);
        if (!partList) continue;
        void* partItems = rp(partList, field::managed_list::kItems);
        uint32_t partCount = 0;
        rv(reinterpret_cast<const void*>(
            reinterpret_cast<std::uintptr_t>(partList) + field::managed_list::kSize), partCount);
        if (!partItems || partCount == 0) continue;

        // Find ake (Player) part
        void* playerPart = nullptr;
        for (uint32_t p = 0; p < partCount && p < 16; ++p) {
            void* part = rp(reinterpret_cast<const void*>(
                reinterpret_cast<std::uintptr_t>(partItems) + managed::kArrayData + p * sizeof(void*)), 0);
            if (!part) continue;
            // Check klass matches ake by typeinfo address
            void* klass = nullptr;
            rv(part, klass);  // vtable ptr
            if (!klass) continue;
            void* klassType = nullptr;
            rv(klass, klassType);
            if (reinterpret_cast<std::uintptr_t>(klassType) ==
                g_unityBase + typeinfo::kPlayer) {
                playerPart = part;
                break;
            }
        }
        if (!playerPart) continue;

        // Skip local player (localOwned == true)
        bool localOwned = false;
        rv(reinterpret_cast<const void*>(
            reinterpret_cast<std::uintptr_t>(netObj) + field::mfc::kLocalOwned), localOwned);
        if (localOwned) continue;

        // Stats
        void* stats = rp(playerPart, field::ake::kStats);
        float hp = 0.f, maxHp = 100.f;
        if (stats) {
            uint16_t hpRaw = 0, maxHpRaw = 100;
            rv(reinterpret_cast<const void*>(
                reinterpret_cast<std::uintptr_t>(stats) + field::ylw::kHp), hpRaw);
            rv(reinterpret_cast<const void*>(
                reinterpret_cast<std::uintptr_t>(stats) + field::ylw::kMaxHp), maxHpRaw);
            hp    = static_cast<float>(hpRaw);
            maxHp = static_cast<float>(maxHpRaw > 0 ? maxHpRaw : 100);
        }
        if (hp <= 0.f) continue;  // dead

        // Team
        uint8_t team = 0;
        rv(reinterpret_cast<const void*>(
            reinterpret_cast<std::uintptr_t>(playerPart) + field::ake::kTeam), team);

        // Local player team (read from registry)
        // For simplicity: team != 0 → enemy (team 0 is usually default/spectator).
        // A proper local-team read would go through InputManager.
        bool enemy = (team != 0);

        if (!g_config.showTeam && !enemy) continue;

        // Model → Animator
        // Find dwc (Transforms) part to get to Model
        void* model      = nullptr;
        void* animator   = nullptr;
        for (uint32_t p = 0; p < partCount && p < 16; ++p) {
            void* part = rp(reinterpret_cast<const void*>(
                reinterpret_cast<std::uintptr_t>(partItems) + managed::kArrayData + p * sizeof(void*)), 0);
            if (!part) continue;
            void* klass = nullptr;
            rv(part, klass);
            void* klassType = nullptr;
            rv(klass, klassType);
            if (reinterpret_cast<std::uintptr_t>(klassType) ==
                g_unityBase + typeinfo::kModel) {
                model = part;
                // jgi.animator
                animator = rp(model, field::jgi::kAnimator);
                break;
            }
        }

        // Bounds: use CharacterController capsule approximation if no renderer
        // Build a rough bounds from the head position
        esp::Bounds bounds{};
        if (animator && esp::g_getBoneTransform) {
            esp::Vector3 hipsWorld{};
            if (esp::getBoneWorld(animator, esp::HumanBodyBones::Hips, hipsWorld)) {
                bounds.center  = {hipsWorld.x, hipsWorld.y + 0.9f, hipsWorld.z};
                bounds.extents = {0.35f, 0.9f, 0.35f};
            }
        }

        // Distance from screen center (approximate: use bounds center or hips)
        esp::Vector2 screenCenter{};
        bool visible = esp::worldToScreen(bounds.center, screenCenter);
        if (!visible && bounds.center.x == 0.f && bounds.center.y == 0.f) continue;

        // Rough distance: magnitude of bounds.center (needs local player pos for real distance)
        // Placeholder: 0 until local player position reading is added
        float dist = 0.f;

        PlayerInfo& pi = g_players[g_playerCount++];
        pi.bounds   = bounds;
        pi.animator = animator;
        pi.hp       = hp;
        pi.maxHp    = maxHp;
        pi.dist     = dist;
        pi.enemy    = enemy;
        pi.valid    = true;
    }
}

// ── Menu drawing ──────────────────────────────────────────────────────────

static void drawMenu() {
    if (!g_config.visible) return;

    float sw = esp::g_screenW.load(std::memory_order_relaxed);
    float sh = esp::g_screenH.load(std::memory_order_relaxed);

    // Initial position: left-center of screen
    ImGui::SetNextWindowPos({sw * 0.05f, sh * 0.25f}, ImGuiCond_Once);
    ImGui::SetNextWindowSize({260.f, 0.f}, ImGuiCond_Once);
    ImGui::SetNextWindowBgAlpha(0.96f);

    ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse |
        ImGuiWindowFlags_NoResize;

    bool open = true;
    ImGui::Begin("##Suraph", &open, flags);
    if (!open) { g_config.visible = false; ImGui::End(); return; }

    // ── Title bar ──────────────────────────────────────────────────────
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 wpos = ImGui::GetWindowPos();
        ImVec2 wsize = ImGui::GetWindowSize();
        // Neon top border line
        dl->AddLine({wpos.x, wpos.y + 1.f},
                    {wpos.x + wsize.x, wpos.y + 1.f},
                    IM_COL32(0, 220, 255, 255), 2.f);
    }

    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 4.f);
    ImGui::TextColored(kCyan, "SURAPH");
    ImGui::SameLine(ImGui::GetContentRegionAvail().x - 20.f);
    ImGui::PushStyleColor(ImGuiCol_Button,        {0.f,0.f,0.f,0.f});
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, {1.f,0.2f,0.2f,0.4f});
    ImGui::PushStyleColor(ImGuiCol_ButtonActive,  {1.f,0.2f,0.2f,0.8f});
    if (ImGui::SmallButton("X")) g_config.visible = false;
    ImGui::PopStyleColor(3);

    ImGui::TextColored(kDimText, "Standoff 2 · 1.1.0");
    neonSeparator();

    // ── Tabs ───────────────────────────────────────────────────────────
    if (ImGui::BeginTabBar("##tabs")) {

        // ── ESP tab ────────────────────────────────────────────────────
        if (ImGui::BeginTabItem("ESP")) {
            ImGui::Spacing();

            ImGui::PushStyleColor(ImGuiCol_ChildBg, kCardBg);
            ImGui::BeginChild("##espcard", {0.f, 0.f}, false, ImGuiWindowFlags_NoScrollbar);

            espToggle("Box ESP", g_config.boxEsp);
            if (g_config.boxEsp) {
                ImGui::Indent(10.f);
                espToggle("Health Bar", g_config.healthBar);
                espToggle("Distance", g_config.distanceLabel);
                ImGui::Unindent(10.f);
            }
            neonSeparator();

            espToggle("Skeleton ESP", g_config.skeletonEsp);
            neonSeparator();

            espToggle("Show Team", g_config.showTeam);
            neonSeparator();

            ImGui::TextColored(kDimText, "Max Distance");
            ImGui::SameLine();
            ImGui::SetNextItemWidth(-1.f);
            ImGui::PushStyleColor(ImGuiCol_SliderGrab, kCyan);
            ImGui::SliderFloat("##dist", &g_config.maxEspDistance, 10.f, 300.f, "%.0fm");
            ImGui::PopStyleColor();

            ImGui::Spacing();
            ImGui::TextColored(kDimText, "Players visible: %d", g_playerCount);

            ImGui::EndChild();
            ImGui::PopStyleColor();
            ImGui::EndTabItem();
        }

        // ── About tab ─────────────────────────────────────────────────
        if (ImGui::BeginTabItem("Info")) {
            ImGui::Spacing();
            ImGui::TextColored(kCyan,    "SURAPH v1.0.0");
            ImGui::TextColored(kDimText, "Standoff 2 1.1.0 ARM64");
            neonSeparator();
            ImGui::TextColored(kText,    "FEATURES");
            ImGui::Bullet(); ImGui::TextColored(kGreen, "Box ESP");
            ImGui::Bullet(); ImGui::TextColored(kGreen, "Skeleton ESP");
            ImGui::Bullet(); ImGui::TextColored(kGreen, "Anti-Cheat Bypass");
            neonSeparator();
            ImGui::TextColored(kDimText, "Double-tap center to toggle");
            ImGui::TextColored(kDimText, "Drag header to move");
            ImGui::EndTabItem();
        }

        ImGui::EndTabBar();
    }

    ImGui::End();
}

// ── ESP draw (world-space overlays) ───────────────────────────────────────

static void drawEspOverlays() {
    if (g_playerCount == 0) return;

    ImDrawList* dl = ImGui::GetBackgroundDrawList();

    for (int i = 0; i < g_playerCount; ++i) {
        const PlayerInfo& pi = g_players[i];
        if (!pi.valid) continue;

        // Box ESP
        if (g_config.boxEsp) {
            esp::renderBoxEsp(dl,
                              pi.bounds,
                              g_config.healthBar ? pi.hp : -1.f,
                              pi.maxHp,
                              g_config.distanceLabel ? pi.dist : -1.f,
                              pi.enemy);
        }

        // Skeleton ESP
        if (g_config.skeletonEsp && pi.animator) {
            esp::renderSkeletonEsp(dl, pi.animator, pi.enemy);
        }
    }
}

// ── onFrame ───────────────────────────────────────────────────────────────

void onFrame() {
    // Run ESP data collection
    collectPlayers();

    // Draw world-space overlays (always when ESP enabled)
    if (g_config.boxEsp || g_config.skeletonEsp) {
        drawEspOverlays();
    }

    // Draw menu on top
    drawMenu();
}

void updateEsp() {
    collectPlayers();
}

}  // namespace astra::ui
