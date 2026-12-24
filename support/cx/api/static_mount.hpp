// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/files.hpp>
#include <filesystem>
#include <string>

namespace cx::api {

struct StaticMountOptions {
    // URL prefix such as "/static". It must be an absolute path with no
    // query, fragment, empty segment, or trailing slash.
    std::string url_prefix;
    // The caller-selected local directory. It is resolved once at registration.
    std::filesystem::path root;
    // When enabled, a request for a directory selects this index file.
    bool index_fallback = false;
    std::string index_name = "index.html";
    std::size_t max_path_bytes = 4096;
    cx::http::RangeFileOptions range{};
};

enum class StaticMountErrorCode { invalid_options, route };
struct StaticMountError {
    StaticMountErrorCode code;
    std::string detail;
    std::optional<AppError> app_error;
};

// Registers GET and HEAD handling below an explicit local directory prefix. URL path
// segments are decoded and checked before joining; canonical path containment
// is checked again for each request to reject traversal and symlink escapes.
std::expected<void, StaticMountError> add_static_mount(App& app, StaticMountOptions options);

} // namespace cx::api
