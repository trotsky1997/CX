// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "capnp_dynamic_path.hpp"

namespace cx::model::capnp::dynamic {
// Replaces one field or list element in an owned message. The path must end at
// a schema field or list element; replacing the root structure is not supported.
// The input message is never modified. On success, the returned buffer contains
// the complete patched message, with unselected schema-visible values preserved.
// Selecting an inactive union field changes its discriminant; a null struct
// pointer may be materialized from schema defaults before descending. Lists
// retain their existing lengths. Unknown fields from a newer wire schema are
// not retained by this owning decode/re-encode operation.
Result<::cx::Buffer> patch(::cx::Bytes message,
                           const schema::LayoutDocument& layout,
                           std::string_view root_name,
                           std::span<const PathElement> path,
                           const ::cx::json::value& replacement,
                           Options options = {});
} // namespace cx::model::capnp::dynamic
