// language: C++17, file: renderer/egl_hook.cpp, runtime: Android ARM64 NDK r25+
// EGL swap-buffers hook with ImGui initialization and frame submission.

#include "egl_hook.hpp"
#include "../features/visuals/esp_runtime.hpp"
#include "../ui/menu.hpp"
#include "../bypass/anticheat.hpp"

#include <android/log.h>
#include <dlfcn.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <link.h>
#include <sys/mman.h>
#include <pthread.h>
#include <unistd.h>
#include <atomic>
#include <cstring>
#include <cstdint>
#include <elf.h>

// ImGui headers
#include <imgui.h>
#include <backends/imgui_impl_opengl3.h>
#include <backends/imgui_impl_android.h>

#define LOG_TAG "Suraph_EGL"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO,  LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace astra::renderer {

// ── Types ────────────────────────────────────────────────────────────────

using EglSwapBuffersFn = EGLBoolean (*)(EGLDisplay, EGLSurface);
static EglSwapBuffersFn g_realSwapBuffers = nullptr;
static std::atomic<bool> g_imguiReady{false};
static std::atomic<bool> g_hookInstalled{false};

static EGLDisplay g_lastDisplay = EGL_NO_DISPLAY;
static EGLSurface g_lastSurface = EGL_NO_SURFACE;
static int g_surfaceW = 0;
static int g_surfaceH = 0;

// ── Surface size query ────────────────────────────────────────────────────

void querySurfaceSize(EGLDisplay display, EGLSurface surface,
                      int& widthOut, int& heightOut) {
    eglQuerySurface(display, surface, EGL_WIDTH,  &widthOut);
    eglQuerySurface(display, surface, EGL_HEIGHT, &heightOut);
}

// ── ImGui initialization ─────────────────────────────────────────────────

static bool initImGui(int w, int h) {
    LOGI("initImGui: %dx%d", w, h);
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();

    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(static_cast<float>(w), static_cast<float>(h));
    io.IniFilename = nullptr;  // no imgui.ini on disk
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;

    // Load a compact font at a readable size for a phone screen
    ImFontConfig fc;
    fc.SizePixels = 15.f;
    fc.OversampleH = 1;
    fc.OversampleV = 1;
    io.Fonts->AddFontDefault(&fc);
    io.Fonts->Build();

    // Install OpenGL ES 3 backend (no Android window — we drive input manually)
    ImGui_ImplOpenGL3_Init("#version 300 es");

    // Apply cyberpunk Suraph style
    ui::applyStyle();

    return true;
}

// ── Touch input forwarding ────────────────────────────────────────────────

void onTouch(int action, float x, float y, int64_t /*timestamp*/) {
    ImGuiIO& io = ImGui::GetIO();
    switch (action) {
        case 0:  // ACTION_DOWN
            io.AddMousePosEvent(x, y);
            io.AddMouseButtonEvent(0, true);
            ui::onTouchDown(x, y);
            break;
        case 1:  // ACTION_UP
            io.AddMousePosEvent(x, y);
            io.AddMouseButtonEvent(0, false);
            ui::onTouchUp(x, y);
            break;
        case 2:  // ACTION_MOVE
            io.AddMousePosEvent(x, y);
            ui::onTouchMove(x, y);
            break;
        default:
            break;
    }
}

// ── Per-frame render ──────────────────────────────────────────────────────

void onFrame(EGLDisplay display, EGLSurface surface) {
    // Surface size tracking
    int w = 0, h = 0;
    querySurfaceSize(display, surface, w, h);
    if (w <= 0 || h <= 0) return;

    if (!g_imguiReady.load(std::memory_order_acquire)) {
        if (!initImGui(w, h)) return;
        g_imguiReady.store(true, std::memory_order_release);
        g_surfaceW = w;
        g_surfaceH = h;
        // Notify ESP module of screen dimensions
        ::astra::esp::setScreen(static_cast<float>(w), static_cast<float>(h));
    }

    // Handle resize
    if (w != g_surfaceW || h != g_surfaceH) {
        g_surfaceW = w;
        g_surfaceH = h;
        ImGui::GetIO().DisplaySize = ImVec2(static_cast<float>(w), static_cast<float>(h));
        ::astra::esp::setScreen(static_cast<float>(w), static_cast<float>(h));
    }

    // Begin ImGui frame
    ImGui_ImplOpenGL3_NewFrame();
    ImGui::NewFrame();

    // Update ESP loop and draw menu
    ui::onFrame();

    // Render
    ImGui::Render();

    // Save & restore GL state so the game's own renderer is not disrupted
    GLint prevFBO = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFBO);
    GLint prevVAO = 0;
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prevVAO);
    GLint prevProg = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &prevProg);
    GLboolean prevBlend = glIsEnabled(GL_BLEND);
    GLboolean prevDepth = glIsEnabled(GL_DEPTH_TEST);
    GLboolean prevScissor = glIsEnabled(GL_SCISSOR_TEST);
    GLint prevBlendSrc = 0, prevBlendDst = 0;
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &prevBlendSrc);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &prevBlendDst);

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

    // Restore GL state
    glBindVertexArray(prevVAO);
    glUseProgram(prevProg);
    glBindFramebuffer(GL_FRAMEBUFFER, prevFBO);
    if (prevDepth)   glEnable(GL_DEPTH_TEST);   else glDisable(GL_DEPTH_TEST);
    if (prevScissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
    if (!prevBlend)  glDisable(GL_BLEND);
    glBlendFuncSeparate(prevBlendSrc, prevBlendDst, prevBlendSrc, prevBlendDst);
}

// ── eglSwapBuffers hook ───────────────────────────────────────────────────

static EGLBoolean hookedSwapBuffers(EGLDisplay display, EGLSurface surface) {
    g_lastDisplay = display;
    g_lastSurface = surface;

    onFrame(display, surface);

    return g_realSwapBuffers ? g_realSwapBuffers(display, surface)
                             : EGL_FALSE;
}

// PLT hook targeting libEGL.so's eglSwapBuffers
static bool pltHookEgl(const char* symbolName, void* hookFn, void** origFn) {
    struct HookCtx {
        const char* sym;
        void* hook;
        void** orig;
        bool done;
    } ctx{symbolName, hookFn, origFn, false};

    dl_iterate_phdr([](dl_phdr_info* info, size_t, void* userdata) -> int {
        auto* d = static_cast<HookCtx*>(userdata);
        if (!info->dlpi_name || !strstr(info->dlpi_name, "libEGL")) return 0;

        for (int pi = 0; pi < info->dlpi_phnum && !d->done; ++pi) {
            if (info->dlpi_phdr[pi].p_type != PT_DYNAMIC) continue;

            auto* dyn = reinterpret_cast<ElfW(Dyn)*>(info->dlpi_addr + info->dlpi_phdr[pi].p_vaddr);
            ElfW(Sym)*  symtab  = nullptr;
            const char* strtab  = nullptr;
            ElfW(Rela)* rela    = nullptr;
            std::size_t relasz  = 0;

            for (ElfW(Dyn)* dp = dyn; dp->d_tag != DT_NULL; ++dp) {
                switch (dp->d_tag) {
                    case DT_SYMTAB:  symtab = reinterpret_cast<ElfW(Sym)*>(dp->d_un.d_ptr); break;
                    case DT_STRTAB:  strtab = reinterpret_cast<const char*>(dp->d_un.d_ptr); break;
                    case DT_RELA:    rela   = reinterpret_cast<ElfW(Rela)*>(dp->d_un.d_ptr); break;
                    case DT_RELASZ:  relasz = dp->d_un.d_val; break;
                    default: break;
                }
            }
            if (!symtab || !strtab || !rela || !relasz) continue;

            std::size_t cnt = relasz / sizeof(ElfW(Rela));
            for (std::size_t ri = 0; ri < cnt && !d->done; ++ri) {
                ElfW(Rela)& rel = rela[ri];
                std::size_t sidx = ELF64_R_SYM(rel.r_info);
                const char* name = strtab + symtab[sidx].st_name;
                if (strcmp(name, d->sym) != 0) continue;

                void** got = reinterpret_cast<void**>(info->dlpi_addr + rel.r_offset);
                std::uintptr_t page = reinterpret_cast<std::uintptr_t>(got) & ~(getpagesize()-1);
                mprotect(reinterpret_cast<void*>(page), getpagesize(), PROT_READ | PROT_WRITE);
                if (d->orig) *d->orig = *got;
                *got = d->hook;
                mprotect(reinterpret_cast<void*>(page), getpagesize(), PROT_READ);
                d->done = true;
            }
        }
        return 0;
    }, &ctx);

    return ctx.done;
}

// Wait for libEGL to be loaded, then hook it.
static void* hookWaitThread(void*) {
    ac::maskThread("GLThread");
    for (int attempts = 0; attempts < 60; ++attempts) {
        void* egl = dlopen("libEGL.so", RTLD_NOW | RTLD_LOCAL);
        if (egl) {
            void* sym = dlsym(egl, "eglSwapBuffers");
            if (sym) {
                g_realSwapBuffers = reinterpret_cast<EglSwapBuffersFn>(sym);
                bool ok = pltHookEgl("eglSwapBuffers",
                                     reinterpret_cast<void*>(hookedSwapBuffers),
                                     reinterpret_cast<void**>(&g_realSwapBuffers));
                if (ok) {
                    LOGI("eglSwapBuffers hook installed");
                    g_hookInstalled.store(true, std::memory_order_release);
                    return nullptr;
                }
            }
            dlclose(egl);
        }
        usleep(500000);  // retry every 500ms
    }
    LOGE("eglSwapBuffers hook: libEGL not found after 30s");
    return nullptr;
}

bool installEglHook() {
    if (g_hookInstalled.load(std::memory_order_acquire)) return true;

    pthread_t tid;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_create(&tid, &attr, hookWaitThread, nullptr);
    pthread_attr_destroy(&attr);
    return true;
}

}  // namespace astra::renderer
