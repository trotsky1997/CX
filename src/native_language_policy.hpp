#pragma once
#include "cx.hpp"
#include <algorithm>

namespace cx {
// Native libraries produce their own object/BMI artifacts. Advertised consumer
// editions describe clients; they do not request recompiling the provider.
inline bool native_public_module_library(const Json &cfg) {
    if (!cfg.contains("native")) return false;
    const auto &native = cfg.at("native");
    auto kind = native.value("kind", string{});
    if ((kind != "static" && kind != "shared") || !native.value("modules", false))
        return false;
    const auto interfaces = native.find("moduleInterfaces");
    if (interfaces == native.end() || !interfaces->is_object()) return false;
    for (const auto &[file, scope] : interfaces->items())
        if (scope == "PUBLIC") return true;
    return false;
}

inline bool native_consumer_modes(const Json &cfg) {
    if (!cfg.contains("cpp") || !cfg.contains("exports") || cfg.at("exports").empty() ||
        !native_public_module_library(cfg) || !cfg.contains("consumer-cpp"))
        return false;
    std::set<int> modes;
    for (const auto &mode : cfg.at("consumer-cpp"))
        if (!modes.insert(mode.get<int>()).second) return false;
    return modes.contains(cfg.at("cpp").get<int>());
}
// A named module graph supports one feature environment. Inherit omitted
// requirements, but distinguish an explicitly false switch from omission.
inline bool native_graph_requirements(Json &declared, const Json &effective) {
    for (const auto &[key, value] : declared.items()) {
        if (key == "proposals") {
            auto available = effective.value(key, Strings{});
            for (const auto &proposal : value)
                if (std::find(available.begin(), available.end(), proposal.get<string>()) == available.end())
                    return false;
        } else if (!effective.contains(key) || effective.at(key) != value)
            return false;
    }
    declared = effective;
    return true;
}
} // namespace cx
