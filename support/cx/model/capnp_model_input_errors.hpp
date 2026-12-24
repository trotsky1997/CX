// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_model_schema.hpp"
#include "capnp_dynamic_write.hpp"
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cx::model::capnp::schema {

// All strings, values and diagnostics in the report are owned.
struct ModelInputReport {
    std::optional<dynamic::detail::Value> value;
    std::vector<dynamic::Error> errors;
    bool accepted() const noexcept { return value.has_value() && errors.empty(); }
};

struct ModelInputEncoding {
    ModelInputReport input;
    std::optional<::cx::Buffer> message;
    std::optional<dynamic::Error> writer_error;
};

// Required names are canonical root field names. Schema defaults do not imply
// explicit presence. Aliases satisfy presence after resolution.
ModelInputReport normalize_model_input(
    const ::cx::json::value& input, const ModelDescription& description,
    std::string_view root, std::span<const std::string_view> required = {},
    dynamic::Options options = {});

// Owns the normalized input and, on success, the native unpacked message.
// The writer is called only when normalization succeeds.
ModelInputEncoding encode_model_input(
    const ::cx::json::value& input, const ModelDescription& description,
    std::string_view root, std::span<const std::string_view> required = {},
    dynamic::Options options = {});

} // namespace cx::model::capnp::schema
