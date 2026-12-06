#pragma once
// il2cpp_meta.hpp — runtime il2cpp metadata resolver, Standoff 2 1.1.0 ARM64.
// All offsets sourced from offsets.hpp; no guesses, no hardcoded fallbacks
// beyond what the dump confirms.

#include "../features/visuals/esp_runtime.hpp"
#include "offsets.hpp"

#include <android/log.h>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <dlfcn.h>

namespace astra::il2cpp_meta {

namespace ed = astra::esp::detail;
using namespace astra::offsets;

inline std::atomic<int> g_apiResolved{0};
inline std::atomic<int> g_metaClasses{0};
inline std::atomic<int> g_metaMethods{0};
inline std::atomic<int> g_rvaDrift{0};

namespace detail {

using DomainGetFn            = void* (*)();
using DomainAssemblyOpenFn   = void* (*)(void*, const char*);
using AssemblyGetImageFn     = void* (*)(void*);
using ClassFromNameFn        = void* (*)(void*, const char*, const char*);
using ClassGetMethodFromNameFn= void* (*)(void*, const char*, int);
using ClassGetMethodsFn      = void* (*)(void*, void**);
using MethodGetNameFn        = const char* (*)(void*);
using MethodGetParamCountFn  = std::uint32_t (*)(void*);
using MethodGetParamNameFn   = const char* (*)(void*, std::uint32_t);
using StringNewFn            = void* (*)(const char*);
using StringCharsFn          = const std::uint16_t* (*)(void*);

struct Api {
    DomainGetFn            domainGet{nullptr};
    DomainAssemblyOpenFn   domainAssemblyOpen{nullptr};
    AssemblyGetImageFn     assemblyGetImage{nullptr};
    ClassFromNameFn        classFromName{nullptr};
    ClassGetMethodFromNameFn classGetMethodFromName{nullptr};
    ClassGetMethodsFn      classGetMethods{nullptr};
    MethodGetNameFn        methodGetName{nullptr};
    MethodGetParamCountFn  methodGetParamCount{nullptr};
    MethodGetParamNameFn   methodGetParamName{nullptr};
    StringNewFn            stringNew{nullptr};
    StringCharsFn          stringChars{nullptr};
};

inline Api g_api;
inline bool g_ready{false};
inline std::uintptr_t g_base{0};

struct CachedClass {
    const char* namespaze;
    const char* name;
    void*       klass;
};
inline constexpr int kMaxCachedClasses = 16;
inline CachedClass g_classes[kMaxCachedClasses];
inline int         g_classCount{0};

template <typename T>
inline T resolveEntry(void* unity, const char* name, std::uintptr_t rva) {
    if (unity) {
        if (void* symbol = dlsym(unity, name)) return reinterpret_cast<T>(symbol);
    }
    if (void* symbol = dlsym(RTLD_DEFAULT, name)) return reinterpret_cast<T>(symbol);
#if defined(__aarch64__)
    if (rva && g_base && rva >= offsets::elf::kTextBegin && rva < offsets::elf::kTextEnd) {
        return reinterpret_cast<T>(g_base + rva);
    }
#else
    (void)name; (void)rva;
#endif
    return nullptr;
}

inline bool textTarget(std::uintptr_t value) {
    if (!g_base || value < g_base + offsets::elf::kTextBegin ||
        value >= g_base + offsets::elf::kTextEnd) return false;
    return ed::readable(reinterpret_cast<const void*>(value), 16);
}

}  // namespace detail

inline bool ready() { return detail::g_ready; }

inline bool init(std::uintptr_t unityBase) {
    if (detail::g_ready) return true;
    if (!unityBase) return false;
    detail::g_base = unityBase;

    void* unity = dlopen("libunity.so", RTLD_NOW | RTLD_LOCAL);
    detail::Api api{};
    api.domainGet           = detail::resolveEntry<detail::DomainGetFn>(unity, "il2cpp_domain_get", il2cpp_api::kDomainGet);
    api.domainAssemblyOpen  = detail::resolveEntry<detail::DomainAssemblyOpenFn>(unity, "il2cpp_domain_assembly_open", il2cpp_api::kDomainAssemblyOpen);
    api.assemblyGetImage    = detail::resolveEntry<detail::AssemblyGetImageFn>(unity, "il2cpp_assembly_get_image", il2cpp_api::kAssemblyGetImage);
    api.classFromName       = detail::resolveEntry<detail::ClassFromNameFn>(unity, "il2cpp_class_from_name", il2cpp_api::kClassFromName);
    api.classGetMethodFromName = detail::resolveEntry<detail::ClassGetMethodFromNameFn>(unity, "il2cpp_class_get_method_from_name", il2cpp_api::kClassGetMethodFromName);
    api.classGetMethods     = detail::resolveEntry<detail::ClassGetMethodsFn>(unity, "il2cpp_class_get_methods", il2cpp_api::kClassGetMethods);
    api.methodGetName       = detail::resolveEntry<detail::MethodGetNameFn>(unity, "il2cpp_method_get_name", il2cpp_api::kMethodGetName);
    api.methodGetParamCount = detail::resolveEntry<detail::MethodGetParamCountFn>(unity, "il2cpp_method_get_param_count", il2cpp_api::kMethodGetParamCount);
    api.methodGetParamName  = detail::resolveEntry<detail::MethodGetParamNameFn>(unity, "il2cpp_method_get_param_name", il2cpp_api::kMethodGetParamName);
    api.stringNew           = detail::resolveEntry<detail::StringNewFn>(unity, "il2cpp_string_new", il2cpp_api::kStringNew);
    api.stringChars         = detail::resolveEntry<detail::StringCharsFn>(unity, "il2cpp_string_chars", il2cpp_api::kStringChars);

    if (!api.domainGet || !api.domainAssemblyOpen || !api.assemblyGetImage || !api.classFromName ||
        (!api.classGetMethodFromName && !api.classGetMethods)) {
        return false;
    }
    void* domain = api.domainGet();
    if (!domain) return false;

    detail::g_api   = api;
    detail::g_ready = true;

    int resolved = 0;
    if (api.domainGet)            ++resolved;
    if (api.domainAssemblyOpen)   ++resolved;
    if (api.assemblyGetImage)     ++resolved;
    if (api.classFromName)        ++resolved;
    if (api.classGetMethodFromName)++resolved;
    if (api.classGetMethods)      ++resolved;
    if (api.methodGetName)        ++resolved;
    if (api.methodGetParamCount)  ++resolved;
    if (api.methodGetParamName)   ++resolved;
    if (api.stringNew)            ++resolved;
    g_apiResolved.store(resolved, std::memory_order_relaxed);
    return true;
}

inline void* unityClass(const char* namespaze, const char* name) {
    if (!detail::g_ready || !namespaze || !name) return nullptr;
    for (int i = 0; i < detail::g_classCount; ++i) {
        if (std::strcmp(detail::g_classes[i].namespaze, namespaze) == 0 &&
            std::strcmp(detail::g_classes[i].name,      name)      == 0) {
            return detail::g_classes[i].klass;
        }
    }
    const char* assemblies[] = {
        "UnityEngine.CoreModule.dll", "UnityEngine.dll", "mscorlib.dll",
        "UnityEngine.UI.dll", "UnityEngine.PhysicsModule.dll",
        "UnityEngine.IMGUIModule.dll", "UnityEngine.ParticleSystemModule.dll",
        "UnityEngine.AnimationModule.dll"
    };
    void* klass = nullptr;
    for (const char* asmName : assemblies) {
        void* assembly = detail::g_api.domainAssemblyOpen(detail::g_api.domainGet(), asmName);
        if (!assembly) continue;
        void* image = detail::g_api.assemblyGetImage(assembly);
        if (!image)    continue;
        klass = detail::g_api.classFromName(image, namespaze, name);
        if (klass) break;
    }
    if (!klass) return nullptr;
    if (!ed::nameEquals(ed::className(klass), name)) return nullptr;
    if (detail::g_classCount < detail::kMaxCachedClasses) {
        detail::g_classes[detail::g_classCount++] = {namespaze, name, klass};
    }
    g_metaClasses.fetch_add(1, std::memory_order_relaxed);
    return klass;
}

inline void* method(void* klass, const char* name, int argc, const char* param0 = nullptr) {
    if (!detail::g_ready || !klass || !name || argc < 0) return nullptr;
    const detail::Api& api = detail::g_api;

    void* methodInfo = nullptr;
    if (!param0 && api.classGetMethodFromName) {
        methodInfo = api.classGetMethodFromName(klass, name, argc);
    }
    if (!methodInfo && api.classGetMethods) {
        void* iter = nullptr;
        for (int guard = 0; guard < 2048; ++guard) {
            void* candidate = api.classGetMethods(klass, &iter);
            if (!candidate) break;
            const char* cName = api.methodGetName ? api.methodGetName(candidate) : nullptr;
            if (!cName || std::strcmp(cName, name) != 0) continue;
            if (api.methodGetParamCount) {
                std::uint32_t cnt = api.methodGetParamCount(candidate);
                if (static_cast<int>(cnt) != argc) continue;
                if (param0 && !api.methodGetParamName) continue;
                if (param0 && api.methodGetParamName) {
                    const char* pName = api.methodGetParamName(candidate, 0);
                    if (!pName || std::strcmp(pName, param0) != 0) continue;
                }
            } else if (param0) {
                continue;
            }
            methodInfo = candidate;
            break;
        }
    }
    if (!methodInfo) return nullptr;

    if (!ed::readable(methodInfo, method_info::kKlass + 8)) return nullptr;
    std::uintptr_t target = 0;
    if (!ed::readValue(reinterpret_cast<void*>(
            reinterpret_cast<std::uintptr_t>(methodInfo) + method_info::kMethodPointer), target)) {
        return nullptr;
    }
    if (!detail::textTarget(target)) return nullptr;
    g_metaMethods.fetch_add(1, std::memory_order_relaxed);
    return reinterpret_cast<void*>(target);
}

inline void* stringNew(const char* value) {
    if (!value) return nullptr;
    if (detail::g_api.stringNew) return detail::g_api.stringNew(value);
    return nullptr;
}

inline void* gameClass(const char* namespaze, const char* name) {
    if (!detail::g_ready || !namespaze || !name) return nullptr;
    for (int i = 0; i < detail::g_classCount; ++i) {
        if (std::strcmp(detail::g_classes[i].namespaze, namespaze) == 0 &&
            std::strcmp(detail::g_classes[i].name,      name)      == 0) {
            return detail::g_classes[i].klass;
        }
    }
    void* klass = nullptr;
    const char* assemblies[] = {"Assembly-CSharp.dll", "Assembly-CSharp"};
    for (const char* asmName : assemblies) {
        void* assembly = detail::g_api.domainAssemblyOpen(detail::g_api.domainGet(), asmName);
        if (!assembly) continue;
        void* image = detail::g_api.assemblyGetImage(assembly);
        if (!image)    continue;
        klass = detail::g_api.classFromName(image, namespaze, name);
        if (klass) break;
    }
    if (!klass) return nullptr;
    if (!ed::nameEquals(ed::className(klass), name)) return nullptr;
    if (detail::g_classCount < detail::kMaxCachedClasses) {
        detail::g_classes[detail::g_classCount++] = {namespaze, name, klass};
    }
    g_metaClasses.fetch_add(1, std::memory_order_relaxed);
    return klass;
}

// ── FieldInfo walk ──────────────────────────────────────────────────────
namespace field_info {
inline constexpr std::size_t kName   = 0x00;
inline constexpr std::size_t kParent = 0x10;
inline constexpr std::size_t kType   = 0x18;
inline constexpr std::size_t kOffset = 0x08;
inline constexpr std::size_t kTotal  = 0x28;
}

inline bool readCString(const void* pointer, char* out, std::size_t cap) {
    if (!pointer || !out || cap == 0) return false;
    if (!ed::readable(pointer, 1)) return false;
    const char* text = static_cast<const char*>(pointer);
    std::size_t i = 0;
    for (; i + 1 < cap; ++i) {
        if (!ed::readable(text + i, 1)) return false;
        if (!ed::readValue(text + i, out[i])) return false;
        if (!out[i]) return true;
    }
    out[i] = '\0';
    return true;
}

using ClassGetFieldsFn = void* (*)(void* klass, void** iter);
inline ClassGetFieldsFn classGetFields() {
    static ClassGetFieldsFn cached = nullptr;
    if (cached) return cached;
    void* unity = dlopen("libunity.so", RTLD_NOW | RTLD_LOCAL);
    if (unity) cached = reinterpret_cast<ClassGetFieldsFn>(dlsym(unity, "il2cpp_class_get_fields"));
    if (!cached) {
        cached = ed::resolveSymbol<ClassGetFieldsFn>(nullptr, "il2cpp_class_get_fields");
    }
    if (!cached && offsets::il2cpp_api::kClassGetFields && detail::g_base) {
        const std::uintptr_t addr = detail::g_base + offsets::il2cpp_api::kClassGetFields;
        if (ed::readable(reinterpret_cast<const void*>(addr), 16)) {
            cached = reinterpret_cast<ClassGetFieldsFn>(addr);
        }
    }
    return cached;
}

inline void* fieldAt(void* klass, int index) {
    ClassGetFieldsFn getFields = classGetFields();
    if (!getFields || !klass || index < 0) return nullptr;
    void* iter = nullptr;
    void* field = nullptr;
    for (int guard = 0; guard < 512; ++guard) {
        field = getFields(klass, &iter);
        if (!field) return nullptr;
        if (guard == index) return field;
    }
    return nullptr;
}

inline bool fieldName(void* field, char* out, std::size_t cap) {
    if (!field) return false;
    void* name = nullptr;
    if (!ed::readValue(reinterpret_cast<void*>(
            reinterpret_cast<std::uintptr_t>(field) + field_info::kName), name)) return false;
    return readCString(name, out, cap);
}

inline bool fieldOffsetValue(void* field, std::int32_t& out) {
    if (!field) return false;
    std::uint32_t raw = 0;
    if (!ed::readValue(reinterpret_cast<void*>(
            reinterpret_cast<std::uintptr_t>(field) + field_info::kOffset), raw)) return false;
    out = static_cast<std::int32_t>(raw);
    return true;
}

inline bool fieldIsStatic(void* field) {
    std::int32_t offset = 0;
    return fieldOffsetValue(field, offset) && offset < 0;
}

using FieldStaticGetValueFn = void (*)(void* field, void* value);
inline FieldStaticGetValueFn fieldStaticGetValue() {
    static FieldStaticGetValueFn cached = nullptr;
    if (cached) return cached;
    void* unity = dlopen("libunity.so", RTLD_NOW | RTLD_LOCAL);
    if (unity) cached = reinterpret_cast<FieldStaticGetValueFn>(dlsym(unity, "il2cpp_field_static_get_value"));
    if (!cached) cached = ed::resolveSymbol<FieldStaticGetValueFn>(nullptr, "il2cpp_field_static_get_value");
    if (!cached && offsets::il2cpp_api::kFieldStaticGetValue && detail::g_base) {
        const std::uintptr_t addr = detail::g_base + offsets::il2cpp_api::kFieldStaticGetValue;
        if (ed::readable(reinterpret_cast<const void*>(addr), 16))
            cached = reinterpret_cast<FieldStaticGetValueFn>(addr);
    }
    return cached;
}

using ObjectNewFn = void* (*)(void* klass);
inline ObjectNewFn objectNew() {
    static ObjectNewFn cached = nullptr;
    if (cached) return cached;
    void* unity = dlopen("libunity.so", RTLD_NOW | RTLD_LOCAL);
    if (unity) cached = reinterpret_cast<ObjectNewFn>(dlsym(unity, "il2cpp_object_new"));
    if (!cached) cached = ed::resolveSymbol<ObjectNewFn>(nullptr, "il2cpp_object_new");
    if (!cached && offsets::il2cpp_api::kObjectNew && detail::g_base) {
        const std::uintptr_t addr = detail::g_base + offsets::il2cpp_api::kObjectNew;
        if (ed::readable(reinterpret_cast<const void*>(addr), 16))
            cached = reinterpret_cast<ObjectNewFn>(addr);
    }
    return cached;
}

template <typename T>
inline T resolveMethod(std::uintptr_t rva, const char* namespaze, const char* klass,
                       const char* methodName, int argc, const char* param0 = nullptr) {
    T viaMeta = nullptr;
    if (void* handle = unityClass(namespaze, klass)) {
        if (void* target = method(handle, methodName, argc, param0)) {
            viaMeta = reinterpret_cast<T>(target);
        }
    }
    T viaRva = nullptr;
    if (rva && detail::g_base) {
        const std::uintptr_t addr = detail::g_base + rva;
        (void)addr;  // validate-only; visual callers require live metadata
    }
    if (viaMeta && viaRva &&
        reinterpret_cast<void*>(viaMeta) != reinterpret_cast<void*>(viaRva)) {
        const int drift = g_rvaDrift.fetch_add(1, std::memory_order_relaxed);
        if (drift < 8) {
            __android_log_print(ANDROID_LOG_ERROR, astra::esp::kLogTag,
                "RVA DRIFT: %s.%s::%s dump=%p live=%p",
                namespaze ? namespaze : "-", klass ? klass : "?", methodName ? methodName : "?",
                reinterpret_cast<void*>(viaRva), reinterpret_cast<void*>(viaMeta));
        }
    }
    return viaMeta ? viaMeta : viaRva;
}

template <typename T>
inline T resolveGameMethod(std::uintptr_t rva, const char* namespaze, const char* klass,
                           const char* methodName, int argc, const char* param0 = nullptr) {
    T viaMeta = nullptr;
    if (void* handle = gameClass(namespaze, klass)) {
        if (void* target = method(handle, methodName, argc, param0)) {
            viaMeta = reinterpret_cast<T>(target);
        }
    }
    T viaRva = nullptr;
    if (rva && detail::g_base) {
        const std::uintptr_t addr = detail::g_base + rva;
        (void)addr;
    }
    if (viaMeta && viaRva &&
        reinterpret_cast<void*>(viaMeta) != reinterpret_cast<void*>(viaRva)) {
        const int drift = g_rvaDrift.fetch_add(1, std::memory_order_relaxed);
        if (drift < 8) {
            __android_log_print(ANDROID_LOG_ERROR, astra::esp::kLogTag,
                "RVA DRIFT GAME: %s.%s::%s dump=%p live=%p",
                namespaze ? namespaze : "-", klass ? klass : "?", methodName ? methodName : "?",
                reinterpret_cast<void*>(viaRva), reinterpret_cast<void*>(viaMeta));
        }
    }
    return viaMeta ? viaMeta : viaRva;
}

}  // namespace astra::il2cpp_meta
