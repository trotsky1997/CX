#pragma once

#include "capnp_schema.hpp"

#include <expected>
#include <string>

namespace cx::model::capnp::schema {

// Emits canonical IDL syntax from the supplied descriptor. This validates
// source-level names, IDs, ordinals, and supported default expressions; it
// does not assert physical schema-evolution compatibility.
std::expected<std::string, Error> emit(const Document& document);

} // namespace cx::model::capnp::schema
