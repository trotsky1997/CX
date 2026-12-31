// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "filesystem.hpp"
#include "native_runtime_descriptor_text.hpp"

namespace cx {
inline bool native_sdk_system_paths_match(const nlohmann::json& m,const fs::path& base) {
    return native_runtime_descriptor_text_is(m.at("header"),(base/"include/cxc/system.h").generic_string()) &&
           native_runtime_descriptor_text_is(m.at("includePath"),(base/"include").generic_string()) &&
           native_runtime_descriptor_text_is(m.at("archive"),(base/"libcxrt-system.a").generic_string());
}
inline bool native_sdk_network_paths_match(const nlohmann::json& m,const fs::path& base) {
    return native_runtime_descriptor_text_is(m.at("header"),(base/"include/cxc/network.h").generic_string()) &&
           native_runtime_descriptor_text_is(m.at("includePath"),(base/"include").generic_string()) &&
           native_runtime_descriptor_text_is(m.at("archive"),(base/"libcxrt-loopback.a").generic_string());
}
}
