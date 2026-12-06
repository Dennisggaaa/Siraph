#pragma once
// ESP runtime - memory helpers, type utilities, player world resolution.
// il2cpp_meta.hpp and all features depend on this header.

#include <android/log.h>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <dlfcn.h>
#include <sys/mman.h>
#include <unistd.h>
#include <atomic>
#include <array>
#include <cmath>

namespace astra::esp {

static constexpr const char* kLogTag = "Suraph";

// ── Math types ──────────────────────────────────────────────────────────────

struct Vector2 {
    float x{0.f}, y{0.f};
    Vector2() = default;
    Vector2(float x, float y) : x(x), y(y) {}
    Vector2 operator+(const Vector2& o) const { return {x+o.x, y+o.y}; }
    Vector2 operator-(const Vector2& o) const { return {x-o.x, y-o.y}; }
    Vector2 operator*(float s) const { return {x*s, y*s}; }
    float length() const { return std::sqrt(x*x + y*y); }
};

struct Vector3 {
    float x{0.f}, y{0.f}, z{0.f};
    Vector3() = default;
    Vector3(float x, float y, float z) : x(x), y(y), z(z) {}
    Vector3 operator+(const Vector3& o) const { return {x+o.x, y+o.y, z+o.z}; }
    Vector3 operator-(const Vector3& o) const { return {x-o.x, y-o.y, z-o.z}; }
    float dot(const Vector3& o) const { return x*o.x + y*o.y + z*o.z; }
    float length() const { return std::sqrt(x*x + y*y + z*z); }
};

struct Color {
    float r{1.f}, g{1.f}, b{1.f}, a{1.f};
    Color() = default;
    Color(float r, float g, float b, float a=1.f) : r(r), g(g), b(b), a(a) {}
    // ImVec4-compatible
    static Color fromHex(uint32_t hex) {
        return {
            ((hex >> 16) & 0xFF) / 255.f,
            ((hex >> 8)  & 0xFF) / 255.f,
            ((hex)       & 0xFF) / 255.f,
            ((hex >> 24) & 0xFF) / 255.f
        };
    }
};

// ── Memory safety ────────────────────────────────────────────────────────────

namespace detail {

// Returns true if [addr, addr+size) is mapped and readable.
// Uses /proc/self/maps page-cached check to avoid SIGSEGV.
inline bool readable(const void* addr, std::size_t size) {
    if (!addr || size == 0) return false;
    // msync on PROT_READ regions succeeds; on unmapped or write-only it fails.
    // This is lighter than parsing maps for every read.
    auto base = reinterpret_cast<std::uintptr_t>(addr);
    auto end  = base + size;
    auto page_base = base & ~(static_cast<std::uintptr_t>(getpagesize() - 1));
    while (page_base < end) {
        unsigned char vec = 0;
        if (mincore(reinterpret_cast<void*>(page_base), getpagesize(), &vec) != 0) return false;
        page_base += getpagesize();
    }
    return true;
}

template <typename T>
inline bool readValue(const void* addr, T& out) {
    if (!readable(addr, sizeof(T))) return false;
    std::memcpy(&out, addr, sizeof(T));
    return true;
}

template <typename T>
inline bool readValue(void* addr, T& out) {
    return readValue(static_cast<const void*>(addr), out);
}

// Read a pointer from an offset within a base pointer.
template <typename T = void*>
inline T readPtr(const void* base, std::ptrdiff_t offset) {
    if (!base) return {};
    T out{};
    readValue(reinterpret_cast<const void*>(
        reinterpret_cast<std::uintptr_t>(base) + offset), out);
    return out;
}

// Read the klass name from an il2cpp object header.
// Il2CppObject layout: vtable* @0x00, monitor* @0x08; klass* is at vtable[0].
// The klass name field offset is defined in offsets.hpp (class_layout::kName).
inline const char* className(void* klass) {
    if (!klass) return nullptr;
    void* name = nullptr;
    if (!readValue(reinterpret_cast<void*>(
        reinterpret_cast<std::uintptr_t>(klass) + 0x188), name)) return nullptr;
    return static_cast<const char*>(name);
}

inline bool nameEquals(const char* a, const char* b) {
    if (!a || !b) return false;
    // Guard: at most 256 chars before we bail
    for (int i = 0; i < 256; ++i) {
        char ca, cb;
        if (!readValue(a + i, ca) || !readValue(b + i, cb)) return false;
        if (ca != cb) return false;
        if (ca == '\0') return true;
    }
    return false;
}

template <typename T>
inline T resolveSymbol(void* handle, const char* name) {
    if (!name) return nullptr;
    if (handle) {
        if (void* sym = dlsym(handle, name)) return reinterpret_cast<T>(sym);
    }
    if (void* sym = dlsym(RTLD_DEFAULT, name)) return reinterpret_cast<T>(sym);
    return nullptr;
}

}  // namespace detail

// ── Screen geometry ──────────────────────────────────────────────────────────

struct ScreenInfo {
    float width{0.f};
    float height{0.f};
};

inline std::atomic<float> g_screenW{1080.f};
inline std::atomic<float> g_screenH{1920.f};

inline void setScreen(float w, float h) {
    g_screenW.store(w, std::memory_order_relaxed);
    g_screenH.store(h, std::memory_order_relaxed);
}

inline ScreenInfo screen() {
    return {
        g_screenW.load(std::memory_order_relaxed),
        g_screenH.load(std::memory_order_relaxed)
    };
}

// ── World → Screen projection ─────────────────────────────────────────────
// Unity Camera.WorldToScreenPoint called via native offset.
// Signature (ARM64): void WorldToScreen(Camera*, Vector3* world, Vector3* out, MethodInfo*)

using CameraWorldToScreenFn = void (*)(void* camera, Vector3* world, Vector3* out, void* methodInfo);
inline CameraWorldToScreenFn g_worldToScreen{nullptr};
inline void* g_mainCamera{nullptr};

inline bool worldToScreen(const Vector3& world, Vector2& screen_out) {
    if (!g_worldToScreen || !g_mainCamera) return false;
    Vector3 out{};
    g_worldToScreen(g_mainCamera, const_cast<Vector3*>(&world), &out, nullptr);
    auto s = screen();
    // Unity screen origin is bottom-left; flip Y for top-left UI coords
    if (out.z <= 0.f) return false;
    screen_out.x = out.x;
    screen_out.y = s.height - out.y;
    return true;
}

}  // namespace astra::esp
