#pragma once
// Skeleton ESP: reads Unity HumanBodyBones transforms from the character
// Animator via AnimatorGetBoneTransform (offset visuals_rva::skeleton::kAnimatorGetBoneTransform)
// and draws connected line segments on the ImGui foreground draw list.

#include "esp_runtime.hpp"
#include "../../game/offsets.hpp"
#include <imgui.h>

namespace astra::esp {

// Unity HumanBodyBones enum values (matches Unity 2021 LTS ordering).
enum class HumanBodyBones : int32_t {
    Hips          = 0,
    LeftUpperLeg  = 1,
    RightUpperLeg = 2,
    LeftLowerLeg  = 3,
    RightLowerLeg = 4,
    LeftFoot      = 5,
    RightFoot     = 6,
    Spine         = 7,
    Chest         = 8,
    Neck          = 9,
    Head          = 10,
    LeftShoulder  = 11,
    RightShoulder = 12,
    LeftUpperArm  = 13,
    RightUpperArm = 14,
    LeftLowerArm  = 15,
    RightLowerArm = 16,
    LeftHand      = 17,
    RightHand     = 18,
    UpperChest    = 54,
};

// Bone connection pairs for drawing the skeleton.
// Each pair is (from, to).
static const std::pair<HumanBodyBones, HumanBodyBones> kBonePairs[] = {
    // Spine chain
    {HumanBodyBones::Hips,          HumanBodyBones::Spine},
    {HumanBodyBones::Spine,         HumanBodyBones::Chest},
    {HumanBodyBones::Chest,         HumanBodyBones::UpperChest},
    {HumanBodyBones::UpperChest,    HumanBodyBones::Neck},
    {HumanBodyBones::Neck,          HumanBodyBones::Head},
    // Left arm
    {HumanBodyBones::UpperChest,    HumanBodyBones::LeftShoulder},
    {HumanBodyBones::LeftShoulder,  HumanBodyBones::LeftUpperArm},
    {HumanBodyBones::LeftUpperArm,  HumanBodyBones::LeftLowerArm},
    {HumanBodyBones::LeftLowerArm,  HumanBodyBones::LeftHand},
    // Right arm
    {HumanBodyBones::UpperChest,    HumanBodyBones::RightShoulder},
    {HumanBodyBones::RightShoulder, HumanBodyBones::RightUpperArm},
    {HumanBodyBones::RightUpperArm, HumanBodyBones::RightLowerArm},
    {HumanBodyBones::RightLowerArm, HumanBodyBones::RightHand},
    // Left leg
    {HumanBodyBones::Hips,          HumanBodyBones::LeftUpperLeg},
    {HumanBodyBones::LeftUpperLeg,  HumanBodyBones::LeftLowerLeg},
    {HumanBodyBones::LeftLowerLeg,  HumanBodyBones::LeftFoot},
    // Right leg
    {HumanBodyBones::Hips,          HumanBodyBones::RightUpperLeg},
    {HumanBodyBones::RightUpperLeg, HumanBodyBones::RightLowerLeg},
    {HumanBodyBones::RightLowerLeg, HumanBodyBones::RightFoot},
};
static constexpr int kBonePairCount = static_cast<int>(
    sizeof(kBonePairs) / sizeof(kBonePairs[0]));

// Animator.GetBoneTransform(HumanBodyBones) signature:
// Transform* (*)(Animator* self, int32_t bone, MethodInfo* mi)
using AnimatorGetBoneTransformFn = void* (*)(void* animator, int32_t bone, void* methodInfo);
inline AnimatorGetBoneTransformFn g_getBoneTransform{nullptr};

// Transform.get_position() signature:
// void (*)(Transform* self, Vector3* out, MethodInfo* mi)  — injected form
using TransformGetPositionFn = void (*)(void* transform, Vector3* out, void* methodInfo);
inline TransformGetPositionFn g_transformGetPosition{nullptr};

struct SkeletonConfig {
    bool  enabled{true};
    ImU32 colorEnemy{IM_COL32(255, 80, 80, 200)};
    ImU32 colorTeam {IM_COL32(80, 255, 110, 200)};
    float thickness{1.2f};
};
inline SkeletonConfig g_skelCfg;

// Cache for one player's projected bone positions (screen space).
// Index == HumanBodyBones integer value; -1 for unused slots.
struct BoneScreenCache {
    static constexpr int kMaxBone = 55;
    Vector2 pos[kMaxBone]{};
    bool    valid[kMaxBone]{};
};

// Read a bone's world position from an Animator object.
// Returns false if the bone transform is null or unreadable.
inline bool getBoneWorld(void* animator, HumanBodyBones bone, Vector3& out) {
    if (!g_getBoneTransform || !animator) return false;
    void* transform = g_getBoneTransform(animator, static_cast<int32_t>(bone), nullptr);
    if (!transform) return false;
    if (!g_transformGetPosition) {
        // Fallback: read position from Transform native struct directly.
        // Unity Transform stores its position at TRS matrix column 3 (offset 0x90 in some builds).
        // Use a conservative read.
        Vector3 pos{};
        using namespace detail;
        if (!readValue(reinterpret_cast<void*>(
            reinterpret_cast<std::uintptr_t>(transform) + 0x90), pos)) return false;
        out = pos;
        return true;
    }
    g_transformGetPosition(transform, &out, nullptr);
    return true;
}

// Project all required bones into screen space and store in cache.
inline void buildBoneCache(void* animator, BoneScreenCache& cache) {
    for (int i = 0; i < BoneScreenCache::kMaxBone; ++i) cache.valid[i] = false;
    for (const auto& pair : kBonePairs) {
        for (HumanBodyBones bone : {pair.first, pair.second}) {
            int idx = static_cast<int>(bone);
            if (idx < 0 || idx >= BoneScreenCache::kMaxBone) continue;
            if (cache.valid[idx]) continue;
            Vector3 world{};
            if (!getBoneWorld(animator, bone, world)) continue;
            Vector2 screen_pos{};
            if (!worldToScreen(world, screen_pos)) continue;
            cache.pos[idx]   = screen_pos;
            cache.valid[idx] = true;
        }
    }
}

// Draw skeleton lines for one player given their animator.
inline void renderSkeletonEsp(ImDrawList* dl, void* animator, bool isEnemy) {
    if (!g_skelCfg.enabled || !dl || !animator) return;

    BoneScreenCache cache{};
    buildBoneCache(animator, cache);

    ImU32 col = isEnemy ? g_skelCfg.colorEnemy : g_skelCfg.colorTeam;

    for (int i = 0; i < kBonePairCount; ++i) {
        int ia = static_cast<int>(kBonePairs[i].first);
        int ib = static_cast<int>(kBonePairs[i].second);
        if (ia < 0 || ia >= BoneScreenCache::kMaxBone) continue;
        if (ib < 0 || ib >= BoneScreenCache::kMaxBone) continue;
        if (!cache.valid[ia] || !cache.valid[ib]) continue;
        dl->AddLine(
            {cache.pos[ia].x, cache.pos[ia].y},
            {cache.pos[ib].x, cache.pos[ib].y},
            col,
            g_skelCfg.thickness
        );
    }
}

// Initialize function pointers from base address.
inline void initSkeletonFunctions(std::uintptr_t base) {
    using namespace offsets::visuals_rva;
    if (!g_getBoneTransform && skeleton::kAnimatorGetBoneTransform) {
        g_getBoneTransform = reinterpret_cast<AnimatorGetBoneTransformFn>(
            base + skeleton::kAnimatorGetBoneTransform);
    }
    if (!g_transformGetPosition && transform_rva::kGetPosition) {
        g_transformGetPosition = reinterpret_cast<TransformGetPositionFn>(
            base + transform_rva::kGetPosition);
    }
}

}  // namespace astra::esp
