// SPDX-License-Identifier: Apache-2.0
#include "native_runtime_descriptor_text.hpp"
int main(){const std::string expected("path");nlohmann::json actual(expected);return cx::native_runtime_descriptor_text_is(actual,expected)?42:1;}
