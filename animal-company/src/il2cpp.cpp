// SPDX-License-Identifier: GPL-3.0-or-later
#include "il2cpp.hpp"

#include <vector>

#include "log.hpp"

struct Il2CppDomain;
struct Il2CppAssembly;
struct Il2CppImage;
struct Il2CppType;

// name, return type, parameters
#define IL2CPP_API(X)                                                                          \
    X(domain_get, Il2CppDomain*, ())                                                           \
    X(domain_get_assemblies, Il2CppAssembly const**, (Il2CppDomain const*, size_t*))           \
    X(assembly_get_image, Il2CppImage const*, (Il2CppAssembly const*))                         \
    X(image_get_name, char const*, (Il2CppImage const*))                                       \
    X(class_from_name, Il2CppClass*, (Il2CppImage const*, char const*, char const*))           \
    X(class_get_methods, MethodInfo const*, (Il2CppClass*, void**))                            \
    X(class_get_parent, Il2CppClass*, (Il2CppClass*))                                          \
    X(class_get_name, char const*, (Il2CppClass*))                                             \
    X(class_get_field_from_name, FieldInfo*, (Il2CppClass*, char const*))                      \
    X(class_get_type, Il2CppType const*, (Il2CppClass*))                                       \
    X(type_get_object, Il2CppObject*, (Il2CppType const*))                                     \
    X(type_get_name, char*, (Il2CppType const*))                                               \
    X(method_get_name, char const*, (MethodInfo const*))                                       \
    X(method_get_param_count, uint32_t, (MethodInfo const*))                                   \
    X(method_get_param, Il2CppType const*, (MethodInfo const*, uint32_t))                      \
    X(method_get_flags, uint32_t, (MethodInfo const*, uint32_t*))                              \
    X(method_is_generic, bool, (MethodInfo const*))                                            \
    X(object_get_virtual_method, MethodInfo const*, (Il2CppObject*, MethodInfo const*))        \
    X(object_get_class, Il2CppClass*, (Il2CppObject*))                                         \
    X(object_new, Il2CppObject*, (Il2CppClass const*))                                         \
    X(object_unbox, void*, (Il2CppObject*))                                                    \
    X(runtime_invoke, Il2CppObject*, (MethodInfo const*, void*, void**, Il2CppObject**))       \
    X(field_get_value, void, (Il2CppObject*, FieldInfo*, void*))                               \
    X(field_set_value, void, (Il2CppObject*, FieldInfo*, void*))                               \
    X(array_new, Il2CppObject*, (Il2CppClass*, uintptr_t))                                     \
    X(array_length, uint32_t, (Il2CppObject*))                                                 \
    X(array_object_header_size, uint32_t, ())                                                  \
    X(field_static_get_value, void, (FieldInfo*, void*))                                       \
    X(string_new_len, Il2CppObject*, (char const*, uint32_t))                                  \
    X(string_length, int32_t, (Il2CppObject*))                                                 \
    X(string_chars, char16_t*, (Il2CppObject*))                                                \
    X(gchandle_new, uintptr_t, (Il2CppObject*, bool))                                          \
    X(gchandle_get_target, Il2CppObject*, (uintptr_t))                                         \
    X(gchandle_free, void, (uintptr_t))                                                        \
    X(get_corlib, Il2CppImage const*, ())                                                      \
    X(thread_attach, void*, (Il2CppDomain*))                                                   \
    X(thread_detach, void, (void*))                                                            \
    X(free, void, (void*))

namespace {
struct Api {
#define X(name, ret, args) ret(*name) args = nullptr;
    IL2CPP_API(X)
#undef X
} api;
}  // namespace

namespace il2cpp {

bool init(Lookup lookup) {
    bool ok = true;
#define X(name, ret, args)                                               \
    api.name = reinterpret_cast<ret(*) args>(lookup("il2cpp_" #name)); \
    if (!api.name) { LOGE("missing export il2cpp_" #name); ok = false; }
    IL2CPP_API(X)
#undef X
    return ok;
}

bool runtimeReady() { return api.get_corlib() != nullptr; }
void* attachThread() { return api.thread_attach(api.domain_get()); }
void detachThread(void* thread) { api.thread_detach(thread); }

Il2CppClass* findClass(char const* image, char const* ns, char const* name) {
    size_t count = 0;
    auto** assemblies = api.domain_get_assemblies(api.domain_get(), &count);
    std::string dll = std::string(image) + ".dll";
    for (size_t i = 0; i < count; i++) {
        auto* img = api.assembly_get_image(assemblies[i]);
        std::string_view found = api.image_get_name(img);
        if (found != dll && found != image) continue;
        // Its static constructor isn't run here: the engine does that by itself inside invoke(), where errors are caught.
        if (auto* c = api.class_from_name(img, ns, name)) return c;
    }
    LOGE("class not found: %s.%s in %s", ns, name, image);
    return nullptr;
}

MethodInfo const* findMethod(Il2CppClass* c, char const* name,
                             std::initializer_list<std::string_view> params) {
    if (!c) return nullptr;
    for (auto* k = c; k; k = api.class_get_parent(k)) {
        void* iter = nullptr;
        while (auto* m = api.class_get_methods(k, &iter)) {
            if (std::string_view(api.method_get_name(m)) != name) continue;
            if (api.method_get_param_count(m) != params.size() || api.method_is_generic(m)) continue;
            bool same = true;
            uint32_t i = 0;
            for (auto want : params) {
                char* got = api.type_get_name(api.method_get_param(m, i++));
                // Nested types are written A+B or A.B depending on the Unity version.
                for (char* p = got; p && *p; p++) if (*p == '+') *p = '.';
                same = same && got && want == got;
                if (got) api.free(got);
            }
            if (same) return m;
        }
    }
    LOGI("no %s.%s with %zu parameters", api.class_get_name(c), name, params.size());
    return nullptr;
}

FieldInfo* findField(Il2CppClass* c, char const* name) {
    if (!c) return nullptr;
    auto* f = api.class_get_field_from_name(c, name);
    if (!f) LOGI("no field %s.%s", api.class_get_name(c), name);
    return f;
}

Result invoke(MethodInfo const* m, Il2CppObject* self, void** args, bool virt) {
    if (virt && m && self) m = api.object_get_virtual_method(self, m);
    if (!m) return {false, nullptr};
    // The engine doesn't check this itself. It would read from address 0 and close the game.
    constexpr uint32_t kStatic = 0x10;
    if (!self && !(api.method_get_flags(m, nullptr) & kStatic)) return {false, nullptr};
    Il2CppObject* exception = nullptr;
    auto* value = api.runtime_invoke(m, self, args, &exception);
    if (!exception) return {true, value};
    static int logged = 0;  // a failure can repeat every frame, so don't flood the log
    if (logged++ < 20)
        LOGE("%s threw %s", api.method_get_name(m),
             api.class_get_name(api.object_get_class(exception)));
    return {false, nullptr};
}

Il2CppObject* newArray(Il2CppClass* element, size_t count) { return element ? api.array_new(element, count) : nullptr; }
void* arrayData(Il2CppObject* array) { return reinterpret_cast<char*>(array) + api.array_object_header_size(); }
size_t arrayLength(Il2CppObject* array) { return array ? api.array_length(array) : 0; }
Il2CppClass* classOf(Il2CppObject* object) { return object ? api.object_get_class(object) : nullptr; }

void writeField(Il2CppObject* obj, FieldInfo* f, void* value) { api.field_set_value(obj, f, value); }
void readField(Il2CppObject* obj, FieldInfo* f, void* out) { api.field_get_value(obj, f, out); }

Il2CppObject* readStaticObject(FieldInfo* f) {
    Il2CppObject* out = nullptr;
    if (f) api.field_static_get_value(f, &out);
    return out;
}

// Unity calls these through the address stored in the MethodInfo, so replacing that address is enough. It is one
// aligned write, so it's safe while the game is running. Newer Unity versions keep a second copy right after it;
// replace that too if it matches.
void replaceMessage(MethodInfo const* m, void* hook, void** original) {
    auto* slots = reinterpret_cast<void**>(const_cast<MethodInfo*>(m));
    void* old = *original = slots[0];
    bool second = slots[1] == old;
    __atomic_store_n(&slots[0], hook, __ATOMIC_RELEASE);
    if (second) __atomic_store_n(&slots[1], hook, __ATOMIC_RELEASE);
}

void* unboxRaw(Il2CppObject* boxed) { return api.object_unbox(boxed); }
Il2CppObject* newObject(Il2CppClass* c) { return api.object_new(c); }
Il2CppObject* newString(std::string const& s) {
    return api.string_new_len(s.data(), static_cast<uint32_t>(s.size()));
}

std::string toString(Il2CppObject* str) {
    if (!str) return {};
    std::string out;
    int32_t n = api.string_length(str);
    char16_t const* chars = api.string_chars(str);
    // Only used to look for ASCII markers, so other characters become '?'.
    for (int32_t i = 0; i < n; i++) out += chars[i] < 128 ? static_cast<char>(chars[i]) : '?';
    return out;
}

Il2CppObject* typeObject(Il2CppClass* c) {
    return c ? api.type_get_object(api.class_get_type(c)) : nullptr;
}

Ref::Ref(Il2CppObject* o) : handle_(o ? api.gchandle_new(o, false) : 0) {}
Ref& Ref::operator=(Ref&& o) noexcept {
    if (this != &o) {
        reset();
        handle_ = o.handle_;
        o.handle_ = 0;
    }
    return *this;
}
void Ref::reset() {
    if (handle_) api.gchandle_free(handle_);
    handle_ = 0;
}
Il2CppObject* Ref::get() const { return handle_ ? api.gchandle_get_target(handle_) : nullptr; }

}  // namespace il2cpp
