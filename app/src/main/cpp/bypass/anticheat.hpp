#pragma once
// Anti-cheat bypass module.
// Covers: /proc/self/maps hiding, thread name masking,
//         memory scanner evasion, dlopen hook for so concealment.

#include <cstdint>
#include <cstddef>
#include <stdbool.h>

namespace astra::ac {

// Call once from JNI_OnLoad, before any game code runs.
// Returns true when all bypass hooks are installed.
bool install(std::uintptr_t selfBase, const char* soName);

// Masks the calling thread's name so it doesn't appear as a suspicious
// thread to in-process scanners.
void maskThread(const char* fakeName = "UnityMain");

// Hides the .so entry from the in-memory linker link_map.
// After this call dlopen will still work (the handle is cached),
// but walking the link_map will not reveal suraph.so.
bool hideFromLinkMap(const char* soName);

// Patches the vma name in /proc/self/maps for the suraph.so region
// by remapping it anonymous. The code is still executable; only the
// /maps tag changes (from "suraph.so" → empty/anonymous).
bool anonymizeVma(std::uintptr_t base, std::size_t size);

// Hooks fopen("/proc/self/maps") and filters lines containing soName
// from the returned FILE stream.
bool hookMapsReader(const char* soName);

// Anti-debug: detects and breaks ptrace attachment.
// Runs on a background thread; on detection it restores the process
// rather than crashing (avoids telltale SIGABRT logs the anticheat monitors).
void startAntiDebugThread();

}  // namespace astra::ac
