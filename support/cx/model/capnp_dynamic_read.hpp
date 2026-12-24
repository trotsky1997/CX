// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "capnp_dynamic_write.hpp"

namespace cx::model::capnp::dynamic {
// Decode a complete ordinary message using the declared root type. The
// result owns its values. Null pointers without explicit defaults become null.
Result<::cx::json::value> decode(::cx::Bytes message,
                                const schema::LayoutDocument& layout,
                                std::string_view root_name, Options options = {});
namespace detail {
// Shared schema-default materialization for owning dynamic transformations.
Result<::cx::json::value> decode_default(const schema::ResolvedType&,const schema::DefaultValue&,
    const schema::LayoutDocument&,Options options={},std::string path="$",std::size_t depth=0);
}
}

