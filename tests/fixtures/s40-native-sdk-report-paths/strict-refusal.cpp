// SPDX-License-Identifier: Apache-2.0
#include "native_runtime_descriptor_text.hpp"
#include "filesystem.hpp"
int main(){const cx::fs::path p("/sdk");const nlohmann::json report=nlohmann::json::object();return cx::native_runtime_descriptor_text_is(report.at("root"),p.generic_string());}
