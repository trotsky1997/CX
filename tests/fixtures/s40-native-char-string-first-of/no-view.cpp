// SPDX-License-Identifier: Apache-2.0
#include <string>
#include <string_view>
int main(){const std::string owner("abc");const std::string_view set("a");return int(owner.find_first_of(set));}
