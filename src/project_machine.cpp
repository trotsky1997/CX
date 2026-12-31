// SPDX-License-Identifier: Apache-2.0
#include "cx.hpp"
#include <algorithm>

namespace cx {
namespace {
struct TargetPreset {
    const char *id, *os, *arch, *abi;
    const char *aliases[2];

    Machine describe() const { return {id, os, arch, abi}; }
};
// Keep the public discovery order and canonical lookup in one declaration.
constexpr TargetPreset targets[] = {
    {"linux-x64", "linux", "x86_64", "gnu", {"x86_64-linux"}},
    {"linux-arm64", "linux", "aarch64", "gnu", {"aarch64-linux"}},
    {"windows-x64-msvc", "windows", "x86_64", "msvc", {}},
    {"windows-x86-msvc", "windows", "x86", "msvc", {}},
    {"windows-arm64-msvc", "windows", "aarch64", "msvc", {}},
    {"windows-x64-gnu", "windows", "x86_64", "gnu", {"x86_64-windows", "x86_64-w64-mingw32"}},
    {"macos-x64", "macos", "x86_64", "darwin", {}},
    {"macos-arm64", "macos", "aarch64", "darwin", {}},
    {"wasm32-wasi", "wasi", "wasm32", "wasi", {"wasm32-wasip1"}},
    {"wasm32-wasip2", "wasi", "wasm32", "wasip2", {}},
    {"wasm32-wasip3", "wasi", "wasm32", "wasip3", {}},
    {"wasm32-unknown-unknown", "none", "wasm32", "none", {}}};
} // namespace

Machine machine(const string &id) {
    for (const auto &entry : targets) {
        if (id == entry.id) return entry.describe();
        for (const char *alias : entry.aliases)
            if (alias && id == alias) return entry.describe();
    }
    Strings choices;
    for (const auto &entry : targets) {
        choices.emplace_back(entry.id);
        for (const char *alias : entry.aliases)
            if (alias) choices.emplace_back(alias);
    }
    std::sort(choices.begin(), choices.end());
    string message = "unknown target '" + id + "'. Choose ";
    for (size_t i = 0; i < choices.size(); ++i) {
        if (i) message += ", ";
        message += choices[i];
    }
    fail("target", message);
}

// Static identities only: never infer SDK material or a runnable backend.
Json target_catalog() {
    Json answer = Json::array();
    for (const auto &entry : targets) {
        auto row = entry.describe().data();
        row["id"] = entry.id;
        if (entry.aliases[0]) {
            auto aliases = Json::array();
            for (const char *alias : entry.aliases)
                if (alias) aliases.push_back(Json(alias));
            row["aliases"] = std::move(aliases);
        }
        answer.push_back(std::move(row));
    }
    return answer;
}

Machine host() {
#ifdef _WIN32
    return machine("windows-x64-gnu");
#elif defined(__APPLE__)
#if defined(__aarch64__)
    return machine("macos-arm64");
#else
    return machine("macos-x64");
#endif
#elif defined(__linux__) && defined(__aarch64__)
    return machine("linux-arm64");
#elif defined(__linux__) && defined(__x86_64__)
    return machine("linux-x64");
#else
    fail("host", "unsupported host architecture");
#endif
}

} // namespace cx
