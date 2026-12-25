// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include <algorithm>
#include <regex>
namespace cx {
// This validates CX's explicit extern "C" symbol convention, not the
// universe of arbitrary valid binary WebAssembly export names.
inline Strings wasm_export_names(const Json &config, const Strings &extra = {}) {
    if (!config.is_object())
        fail("wasm", "wasm configuration must be an object");
    Strings symbols;
    if (config.contains("exports")) {
        const auto &declared = config.at("exports");
        if (!declared.is_array())
            fail("wasm", "wasm.exports must be an array of symbol names");
        for (const auto &name : declared) {
            if (!name.is_string())
                fail("wasm", "wasm.exports must contain only string symbol names");
            symbols.push_back(name.get<string>());
        }
    }
    symbols.insert(symbols.end(), extra.begin(), extra.end());
    std::sort(symbols.begin(), symbols.end());
    symbols.erase(std::unique(symbols.begin(), symbols.end()), symbols.end());
    static const std::regex symbol("^[A-Za-z_][A-Za-z_0-9]*$");
    for (const auto &name : symbols)
        if (!std::regex_match(name, symbol))
            fail("wasm", "invalid export name " + name + ". Export an extern \"C\" symbol.");
    return symbols;
}
} // namespace cx
