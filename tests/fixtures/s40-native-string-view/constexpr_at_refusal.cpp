// SPDX-License-Identifier: Apache-2.0
#include <string_view>
constexpr char invalid = std::string_view("a").at(1);
