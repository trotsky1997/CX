// SPDX-License-Identifier: Apache-2.0
#include "native_runtime_descriptor_text.hpp"
int main(){const nlohmann::json record=nlohmann::json::object();const auto name=record.at("name").get<std::string>();return cx::native_runtime_descriptor_text_is(record.at("symbol"),name)?42:1;}
