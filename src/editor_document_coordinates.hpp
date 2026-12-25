// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"

namespace cx::editor::coordinate_detail {
bool is_ascii_alpha(char);
bool is_file_uri(std::string_view);
void validate_utf8(std::string_view);
std::uint64_t utf16_length(std::string_view);
std::uint64_t parse_nonneg_u64(const Json&,const char*);
std::int64_t parse_i64(const Json&,const char*);
void append_percent_encoded_path(string&,std::string_view);
Path file_uri_to_path(std::string_view);
string normalize_uri_key(std::string_view);
}
