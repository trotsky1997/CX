// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "filesystem.hpp"
#include "native_runtime_descriptor_text.hpp"

namespace cx {
inline bool native_sdk_component_available(const nlohmann::json& c,const char* kind,
                                           const fs::path& location) {
    return c.at("available")==true && c.at("kind")==kind &&
           native_runtime_descriptor_text_is(c.at("path"),location.generic_string());
}
}
