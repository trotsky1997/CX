// SPDX-License-Identifier: Apache-2.0
#include "cx.hpp"
#include <string>
#include <vector>

int main() {
    using namespace cx;
    const char* ids[] = {
        "linux-x64", "linux-arm64", "windows-x64-msvc", "windows-x86-msvc",
        "windows-arm64-msvc", "windows-x64-gnu", "macos-x64", "macos-arm64",
        "wasm32-wasi", "wasm32-wasip2", "wasm32-wasip3",
        "wasm32-unknown-unknown"};
    const char* aliases[] = {
        "x86_64-linux", "aarch64-linux", "x86_64-windows",
        "x86_64-w64-mingw32", "wasm32-wasip1"};
    const auto catalog = target_catalog();
    if (!catalog.is_array() || catalog.size() != 12) return 1;

    for (std::size_t i = 0; i < 12; ++i) {
        const auto& row = catalog.at(i);
        if (row.at("id") != Json(ids[i])) return 2;
        const auto canonical = machine(ids[i]).data();
        for (const char* field : {"os", "arch", "abi"})
            if (row.at(field) != canonical.at(field)) return 3;
        if (row.contains("installed") || row.contains("execution")) return 4;
    }

    const std::size_t alias_rows[] = {0, 1, 5, 5, 8};
    for (std::size_t i = 0; i < 5; ++i) {
        const auto& row = catalog.at(alias_rows[i]);
        const auto& listed = row.at("aliases");
        if (listed.size() != (alias_rows[i] == 5 ? 2u : 1u) ||
            listed.at(i == 3 ? 1 : 0) != aliases[i]) return 5;
        if (machine(aliases[i]).id != ids[alias_rows[i]]) return 6;
    }

#if defined(__linux__) && defined(__x86_64__)
    if (host().id != "linux-x64") return 7;
#endif

    try {
        (void)machine("not-an-sdk-target");
        return 8;
    } catch (const internal::Failure& e) {
        if (e.code != "target") return 9;
        const std::string expected =
            "unknown target 'not-an-sdk-target'. Choose "
            "aarch64-linux, linux-arm64, linux-x64, macos-arm64, macos-x64, "
            "wasm32-unknown-unknown, wasm32-wasi, wasm32-wasip1, wasm32-wasip2, wasm32-wasip3, "
            "windows-arm64-msvc, windows-x64-gnu, windows-x64-msvc, "
            "windows-x86-msvc, x86_64-linux, x86_64-w64-mingw32, x86_64-windows";
        const std::string actual(e.what(), std::char_traits<char>::length(e.what()));
        if (actual != expected) return 10;
        if (e.what()[actual.size()] != '\0') return 11;
    }

    try {
        (void)machine(string("linux-x64\0x", 11));
        return 12;
    } catch (const internal::Failure& e) {
        if (e.code != "target") return 13;
    }
    return 42;
}
