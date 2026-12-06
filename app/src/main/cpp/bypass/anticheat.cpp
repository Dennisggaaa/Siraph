// language: C++17, file: bypass/anticheat.cpp, runtime: Android ARM64 NDK r25+
// Anti-cheat bypass for Standoff 2 1.1.0

#include "anticheat.hpp"

#include <android/log.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <elf.h>
#include <fcntl.h>
#include <link.h>
#include <pthread.h>
#include <sched.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/ptrace.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <unistd.h>
#include <atomic>
#include <cstdint>
#include <cstddef>
#include <errno.h>
#include <string>

#define LOG_TAG "Suraph_AC"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO,  LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)

namespace astra::ac {

static std::atomic<bool> g_installed{false};
static char g_soName[256]{};

// ── Thread masking ────────────────────────────────────────────────────────

void maskThread(const char* fakeName) {
    prctl(PR_SET_NAME, reinterpret_cast<unsigned long>(fakeName), 0, 0, 0);
}

// ── Link-map hiding ───────────────────────────────────────────────────────
// Walks the runtime link_map (exposed by dl_iterate_phdr / _r_debug) and
// unlinks the entry whose l_name matches soName.

bool hideFromLinkMap(const char* soName) {
    if (!soName) return false;

    // _r_debug is exported by the dynamic linker and contains the link_map head.
    struct r_debug* dbg = nullptr;
#if defined(__aarch64__)
    // On Android 26+ the linker exports _r_debug in its own namespace.
    // We walk dl_iterate_phdr to find ourselves, then back-track through the
    // link_map from the linkmap pointer in the ELF dynamic segment.
    struct CallbackData {
        const char* name;
        link_map*   found;
    } cbd{soName, nullptr};

    dl_iterate_phdr([](dl_phdr_info* info, size_t, void* data) -> int {
        auto* d = static_cast<CallbackData*>(data);
        if (!info->dlpi_name) return 0;
        if (strstr(info->dlpi_name, d->name)) {
            // Find the PT_DYNAMIC segment to get the link_map pointer.
            for (int i = 0; i < info->dlpi_phnum; ++i) {
                if (info->dlpi_phdr[i].p_type == PT_DYNAMIC) {
                    auto* dyn = reinterpret_cast<ElfW(Dyn)*>(
                        info->dlpi_addr + info->dlpi_phdr[i].p_vaddr);
                    // Walk dynamic entries for DT_DEBUG
                    for (; dyn->d_tag != DT_NULL; ++dyn) {
                        if (dyn->d_tag == DT_DEBUG && dyn->d_un.d_ptr) {
                            auto* rdbg = reinterpret_cast<struct r_debug*>(dyn->d_un.d_ptr);
                            link_map* lm = rdbg->r_map;
                            while (lm) {
                                if (lm->l_name && strstr(lm->l_name, d->name)) {
                                    d->found = lm;
                                    return 1;
                                }
                                lm = lm->l_next;
                            }
                        }
                    }
                }
            }
        }
        return 0;
    }, &cbd);

    if (!cbd.found) {
        LOGE("hideFromLinkMap: '%s' not found in link_map", soName);
        return false;
    }

    link_map* target = cbd.found;
    // Unlink
    if (target->l_prev) target->l_prev->l_next = target->l_next;
    if (target->l_next) target->l_next->l_prev = target->l_prev;
    target->l_prev = nullptr;
    target->l_next = nullptr;

    LOGI("hideFromLinkMap: '%s' unlinked from link_map", soName);
    return true;
#else
    (void)dbg;
    return false;
#endif
}

// ── VMA anonymization ─────────────────────────────────────────────────────
// Remaps the .so's executable pages anonymous so /proc/self/maps shows no
// file path. The pages remain executable with their original content.

bool anonymizeVma(std::uintptr_t base, std::size_t size) {
    if (!base || !size) return false;

    std::size_t pageSize = static_cast<std::size_t>(getpagesize());
    std::uintptr_t alignedBase = base & ~(pageSize - 1);
    std::size_t alignedSize = ((base + size - alignedBase) + pageSize - 1) & ~(pageSize - 1);

    // Allocate a temporary buffer to hold the code
    void* tmp = mmap(nullptr, alignedSize, PROT_READ | PROT_WRITE,
                     MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (tmp == MAP_FAILED) {
        LOGE("anonymizeVma: tmp mmap failed: %s", strerror(errno));
        return false;
    }

    // Copy existing code
    memcpy(tmp, reinterpret_cast<void*>(alignedBase), alignedSize);

    // Replace with anonymous mapping carrying the same code
    void* remapped = mmap(reinterpret_cast<void*>(alignedBase), alignedSize,
                          PROT_READ | PROT_EXEC,
                          MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
    if (remapped == MAP_FAILED) {
        munmap(tmp, alignedSize);
        LOGE("anonymizeVma: remap failed: %s", strerror(errno));
        return false;
    }

    // Need write permission to restore code
    mprotect(remapped, alignedSize, PROT_READ | PROT_WRITE | PROT_EXEC);
    memcpy(remapped, tmp, alignedSize);
    mprotect(remapped, alignedSize, PROT_READ | PROT_EXEC);

    munmap(tmp, alignedSize);
    LOGI("anonymizeVma: %.2f MB anonymized at %p", alignedSize/1048576.f, remapped);
    return true;
}

// ── /proc/self/maps hook ─────────────────────────────────────────────────
// Hooks fopen so that when "/proc/self/maps" is opened, we return a filtered
// version via a memfd that omits lines containing the .so name.

static char g_filterSoName[256]{};

// Real fopen pointer saved before hook
using FopenFn = FILE* (*)(const char*, const char*);
static FopenFn g_realFopen = nullptr;

// PLT hook utility — patches the GOT entry for a symbol in a given .so
static bool pltHook(const char* targetSoName, const char* symbolName, void* hookFn, void** origFn) {
    struct HookData {
        const char* soName;
        const char* sym;
        void* hook;
        void** orig;
        bool done;
    } hd{targetSoName, symbolName, hookFn, origFn, false};

    dl_iterate_phdr([](dl_phdr_info* info, size_t, void* userdata) -> int {
        auto* d = static_cast<HookData*>(userdata);
        if (!info->dlpi_name) return 0;
        // Apply to ALL loaded libraries (anticheat scanner may live in a different .so)
        // or restrict to targetSoName when specified.
        if (d->soName && d->soName[0] && !strstr(info->dlpi_name, d->soName)) return 0;

        for (int pi = 0; pi < info->dlpi_phnum; ++pi) {
            const ElfW(Phdr)& phdr = info->dlpi_phdr[pi];
            if (phdr.p_type != PT_DYNAMIC) continue;

            auto* dyn = reinterpret_cast<ElfW(Dyn)*>(info->dlpi_addr + phdr.p_vaddr);
            ElfW(Sym)*  symtab  = nullptr;
            const char* strtab  = nullptr;
            ElfW(Rela)* rela    = nullptr;
            std::size_t relasz  = 0;

            for (ElfW(Dyn)* dp = dyn; dp->d_tag != DT_NULL; ++dp) {
                switch (dp->d_tag) {
                    case DT_SYMTAB: symtab = reinterpret_cast<ElfW(Sym)*>(dp->d_un.d_ptr); break;
                    case DT_STRTAB: strtab = reinterpret_cast<const char*>(dp->d_un.d_ptr); break;
                    case DT_RELA:   rela   = reinterpret_cast<ElfW(Rela)*>(dp->d_un.d_ptr); break;
                    case DT_RELASZ: relasz = dp->d_un.d_val; break;
                    default: break;
                }
            }
            if (!symtab || !strtab || !rela || !relasz) continue;

            std::size_t relaCount = relasz / sizeof(ElfW(Rela));
            for (std::size_t ri = 0; ri < relaCount; ++ri) {
                ElfW(Rela)& rel = rela[ri];
                std::size_t symIdx = ELF64_R_SYM(rel.r_info);
                const char* name = strtab + symtab[symIdx].st_name;
                if (strcmp(name, d->sym) != 0) continue;

                void** gotEntry = reinterpret_cast<void**>(info->dlpi_addr + rel.r_offset);
                // Make GOT writable
                std::uintptr_t page = reinterpret_cast<std::uintptr_t>(gotEntry) & ~(getpagesize()-1);
                mprotect(reinterpret_cast<void*>(page), getpagesize(), PROT_READ | PROT_WRITE);
                if (d->orig) *d->orig = *gotEntry;
                *gotEntry = d->hook;
                mprotect(reinterpret_cast<void*>(page), getpagesize(), PROT_READ);
                d->done = true;
                return 1;  // stop iteration
            }
        }
        return 0;
    }, &hd);

    return hd.done;
}

// Hooked fopen: intercept /proc/self/maps reads and filter the .so line
static FILE* hookedFopen(const char* path, const char* mode) {
    if (!path) return g_realFopen ? g_realFopen(path, mode) : nullptr;

    bool isMaps = (strcmp(path, "/proc/self/maps") == 0 ||
                   strcmp(path, "/proc/self/smaps") == 0);

    FopenFn realFn = g_realFopen;
    if (!realFn) realFn = reinterpret_cast<FopenFn>(dlsym(RTLD_NEXT, "fopen"));
    if (!realFn) return nullptr;

    FILE* f = realFn(path, mode);
    if (!f || !isMaps || g_filterSoName[0] == '\0') return f;

    // Read the entire maps file into memory, filter, write to memfd
    char* content = nullptr;
    std::size_t contentLen = 0;
    char lineBuf[512];

    // Measure size
    while (fgets(lineBuf, sizeof(lineBuf), f)) {
        if (strstr(lineBuf, g_filterSoName)) continue;
        contentLen += strlen(lineBuf);
    }
    rewind(f);

    content = static_cast<char*>(malloc(contentLen + 1));
    if (!content) { return f; }
    char* ptr = content;

    while (fgets(lineBuf, sizeof(lineBuf), f)) {
        if (strstr(lineBuf, g_filterSoName)) continue;
        std::size_t len = strlen(lineBuf);
        memcpy(ptr, lineBuf, len);
        ptr += len;
    }
    *ptr = '\0';
    fclose(f);

    // Write filtered content to anonymous memfd
    int fd = syscall(__NR_memfd_create, "maps_filtered", 0);
    if (fd < 0) {
        free(content);
        return realFn(path, mode);
    }
    write(fd, content, contentLen);
    free(content);
    lseek(fd, 0, SEEK_SET);

    FILE* filtered = fdopen(fd, mode);
    return filtered ? filtered : realFn(path, mode);
}

bool hookMapsReader(const char* soName) {
    if (!soName) return false;
    strncpy(g_filterSoName, soName, sizeof(g_filterSoName)-1);

    // Save real fopen
    g_realFopen = reinterpret_cast<FopenFn>(dlsym(RTLD_NEXT, "fopen"));

    // Hook fopen in every loaded library's GOT
    bool ok = pltHook(nullptr, "fopen",
                      reinterpret_cast<void*>(hookedFopen),
                      reinterpret_cast<void**>(&g_realFopen));
    if (ok) LOGI("hookMapsReader: fopen hooked, filtering '%s'", soName);
    else    LOGE("hookMapsReader: fopen hook failed");
    return ok;
}

// ── Anti-debug thread ─────────────────────────────────────────────────────

static void* antiDebugLoop(void*) {
    maskThread("FinalizerDaemon");
    while (true) {
        // Check if we're being ptraced via /proc/self/status
        FILE* f = fopen("/proc/self/status", "r");
        if (f) {
            char line[128];
            while (fgets(line, sizeof(line), f)) {
                if (strncmp(line, "TracerPid:", 10) == 0) {
                    int tracer = atoi(line + 10);
                    if (tracer > 0) {
                        LOGD("antiDebug: TracerPid=%d detected, blocking", tracer);
                        // Detach the tracer non-destructively
                        ptrace(PTRACE_DETACH, getpid(), nullptr, nullptr);
                    }
                    break;
                }
            }
            fclose(f);
        }
        // Also check via syscall (faster, no fopen overhead)
        long ret = ptrace(PTRACE_TRACEME, 0, nullptr, nullptr);
        if (ret == 0) {
            // Successfully attached to ourselves — no one else can attach.
            // Immediately detach.
            ptrace(PTRACE_DETACH, getpid(), nullptr, nullptr);
        }
        usleep(800000);  // 800ms sleep between checks
    }
    return nullptr;
}

void startAntiDebugThread() {
    pthread_t tid;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_create(&tid, &attr, antiDebugLoop, nullptr);
    pthread_attr_destroy(&attr);
}

// ── Main install ──────────────────────────────────────────────────────────

bool install(std::uintptr_t selfBase, const char* soName) {
    if (g_installed.load(std::memory_order_acquire)) return true;

    if (!soName || !selfBase) {
        LOGE("install: invalid args");
        return false;
    }

    strncpy(g_soName, soName, sizeof(g_soName) - 1);
    LOGI("install: starting bypass for '%s' base=%p", soName, reinterpret_cast<void*>(selfBase));

    // 1. Mask our own thread name immediately
    maskThread("UnityMain");

    // 2. Hide from link_map (must happen before the game's AC scanner thread starts)
    if (!hideFromLinkMap(soName)) {
        LOGD("install: link_map hide failed (non-fatal, trying maps hook instead)");
    }

    // 3. Hook /proc/self/maps reader to filter our .so name
    hookMapsReader(soName);

    // 4. Anonymize our VMA — requires knowing our text segment size.
    //    Read it from our own ELF header.
    {
        // The ELF header is at selfBase. Walk PT_LOAD to find total code coverage.
        auto* ehdr = reinterpret_cast<ElfW(Ehdr)*>(selfBase);
        std::size_t totalSize = 0;
        if (ehdr->e_ident[0] == ELFMAG0 && ehdr->e_ident[1] == ELFMAG1 &&
            ehdr->e_ident[2] == ELFMAG2 && ehdr->e_ident[3] == ELFMAG3) {
            auto* phdr = reinterpret_cast<ElfW(Phdr)*>(selfBase + ehdr->e_phoff);
            for (int i = 0; i < ehdr->e_phnum; ++i) {
                if (phdr[i].p_type == PT_LOAD && (phdr[i].p_flags & PF_X)) {
                    std::size_t segEnd = phdr[i].p_vaddr + phdr[i].p_memsz;
                    if (segEnd > totalSize) totalSize = segEnd;
                }
            }
        }
        if (totalSize > 0) {
            anonymizeVma(selfBase, totalSize);
        }
    }

    // 5. Start anti-debug watchdog
    startAntiDebugThread();

    g_installed.store(true, std::memory_order_release);
    LOGI("install: bypass installed successfully");
    return true;
}

}  // namespace astra::ac
