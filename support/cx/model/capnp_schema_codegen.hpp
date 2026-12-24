#pragma once

#include "capnp_schema.hpp"

#include <expected>
#include <string>
#include <string_view>

namespace cx::model::capnp::schema {

// Generates standalone owning C++23 data types and explicit source metadata.
// Ordinals are preserved as metadata only; they do not describe wire slots.
std::expected<std::string, Error> generate_cpp(const Document& document,
                                               std::string_view cpp_namespace);

} // namespace cx::model::capnp::schema
