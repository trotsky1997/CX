// SPDX-License-Identifier: Apache-2.0
#include <string>
#include <string_view>
int main(){const std::string owned("prefix");return owned.starts_with(std::string_view("pre"))?42:1;}
