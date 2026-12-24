// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_dynamic_patch.hpp"

namespace cx::model::capnp::dynamic {

// The path selects the list itself. Indices are zero-based. Insertion at
// the list length appends an element. Replacement and erasure require an
// existing element. All operations return a complete owned message.
Result<::cx::Buffer> list_insert(::cx::Bytes message,
    const schema::LayoutDocument& layout, std::string_view root_name,
    std::span<const PathElement> path, std::size_t index,
    const ::cx::json::value& value, Options options = {});

Result<::cx::Buffer> list_replace(::cx::Bytes message,
    const schema::LayoutDocument& layout, std::string_view root_name,
    std::span<const PathElement> path, std::size_t index,
    const ::cx::json::value& value, Options options = {});

Result<::cx::Buffer> list_erase(::cx::Bytes message,
    const schema::LayoutDocument& layout, std::string_view root_name,
    std::span<const PathElement> path, std::size_t index,
    Options options = {});

} // namespace cx::model::capnp::dynamic
