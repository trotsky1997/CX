// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_schema.hpp"
#include <expected>
#include <optional>
#include <string>
#include <vector>

namespace cx::model::capnp::schema {

struct Specialization {
    std::string generic_name;
    std::vector<Type> arguments;
    std::string name;
    std::optional<std::uint64_t> id;
};

struct SpecializationOptions {
    std::size_t max_type_depth=64;
    std::size_t max_type_nodes=65536;
};

// Create a source-level derivative of a top-level generic struct. The caller
// chooses its name and, optionally, its ID. The source document is unchanged.
// Arguments may use scalar types, Text, Data, List, and unambiguous local
// nongeneric declarations. Qualified references and generic applications other
// than List are unsupported. Errors use the relevant declaration or field
// location, since Type has no location of its own.
//
// The result has no generic parameters. Its identity is independent of the
// generic declaration and it makes no claim of standard brand equivalence.
std::expected<Declaration, Error> specialize(
    const Document& document, const Specialization& request,
    SpecializationOptions options={});

} // namespace cx::model::capnp::schema
