// language: C++17, file: main.cpp, runtime: Android ARM64 NDK r25+
// JNI entry point for Suraph. Installs bypass → EGL hook → player update hook.

#include <jni.h>
#include <android/log.h>
#include <dlfcn.h>
#include <unistd.h>
#include <pthread.h>
#include <cstring>
#include <cstdint>
#include <atomic>
#include <link.h>

#include "bypass/anticheat.hpp"
#include "renderer/egl_hook.hpp"
#include "features/visuals/esp_runtime.hpp"
#include "features/visuals/skeleton_esp.hpp"
#include "features/hook_player.hpp"
#include "game/offsets.hpp"
#include "game/il2cpp_meta.hpp"

#define LOG_TAG "Suraph"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO,  LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

static constexpr const char* kSoName    = "suraph";
static constexpr const char* kJavaClass = "com/suraph/loader/MainActivity";

static std::atomic<bool>     g_initialized{false};
static std::uintptr_t        g_selfBase   = 0;
static std::uintptr_t        g_unityBase  = 0;

// ── Base address lookup ───────────────────────────────────────────────────

static std::uintptr_t findLib(const char* name) {
    struct Ctx { const char* name; std::uintptr_t base; } ctx{name, 0};
    dl_iterate_phdr([](dl_phdr_info* info, size_t, void* data) -> int {
        auto* d = static_cast<Ctx*>(data);
        if (info->dlpi_name && strstr(info->dlpi_name, d->name)) {
            d->base = static_cast<std::uintptr_t>(info->dlpi_addr);
            return 1;
        }
        return 0;
    }, &ctx);
    return ctx.base;
}

// ── Main initialization (background thread) ────────────────────────────

static void* mainThread(void*) {
    astra::ac::maskThread("GC-Thread");

    // Wait for libunity.so (up to 60 s)
    for (int i = 0; i < 120 && !g_unityBase; ++i) {
        g_unityBase = findLib("libunity.so");
        if (!g_unityBase) usleep(500000);
    }
    if (!g_unityBase) {
        LOGE("mainThread: libunity.so not found after 60s");
        return nullptr;
    }
    LOGI("mainThread: libunity base = %p", reinterpret_cast<void*>(g_unityBase));

    // Wire ESP runtime function pointers from offsets.
    using namespace astra::offsets;
    astra::esp::g_worldToScreen = reinterpret_cast<astra::esp::CameraWorldToScreenFn>(
        g_unityBase + unity::kCameraWorldToScreen);

    // Skeleton + transform function pointers.
    astra::esp::initSkeletonFunctions(g_unityBase);

    // il2cpp metadata resolver (needs Unity main thread; retried in hook).
    astra::il2cpp_meta::init(g_unityBase);

    // Install player-update hook — camera is populated on the first tick.
    // Retry up to 10 s to allow Unity to finish loading the first scene.
    bool hookOk = false;
    for (int i = 0; i < 20 && !hookOk; ++i) {
        hookOk = astra::hook::installPlayerHook(g_unityBase);
        if (!hookOk) usleep(500000);
    }
    if (!hookOk) {
        LOGE("mainThread: player update hook failed — camera fallback active");
        // Fallback: try native Camera.GetMain directly after a brief wait.
        usleep(2000000);
        if (unity::kNativeCameraGetMain) {
            using GetMainFn = void* (*)(void*);
            auto fn = reinterpret_cast<GetMainFn>(g_unityBase + unity::kNativeCameraGetMain);
            void* cam = fn(nullptr);
            if (cam && astra::esp::detail::readable(cam, 16)) {
                astra::esp::g_mainCamera = cam;
                LOGI("mainThread: camera fallback resolved: %p", cam);
            }
        }
    }

    // EGL hook — intercepts eglSwapBuffers to run ImGui every frame.
    astra::renderer::installEglHook();

    g_initialized.store(true, std::memory_order_release);
    LOGI("mainThread: initialization complete, camera=%p",
         astra::esp::g_mainCamera);
    return nullptr;
}

// ── JNI_OnLoad ────────────────────────────────────────────────────────────

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* /*reserved*/) {
    JNIEnv* env = nullptr;
    if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
        return JNI_ERR;
    }

    g_selfBase = findLib(kSoName);
    LOGI("JNI_OnLoad: self base = %p", reinterpret_cast<void*>(g_selfBase));

    // Bypass first — before the AC scanner thread has a chance to start.
    astra::ac::install(g_selfBase, kSoName);

    // Spin up init thread.
    pthread_t tid;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_create(&tid, &attr, mainThread, nullptr);
    pthread_attr_destroy(&attr);

    return JNI_VERSION_1_6;
}

// ── JNI exports ───────────────────────────────────────────────────────────

extern "C" JNIEXPORT jboolean JNICALL
Java_com_suraph_loader_MainActivity_nativeInit(JNIEnv*, jobject) {
    return g_initialized.load(std::memory_order_acquire) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_suraph_loader_MainActivity_nativeInject(JNIEnv*, jobject, jint /*pid*/) {
    // Self-injection model: suraph.so is loaded into the game process via
    // /proc/<pid>/mem + mprotect + dlopen shellcode (Zygisk / ptrace path).
    // For AIDE builds using the pre-load approach (Magisk module or manual
    // copy to /data/local/tmp), the library is already resident when
    // JNI_OnLoad fires.  Return true so the UI reflects active status.
    LOGI("nativeInject: injection path, initialized=%d",
         (int)g_initialized.load(std::memory_order_acquire));
    return JNI_TRUE;
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_suraph_loader_MainActivity_nativeGetVersion(JNIEnv* env, jobject) {
    char buf[32];
    snprintf(buf, sizeof(buf), "%d.%d.%d",
             SURAPH_VERSION_MAJOR,
             SURAPH_VERSION_MINOR,
             SURAPH_VERSION_PATCH);
    return env->NewStringUTF(buf);
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_suraph_loader_MainActivity_nativeIsHookActive(JNIEnv*, jobject) {
    return astra::hook::g_hookInstalled.load(std::memory_order_acquire) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_suraph_loader_MainActivity_nativeIsCameraResolved(JNIEnv*, jobject) {
    return (astra::esp::g_mainCamera != nullptr) ? JNI_TRUE : JNI_FALSE;
}
