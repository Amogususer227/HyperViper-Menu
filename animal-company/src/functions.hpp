// SPDX-License-Identifier: GPL-3.0-or-later
// Finds the engine's functions inside libil2cpp.so. Normally they are found by name. Animal Company renames
// them at random in every version, but keeps them in the order Unity's own source has them, so they are found
// by their place in that order. If their number changes, the order can't be trusted and nothing is used.
#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

struct Symbol { uintptr_t at; std::string_view name; };

inline constexpr size_t kRenamed = 243;
// Places in il2cpp-api.cpp of Unity 6000.3
inline constexpr std::pair<std::string_view, size_t> kPlaces[]{
    {"get_corlib", 13}, {"free", 17}, {"array_length", 19}, {"array_new", 21}, {"assembly_get_image", 26}, {"class_from_name", 36},
    {"class_get_field_from_name", 44}, {"class_get_methods", 45}, {"class_get_name", 47}, {"class_get_parent", 49}, {"class_get_type", 61},
    {"domain_get", 73}, {"domain_get_assemblies", 75}, {"field_get_value", 90}, {"field_set_value", 93}, {"field_static_get_value", 95},
    {"gchandle_new", 115}, {"gchandle_get_target", 117}, {"gchandle_free", 123}, {"array_object_header_size", 125}, {"method_get_name", 137},
    {"method_is_generic", 138}, {"method_get_param_count", 141}, {"method_get_param", 142}, {"object_get_class", 161},
    {"object_get_virtual_method", 163}, {"object_new", 164}, {"object_unbox", 165}, {"runtime_invoke", 175}, {"runtime_class_init", 176},
    {"string_length", 180}, {"string_chars", 181}, {"string_new_len", 185}, {"thread_attach", 189}, {"thread_detach", 190},
    {"type_get_object", 202}, {"type_get_name", 205}, {"image_get_name", 214}};

inline bool looksRenamed(std::string_view s) {
    return s.size() == 11 && std::all_of(s.begin(), s.end(), [](char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_'; });
}

class Functions {
public:
    explicit Functions(std::vector<Symbol> all) : all_(std::move(all)) {
        for (auto& s : all_) {
            if (s.name == "il2cpp_init") named_ = true;
            if (looksRenamed(s.name)) renamed_.push_back(s.at);
        }
        std::sort(renamed_.begin(), renamed_.end());
    }
    size_t renamed() const { return renamed_.size(); }
    bool usable() const { return named_ || renamed_.size() == kRenamed; }
    // `name` is the full name, such as il2cpp_domain_get. 0 if it isn't there.
    uintptr_t find(std::string_view name) const {
        if (named_) {
            for (auto& s : all_) if (s.name == name) return s.at;
            return 0;
        }
        if (!usable() || name.substr(0, 7) != "il2cpp_") return 0;
        for (auto& [known, place] : kPlaces) if (known == name.substr(7)) return renamed_[place];
        return 0;
    }

private:
    std::vector<Symbol> all_;
    std::vector<uintptr_t> renamed_;
    bool named_ = false;
};
