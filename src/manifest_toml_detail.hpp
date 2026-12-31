// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "manifest.hpp"
#include "native_toml_parser.hpp"

namespace cx::toml_detail {
inline std::string_view bytes(const string &text) {
    return {text.data(), text.size()};
}
void read_tree(const string &text, const string &origin, toml_native::Tree &tree);
Json to_json(const toml_native::Tree &, toml_native::NodeId, const string &origin, unsigned depth = 0);
Json read_values(const string &text, const string &origin, toml_native::Tree &tree);
}
