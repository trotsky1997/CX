// SPDX-License-Identifier: Apache-2.0
#include "native_runtime_descriptor_text.hpp"
#include "filesystem.hpp"
int main(){const nlohmann::json h=nlohmann::json::object();const cx::fs::path include("/sdk/prefix/sysroot/usr/lib/cxc/core-headers/include");return cx::native_runtime_descriptor_text_is(h.at("path"),include.generic_string())?42:1;}
