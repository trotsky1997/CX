// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_dynamic_read.hpp"
#include "capnp_schema_layout.hpp"
#include <cstddef>
#include <expected>
#include <initializer_list>
#include <span>
#include <string>
#include <string_view>

namespace cx::model::capnp::schema {

enum class DefaultQueryErrorCode {
    unknown_root,
    ambiguous_root,
    empty_path,
    unknown_field,
    ambiguous_field,
    unknown_declaration,
    ambiguous_declaration,
    not_a_structure,
    absent_explicit_default,
    inactive_union_field,
    union_field_disallowed,
    nested_disallowed,
    invalid_default,
    depth_limit,
    decode_error
};

struct DefaultQueryError {
    DefaultQueryErrorCode code;
    std::size_t element = 0;
};

enum class AbsentDefaultPolicy {
    error,
    materialize
};

enum class NestedDefaultPolicy {
    require_explicit_parent,
    allow_implicit_parent,
    disallow_nested
};

enum class UnionDefaultPolicy {
    active_only,
    reject_union
};

struct DefaultQueryOptions {
    AbsentDefaultPolicy absent_default = AbsentDefaultPolicy::error;
    NestedDefaultPolicy nested_policy = NestedDefaultPolicy::require_explicit_parent;
    UnionDefaultPolicy union_policy = UnionDefaultPolicy::active_only;
    std::size_t max_depth = 64;
    ::cx::model::capnp::dynamic::Options decode_options{};
};

// Queries the compiled layout for the owned default value at root_name/path,
// materializing defaults through dynamic::detail::decode_default.
std::expected<::cx::json::value, DefaultQueryError> query_default(
    const LayoutDocument& layout,
    std::string_view root_name,
    std::span<const std::string_view> path,
    DefaultQueryOptions options = {});

std::expected<::cx::json::value, DefaultQueryError> query_default(
    const LayoutDocument& layout,
    std::string_view root_name,
    std::span<const std::string> path,
    DefaultQueryOptions options = {});

std::expected<::cx::json::value, DefaultQueryError> query_default(
    const LayoutDocument& layout,
    std::string_view root_name,
    std::initializer_list<std::string_view> path,
    DefaultQueryOptions options = {});

} // namespace cx::model::capnp::schema
