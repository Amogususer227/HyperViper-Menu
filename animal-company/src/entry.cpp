// SPDX-License-Identifier: GPL-3.0-or-later
// Entry point, once something has loaded this file into the running game.
// It starts itself and needs no other library.
#include <elf.h>
#include <link.h>
#include <unistd.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <thread>

#include "functions.hpp"
#include "game.hpp"
#include "log.hpp"
#include "mod.hpp"

namespace {

// libil2cpp.so's exported symbols, read from memory. dlopen can't be relied on here,
// because Android may load this file where the game's own libraries aren't visible.
struct Library {
    uintptr_t base = 0;
    ElfW(Sym) const* symbols = nullptr;
    char const* names = nullptr;
    size_t count = 0;
} lib;

size_t gnuHashSymbolCount(uint32_t const* h) {
    uint32_t buckets = h[0], first = h[1], bloomWords = h[2];
    auto* bucket = h + 4 + bloomWords * (sizeof(ElfW(Addr)) / sizeof(uint32_t));
    auto* chain = bucket + buckets;
    uint32_t last = 0;
    for (uint32_t i = 0; i < buckets; i++) last = std::max(last, bucket[i]);
    if (last < first) return first;
    while (!(chain[last - first] & 1)) last++;
    return last + 1;
}

int visitLibrary(dl_phdr_info* info, size_t, void*) {
    if (!info->dlpi_name || !std::string_view(info->dlpi_name).ends_with("libil2cpp.so")) return 0;
    Library found;
    found.base = info->dlpi_addr;
    for (int i = 0; i < info->dlpi_phnum; i++) {
        if (info->dlpi_phdr[i].p_type != PT_DYNAMIC) continue;
        auto* d = reinterpret_cast<ElfW(Dyn) const*>(found.base + info->dlpi_phdr[i].p_vaddr);
        for (; d->d_tag != DT_NULL; d++) {
            uintptr_t at = found.base + d->d_un.d_ptr;
            if (d->d_tag == DT_SYMTAB) found.symbols = reinterpret_cast<ElfW(Sym) const*>(at);
            if (d->d_tag == DT_STRTAB) found.names = reinterpret_cast<char const*>(at);
            if (d->d_tag == DT_HASH) found.count = reinterpret_cast<uint32_t const*>(at)[1];
            if (d->d_tag == DT_GNU_HASH && !found.count)
                found.count = gnuHashSymbolCount(reinterpret_cast<uint32_t const*>(at));
        }
    }
    if (!found.symbols || !found.names || !found.count) return 0;
    lib = found;
    return 1;
}

// Every function the library offers, by name or, where the game renames them, by place. See functions.hpp.
Functions readFunctions() {
    std::vector<Symbol> all;
    for (size_t i = 0; i < lib.count; i++) {
        auto& s = lib.symbols[i];
        if (s.st_shndx != SHN_UNDEF && s.st_value && (s.st_info & 15) == STT_FUNC) all.push_back({lib.base + s.st_value, lib.names + s.st_name});
    }
    return Functions(std::move(all));
}
Functions* functions;
void* findSymbol(char const* name) { return reinterpret_cast<void*>(functions->find(name)); }

using Update = void (*)(void* self, void const* method);
Update originalUpdate;

void updateHook(void* self, void const* method) {
    static bool first = true;
    if (first) LOGI("running");
    first = false;
    beforeMovement(static_cast<Il2CppObject*>(self));
    originalUpdate(self, method);
    afterMovement();
}

void start() {
    LOGI("loaded, waiting for the game");
    for (int i = 0; !dl_iterate_phdr(visitLibrary, nullptr); i++) {
        if (i == 120) {
            LOGE("libil2cpp.so not found; was this loaded into Animal Company?");
            return;
        }
        sleep(1);
    }
    static Functions found = readFunctions();
    functions = &found;
    LOGI("%zu renamed functions", found.renamed());
    if (!found.usable() || !il2cpp::init(findSymbol)) {
        LOGE("this version of the game is built differently, so the menu is staying off");
        return;
    }
    while (!il2cpp::runtimeReady()) sleep(1);
    sleep(10);  // let the game finish setting up its own classes first

    void* thread = il2cpp::attachThread();
    if (game::init()) {
        il2cpp::replaceMessage(game::updateMethod(), reinterpret_cast<void*>(updateHook),
                               reinterpret_cast<void**>(&originalUpdate));
        LOGI("ready");
    } else {
        LOGE("this game version doesn't match, so the menu is staying off (see errors above)");
    }
    il2cpp::detachThread(thread);
}

__attribute__((constructor)) void onLoad() { std::thread(start).detach(); }

}  // namespace
