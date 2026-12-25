// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_dynamic_read.hpp"
#include <cstddef>
#include <expected>
#include <span>
#include <string>
#include <variant>

namespace cx::model::capnp::dynamic {

// Names are owned by the path. Indices are zero-based.
using PathElement = std::variant<std::string, std::size_t>;

// Existing direct schema-path decoder used by streaming and dynamic patch consumers.
Result<::cx::json::value> decode_path(::cx::Bytes message,const schema::LayoutDocument& layout,
    std::string_view root_name,std::span<const PathElement> elements,Options options = {});

enum class PathErrorCode {
    decode_error, unknown_field, missing_value, wrong_kind, out_of_range, limit
};

struct PathError {
    PathErrorCode code;
    std::size_t element = 0; // Index of the failing path element.
};

// Returns an owned JSON value. An empty path selects the root. Only active
// union fields are available. A null value can be selected, but cannot be
// traversed. The input storage is needed only for the duration of the call.
// The entire schema-visible message is decoded before selecting the value.
std::expected<::cx::json::value, PathError> query(
    ::cx::Bytes message, const schema::LayoutDocument& layout,
    std::string_view root_name, std::span<const PathElement> path,
    Options options = {});

// Explicit wire-only selection: does not decode sibling values. Traversal
// through a null wire pointer is missing_value (even if it has a default);
// selecting that pointer itself retains native default materialization.
struct WireQueryStats {std::size_t visited_values=0;};
std::expected<::cx::json::value,PathError> query_wire(
    ::cx::Bytes message,const schema::LayoutDocument& layout,
    std::string_view root_name,std::span<const PathElement> path,
    Options options={},WireQueryStats* stats=nullptr);

} // namespace cx::model::capnp::dynamic
