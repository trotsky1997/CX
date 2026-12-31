// SPDX-License-Identifier: Apache-2.0
#include "native_sdk_component_available.hpp"
int main(){const nlohmann::json row=nlohmann::json::object();const cx::fs::path p("/sdk/prefix");return cx::native_sdk_component_available(row,"directory",p)?42:1;}
