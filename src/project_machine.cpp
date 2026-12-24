// SPDX-License-Identifier: Apache-2.0
#include "cx.hpp"

namespace cx {
namespace {
const std::map<string, Machine> targets = {
    {"windows-x64-gnu", {"windows-x64-gnu", "windows", "x86_64", "gnu"}},
    {"x86_64-windows", {"windows-x64-gnu", "windows", "x86_64", "gnu"}},
    {"x86_64-w64-mingw32", {"windows-x64-gnu", "windows", "x86_64", "gnu"}},
    {"x86_64-linux", {"linux-x64", "linux", "x86_64", "gnu"}},
    {"aarch64-linux", {"linux-arm64", "linux", "aarch64", "gnu"}},
    {"windows-x64-msvc", {"windows-x64-msvc", "windows", "x86_64", "msvc"}},
    {"windows-x86-msvc", {"windows-x86-msvc", "windows", "x86", "msvc"}},
    {"windows-arm64-msvc", {"windows-arm64-msvc", "windows", "aarch64", "msvc"}},
    {"linux-x64", {"linux-x64", "linux", "x86_64", "gnu"}},
    {"linux-arm64", {"linux-arm64", "linux", "aarch64", "gnu"}},
    {"macos-arm64", {"macos-arm64", "macos", "aarch64", "darwin"}},
    {"macos-x64", {"macos-x64", "macos", "x86_64", "darwin"}},
    {"wasm32-wasi", {"wasm32-wasi", "wasi", "wasm32", "wasi"}},
    {"wasm32-wasip1", {"wasm32-wasi", "wasi", "wasm32", "wasi"}},
    {"wasm32-wasip2", {"wasm32-wasip2", "wasi", "wasm32", "wasip2"}},
    {"wasm32-wasip3", {"wasm32-wasip3", "wasi", "wasm32", "wasip3"}},
    {"wasm32-unknown-unknown", {"wasm32-unknown-unknown", "none", "wasm32", "none"}}};
} // namespace

Machine machine(const string &id) {
    if (auto it = targets.find(id); it != targets.end())
        return it->second;
    Strings choices;
    for (const auto &[key, _] : targets)
        choices.push_back(key);
    fail("target", "unknown target '" + id + "'. Choose " + join(choices, ", "));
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
