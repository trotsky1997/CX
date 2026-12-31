// SPDX-License-Identifier: Apache-2.0
#include "native_sdk_runtime_paths.hpp"
int main(){const nlohmann::json row=nlohmann::json::object();const cx::fs::path p("/sdk/prefix/sysroot/usr/lib/cxc/system");return cx::native_sdk_system_paths_match(row,p)?42:1;}
