// SPDX-License-Identifier: GPL-3.0-or-later
// The engine wrapper against a pretend engine: calls that would close the game must never reach it.
#include <cstdio>
#include <cstdlib>
#include <string_view>

#include "../src/functions.hpp"
#include "../src/il2cpp.hpp"

static int invoked = 0;
static void* const kStaticMethod = reinterpret_cast<void*>(0x10);
static void* fakeInvoke(void*, void*, void**, void**) { invoked++; return nullptr; }
static uint32_t fakeFlags(void* m, uint32_t*) { return m == kStaticMethod ? 0x16 : 0x06; }
static void notExpected() { std::puts("FAILED: called something unexpected"); std::exit(1); }
static bool asked = true;
static void* lookup(char const* name) {
    std::string_view n = name;
    bool known = false;
    for (auto& [k, place] : kPlaces) known = known || k == n.substr(7);
    if (!known) std::printf("no place known for %s\n", name), asked = false;
    if (n == "il2cpp_runtime_class_init") std::puts("FAILED: starts classes outside invoke"), asked = false;
    if (n == "il2cpp_runtime_invoke") return reinterpret_cast<void*>(fakeInvoke);
    if (n == "il2cpp_method_get_flags") return reinterpret_cast<void*>(fakeFlags);
    return reinterpret_cast<void*>(notExpected);
}
static void check(bool ok, char const* what) {
    if (!ok) { std::printf("FAILED: %s\n", what); std::exit(1); }
}
int main() {
    check(il2cpp::init(lookup) && asked, "every engine function used has a known place");
    auto method = [](void* p) { return static_cast<MethodInfo const*>(p); };
    int thing = 0;
    auto* object = reinterpret_cast<Il2CppObject*>(&thing);
    void* ofObject = reinterpret_cast<void*>(0x20);
    check(!il2cpp::invoke(method(ofObject), nullptr).ok && invoked == 0, "an object's method isn't called without an object");
    check(il2cpp::invoke(method(ofObject), object).ok && invoked == 1, "it is called with one");
    check(il2cpp::invoke(method(kStaticMethod), nullptr).ok && invoked == 2, "a static method doesn't need one");
    check(!il2cpp::invoke(nullptr, object).ok && invoked == 2, "a missing method isn't called");
    std::puts("engine: all passed");
}
