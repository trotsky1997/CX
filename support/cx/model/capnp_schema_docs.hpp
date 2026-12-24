// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_schema_layout.hpp"

#include <expected>
#include <string>

namespace cx::model::capnp::schema {

// Generates a Markdown reference from a parsed document and its corresponding
// layout_document result. Declarations are presented in source order, including
// nested declarations. Returns an error for inconsistent document/layout pairs.
std::expected<std::string, Error> generate_markdown(const Document& document,
                                                   const LayoutDocument& layout);

} // namespace cx::model::capnp::schema
