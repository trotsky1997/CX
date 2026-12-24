// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_schema_constants.hpp"

namespace cx::model::capnp::schema {

struct PointerConstantOptions {
    std::size_t max_source_bytes=2*1024*1024;
    std::size_t max_depth=64;
    std::size_t max_values=100000;
    std::size_t max_bytes=2*1024*1024;
};

// An owning, schema-typed value. Struct elements and names contain only
// explicitly assigned fields. Omitted fields retain their layout defaults.
// Scalar elements use the same wire bits as DefaultValue in the layout API.
struct ResolvedPointerConstant {
    ResolvedType type;
    DefaultValue value;
};

// Resolves an explicit pointer literal using a single local schema layout.
// Named constant references, imports and capabilities are unsupported.
ConstantResult<ResolvedPointerConstant> resolve_pointer_constant(
    const ConstantDeclaration& constant, const LayoutDocument& layout,
    PointerConstantOptions options={});

} // namespace cx::model::capnp::schema
