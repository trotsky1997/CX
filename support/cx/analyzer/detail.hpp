// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "context.hpp"
#include <string_view>
namespace cx::analyzer::detail {
std::string text(const Json&, const char*);
bool natural(const Json&);
std::string utf8(const Path&);
std::string source(const std::string&, const Path&);
std::optional<std::size_t> byte_point(std::string_view, const Json&);
std::optional<std::size_t> utf16_point(std::string_view, const Json&);
Json location(std::string_view text, std::size_t offset, const std::string& source);
bool native_type(const Json&);
}
