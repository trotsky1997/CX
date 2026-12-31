// SPDX-License-Identifier: Apache-2.0
#include "native_runtime_descriptor_text.hpp"
#include "filesystem.hpp"
int main(){const cx::fs::path p("/x");const nlohmann::json t(p.generic_string());return cx::native_runtime_descriptor_text_is(t,p.generic_string());}
