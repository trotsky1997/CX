// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "native_catalog.hpp"

// Shared existing catalog input boundaries for owning and shard-wise readers.
// These operations parse declared metadata; no digest is computed or compared.
namespace cx::upstream_native::catalog_read_detail {
[[noreturn]] void catalog_error(const char* code, const std::string& message);
std::string read_bounded(const Path&, std::size_t limit, const char* what);
Path relative_path(const Json&, const char* what);
Path checked_file(const Path& root, const Json&, const char* what);
std::size_t json_depth(const Json&, std::size_t depth, std::size_t limit);
Json parse_json(const std::string&, const char* what, std::size_t max_depth);
std::size_t unsigned_field(const Json&, const char* field);
void require_string(const Json&, const char* field);
void record_shape(const Json&);
bool observation_catalog(const Json& manifest);
void observation_record_shape(const Json&);
}
