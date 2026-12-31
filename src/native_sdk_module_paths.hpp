// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "filesystem.hpp"
#include "native_runtime_descriptor_text.hpp"

namespace cx {
inline bool native_sdk_module_paths_match(const nlohmann::json& m,const fs::path& base) {
    return native_runtime_descriptor_text_is(m.at("bmi"),(base/"cx.sdk.bmi").generic_string()) &&
           native_runtime_descriptor_text_is(m.at("obj"),(base/"cx.sdk.obj").generic_string());
}
inline bool native_sdk_core_module_paths_match(const nlohmann::json& m,const fs::path& base) {
    return native_runtime_descriptor_text_is(m.at("bmi"),(base/"cx.core.bmi").generic_string()) &&
           native_runtime_descriptor_text_is(m.at("obj"),(base/"cx.core.obj").generic_string());
}
}
