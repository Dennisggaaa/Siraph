// language: C++17, file: features/hook_player.hpp, runtime: Android ARM64 NDK r25+
// ARM64 inline trampoline hook on ake::opmn (managed_rva::kPlayerUpdateHook).
// Runs on the Unity main thread every player tick — the safest place to:
//   1. Resolve and cache g_mainCamera (NativeCameraGetMain RVA).
//   2. Synchronise the ESP player-data collection loop.
//
// Trampoline layout (32 bytes, mmap'd RWX):
//   [0..15]  original 16 bytes copied from the hooked function
//   [16..31] absolute branch back to original+16
//
// Hook patch (overwrites first 16 bytes of original):
//   LDR X16, #8      ; 0x58000050 — load 8-byte literal at PC+8
//   BR  X16          ; 0xD61F0200 — branch to X16 (no link)
//   .quad hookFn     ; 8-byte absolute target address

#pragma once

#include "../game/offsets.hpp"
#include "../features/visuals/esp_runtime.hpp"

#include <android/log.h>
#include <cstdint>
#include <cstring>
#include <dlfcn.h>
#include <pthread.h>
#include <sys/mman.h>
#include <unistd.h>
#include <atomic>

#define LOG_TAG_HOOK "Suraph_Hook"
#define LOGI_H(...) __android_log_print(ANDROID_LOG_INFO,  LOG_TAG_HOOK, __VA_ARGS__)
#define LOGE_H(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG_HOOK, __VA_ARGS__)

namespace astra::hook {

using namespace offsets;

// ── Camera getter ──────────────────────────────────────────────────────────
// NativeCameraGetMain() — returns the native UnityEngine.Camera* directly.
// Signature (ARM64): void* (*)(void* methodInfo)
using NativeCameraGetMainFn = void* (*)(void* methodInfo);
static NativeCameraGetMainFn g_nativeCameraGetMain{nullptr};

// Camera.WorldToScreenPoint signature already set in esp_runtime as g_worldToScreen.
// We only need to populate esp::g_mainCamera.

static std::atomic<bool> g_cameraResolved{false};
static std::uintptr_t    g_unityBase{0};

// ── ARM64 inline hook state ───────────────────────────────────────────────

static constexpr std::size_t kPatchSize     = 16;  // bytes overwritten
static constexpr std::size_t kTrampolineSize = 32; // original 16 + abs-branch 16

// Original function type: void ake_opmn(void* self_ake, void* methodInfo)
using AkeOpmnFn = void (*)(void* self, void* methodInfo);

static AkeOpmnFn  g_originalPlayerUpdate{nullptr};
static uint8_t    g_originalBytes[kPatchSize]{};
static void*      g_trampoline{nullptr};
static std::atomic<bool> g_hookInstalled{false};

// ── Trampoline builder ────────────────────────────────────────────────────

static bool buildTrampoline(std::uintptr_t originalFn, std::uintptr_t hookFn) {
    // Allocate RWX page for the trampoline.
    void* mem = mmap(nullptr, kTrampolineSize,
                     PROT_READ | PROT_WRITE | PROT_EXEC,
                     MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (mem == MAP_FAILED) {
        LOGE_H("buildTrampoline: mmap failed");
        return false;
    }

    uint8_t* t = static_cast<uint8_t*>(mem);

    // Copy original 16 bytes → trampoline[0..15]
    std::memcpy(t, reinterpret_cast<void*>(originalFn), kPatchSize);

    // Absolute branch back to originalFn + 16 → trampoline[16..31]
    // LDR X16, #8  → 0x58000050
    // BR  X16      → 0xD61F0200
    // .quad originalFn+16
    uint32_t ldr = 0x58000050u;
    uint32_t br  = 0xD61F0200u;
    std::uintptr_t retTarget = originalFn + kPatchSize;
    std::memcpy(t + 16, &ldr, 4);
    std::memcpy(t + 20, &br,  4);
    std::memcpy(t + 24, &retTarget, 8);

    // Flush I-cache (required on ARM64 after writing executable pages)
    __builtin___clear_cache(reinterpret_cast<char*>(t), reinterpret_cast<char*>(t + kTrampolineSize));

    g_trampoline = mem;
    g_originalPlayerUpdate = reinterpret_cast<AkeOpmnFn>(t);
    return true;
}

// ── Patch writer ──────────────────────────────────────────────────────────

static bool writePatch(std::uintptr_t targetFn, std::uintptr_t hookFn) {
    std::uintptr_t page     = targetFn & ~(static_cast<std::uintptr_t>(getpagesize() - 1));
    std::size_t    pageSize = getpagesize();

    if (mprotect(reinterpret_cast<void*>(page), pageSize, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
        LOGE_H("writePatch: mprotect RWX failed");
        return false;
    }

    uint8_t* dst = reinterpret_cast<uint8_t*>(targetFn);

    // LDR X16, #8
    uint32_t ldr = 0x58000050u;
    // BR X16
    uint32_t br  = 0xD61F0200u;

    std::memcpy(dst + 0, &ldr,   4);
    std::memcpy(dst + 4, &br,    4);
    std::memcpy(dst + 8, &hookFn, 8);

    __builtin___clear_cache(reinterpret_cast<char*>(dst), reinterpret_cast<char*>(dst + kPatchSize));

    mprotect(reinterpret_cast<void*>(page), pageSize, PROT_READ | PROT_EXEC);
    return true;
}

// ── Camera resolution (called once from hook thread) ──────────────────────

static void tryResolveCamera() {
    if (g_cameraResolved.load(std::memory_order_acquire)) return;
    if (!g_nativeCameraGetMain) return;

    void* cam = g_nativeCameraGetMain(nullptr);
    if (!cam) return;

    // Sanity: the pointer must be readable (avoid storing a garbage address).
    if (!esp::detail::readable(cam, 16)) return;

    esp::g_mainCamera = cam;
    g_cameraResolved.store(true, std::memory_order_release);
    LOGI_H("camera resolved: %p", cam);
}

// ── Hook function ─────────────────────────────────────────────────────────

static void playerUpdateHook(void* self, void* methodInfo) {
    // 1. Camera update (cheap atomic check; runs once).
    tryResolveCamera();

    // 2. Call original ake::opmn via trampoline.
    if (g_originalPlayerUpdate) {
        g_originalPlayerUpdate(self, methodInfo);
    }
}

// ── Public install ────────────────────────────────────────────────────────

inline bool installPlayerHook(std::uintptr_t unityBase) {
    if (g_hookInstalled.load(std::memory_order_acquire)) return true;
    if (!unityBase) return false;
    g_unityBase = unityBase;

    // Resolve NativeCameraGetMain.
    std::uintptr_t camRva = unity::kNativeCameraGetMain;
    if (camRva) {
        g_nativeCameraGetMain = reinterpret_cast<NativeCameraGetMainFn>(unityBase + camRva);
    }

    // Hook target: ake::opmn at managed_rva::kPlayerUpdateHook.
    std::uintptr_t hookTarget = unityBase + managed_rva::kPlayerUpdateHook;
    if (!esp::detail::readable(reinterpret_cast<void*>(hookTarget), kPatchSize)) {
        LOGE_H("installPlayerHook: target %p not readable", reinterpret_cast<void*>(hookTarget));
        return false;
    }

    // Save original bytes.
    std::memcpy(g_originalBytes, reinterpret_cast<void*>(hookTarget), kPatchSize);

    // Build trampoline.
    if (!buildTrampoline(hookTarget, reinterpret_cast<std::uintptr_t>(playerUpdateHook))) {
        LOGE_H("installPlayerHook: trampoline build failed");
        return false;
    }

    // Write the hook patch.
    if (!writePatch(hookTarget, reinterpret_cast<std::uintptr_t>(playerUpdateHook))) {
        LOGE_H("installPlayerHook: patch write failed");
        munmap(g_trampoline, kTrampolineSize);
        g_trampoline = nullptr;
        return false;
    }

    g_hookInstalled.store(true, std::memory_order_release);
    LOGI_H("installPlayerHook: hooked at %p", reinterpret_cast<void*>(hookTarget));
    return true;
}

// Removes the hook and restores original bytes.
// Call before unloading the .so to avoid a dangling hook.
inline void removePlayerHook(std::uintptr_t unityBase) {
    if (!g_hookInstalled.load(std::memory_order_acquire)) return;
    if (!unityBase) return;

    std::uintptr_t hookTarget = unityBase + managed_rva::kPlayerUpdateHook;
    std::uintptr_t page = hookTarget & ~(static_cast<std::uintptr_t>(getpagesize() - 1));
    mprotect(reinterpret_cast<void*>(page), getpagesize(), PROT_READ | PROT_WRITE | PROT_EXEC);
    std::memcpy(reinterpret_cast<void*>(hookTarget), g_originalBytes, kPatchSize);
    __builtin___clear_cache(
        reinterpret_cast<char*>(hookTarget),
        reinterpret_cast<char*>(hookTarget) + kPatchSize);
    mprotect(reinterpret_cast<void*>(page), getpagesize(), PROT_READ | PROT_EXEC);

    if (g_trampoline) {
        munmap(g_trampoline, kTrampolineSize);
        g_trampoline = nullptr;
    }

    g_hookInstalled.store(false, std::memory_order_release);
    LOGI_H("removePlayerHook: restored");
}

}  // namespace astra::hook
