// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_schema.hpp"
#include "codec.hpp"

#include <string>

namespace cx::model::capnp::schema {

// Export the source-level schema as an owning JSON value. IDs are fixed-width
// hexadecimal strings, and absent optional values are represented by null.
// Arrays retain the order of the corresponding AST vectors. Locations use
// the parser's byte offsets and one-based lines and columns.
::cx::json::value schema_json(const Document& document);

// Serialize the same representation using the project's JSON writer.
std::string schema_json_text(const Document& document);

} // namespace cx::model::capnp::schema
