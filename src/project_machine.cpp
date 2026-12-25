// SPDX-License-Identifier: Apache-2.0
#include "cx.hpp"
#include <algorithm>

namespace cx {
namespace {
struct TargetPreset {
    Machine machine;
    Strings aliases;
};
// Keep the public discovery order and canonical lookup in one declaration.
const std::vector<TargetPreset> targets = {
    {{"linux-x64", "linux", "x86_64", "gnu"}, {"x86_64-linux"}},
    {{"linux-arm64", "linux", "aarch64", "gnu"}, {"aarch64-linux"}},
    {{"windows-x64-msvc", "windows", "x86_64", "msvc"}, {}},
    {{"windows-x86-msvc", "windows", "x86", "msvc"}, {}},
    {{"windows-arm64-msvc", "windows", "aarch64", "msvc"}, {}},
    {{"windows-x64-gnu", "windows", "x86_64", "gnu"}, {"x86_64-windows", "x86_64-w64-mingw32"}},
    {{"macos-x64", "macos", "x86_64", "darwin"}, {}},
    {{"macos-arm64", "macos", "aarch64", "darwin"}, {}},
    {{"wasm32-wasi", "wasi", "wasm32", "wasi"}, {"wasm32-wasip1"}},
    {{"wasm32-wasip2", "wasi", "wasm32", "wasip2"}, {}},
    {{"wasm32-wasip3", "wasi", "wasm32", "wasip3"}, {}},
    {{"wasm32-unknown-unknown", "none", "wasm32", "none"}, {}}};
} // namespace

Machine machine(const string &id) {
    Strings choices;
    for (const auto &entry : targets) {
        if (entry.machine.id == id ||
            std::find(entry.aliases.begin(), entry.aliases.end(), id) != entry.aliases.end())
            return entry.machine;
        choices.push_back(entry.machine.id);
        choices.insert(choices.end(), entry.aliases.begin(), entry.aliases.end());
    }
    std::sort(choices.begin(), choices.end());
    fail("target", "unknown target '" + id + "'. Choose " + join(choices, ", "));
}

// Static identities only: never infer SDK material or a runnable backend.
Json target_catalog() {
    Json answer = Json::array();
    for (const auto &entry : targets) {
        auto row = entry.machine.data();
        row["id"] = entry.machine.id;
        if (!entry.aliases.empty()) row["aliases"] = entry.aliases;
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
