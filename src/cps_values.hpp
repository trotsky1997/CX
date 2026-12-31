// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "filesystem.hpp"

#include <cstddef>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace cx::cps {

// Value-only CPS operations do not access package documents or CLI state.
using cx::Path;
using std::string;
using Strings = std::vector<string>;

struct Error {
    string code;
    string message;
    Path source;
};
template<class T> using Result = std::expected<T, Error>;

struct Limits {
    std::size_t max_bytes = 16 * 1024 * 1024;
    std::size_t max_components = 4096;
    std::size_t max_packages = 256;
    std::size_t max_depth = 64;
    std::size_t max_nodes = 262144;
    std::size_t max_directory_entries = 65536;
    std::size_t max_edges = 65536;
};

struct ComponentRef {
    string package;
    string component; // Empty means package default components.
    string configuration;
    bool same_configuration = false;
};

struct SearchOptions {
    std::vector<Path> environment_paths;
    std::vector<Path> prefixes;
    Strings libdirs{"lib", "lib64", "share"};
    bool windows = false;
};

struct Usage {
    Strings includes, embeds, definitions, compile_flags, compile_features;
    Strings link_libraries, link_flags, link_features, link_languages;
    Strings runtime_files, tools, module_metadata;
};

Result<ComponentRef> parse_component(std::string_view spelling, std::string_view current_package = {},
                                     std::string_view current_configuration = {});
Result<std::vector<Path>> find_candidates(const string& name, const SearchOptions&,
                                          Limits = {});

} // namespace cx::cps
