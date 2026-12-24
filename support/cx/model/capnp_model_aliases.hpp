// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "capnp_model_schema.hpp"
#include "capnp_dynamic_write.hpp"

namespace cx::model::capnp::schema {
dynamic::Result<::cx::json::value> apply_model_aliases(
    const ::cx::json::value& input, const ModelDescription& description);

// Uses the model's explicit schema and stable field ordinals. The description
// must own a complete document; aliases are resolved before native encoding.
dynamic::Result<::cx::Buffer> encode_model_with_aliases(
    const ::cx::json::value& input, const ModelDescription& description,
    std::string_view root, dynamic::Options options = {});
}
