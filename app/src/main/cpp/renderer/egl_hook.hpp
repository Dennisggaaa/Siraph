#pragma once
// EGL swap-buffers hook: intercepts eglSwapBuffers to inject the ImGui
// render call every frame, on the game's own GL thread.

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <cstdint>

namespace astra::renderer {

// Install the eglSwapBuffers PLT hook.
// Must be called after the game has loaded libEGL (i.e. from JNI_OnLoad
// on a background thread that polls for libEGL to appear, or after a brief
// sleep at game load time).
bool installEglHook();

// Called from the hooked eglSwapBuffers every frame.
// Sets up the ImGui GL context if needed, calls the menu render, then
// submits the draw list.
void onFrame(EGLDisplay display, EGLSurface surface);

// Retrieve current surface dimensions.
void querySurfaceSize(EGLDisplay display, EGLSurface surface,
                      int& widthOut, int& heightOut);

// Touch event injection — called from the ANativeActivity / InputQueue
// callback installed by main.cpp.
void onTouch(int action, float x, float y, int64_t timestamp);

}  // namespace astra::renderer
