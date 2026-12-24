// SPDX-License-Identifier: Apache-2.0
#include "capnp_dynamic_union_patch.hpp"

#include <string>
#include <vector>

namespace cx::model::capnp::dynamic {

Result<::cx::Buffer> patch_union(::cx::Bytes message,
                                 const schema::LayoutDocument& layout,
                                 std::string_view root_name,
                                 std::span<const PathElement> path,
                                 std::string_view member_name,
                                 const ::cx::json::value& replacement,
                                 Options options) {
    // The general dynamic patcher already resolves union membership against the
    // schema, changes the active discriminant, removes the previous alternative,
    // and encodes the selected value with normal schema defaults. Appending the
    // alternative to the caller's structure path reuses that owning operation.
    std::vector<PathElement> union_path;
    union_path.reserve(path.size() + 1);
    union_path.insert(union_path.end(), path.begin(), path.end());
    union_path.emplace_back(std::string(member_name));
    return patch(message, layout, root_name, union_path, replacement, options);
}

} // namespace cx::model::capnp::dynamic
