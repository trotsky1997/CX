// SPDX-License-Identifier: Apache-2.0
#include "native_sdk_module_paths.hpp"
int main(){const nlohmann::json row=nlohmann::json::object();const cx::fs::path p("/sdk/prefix/sysroot/usr/lib/cxc/modules");return cx::native_sdk_core_module_paths_match(row,p)?42:1;}
