// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_dynamic_patch.hpp"

namespace cx::model::capnp::dynamic {

// Replaces one union alternative in the structure selected by path. The path
// must end at a structure; member_name must name one of its union alternatives.
// The input is never modified. On success, the returned buffer contains the
// complete patched message with other schema-visible values preserved.
Result<::cx::Buffer> patch_union(::cx::Bytes message,
                                 const schema::LayoutDocument& layout,
                                 std::string_view root_name,
                                 std::span<const PathElement> path,
                                 std::string_view member_name,
                                 const ::cx::json::value& replacement,
                                 Options options = {});

} // namespace cx::model::capnp::dynamic
