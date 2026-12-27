// SPDX-License-Identifier: Apache-2.0
#include <type_traits>
#include <cstdint>
#include <cstring>
static_assert(std::is_trivial<char>::value);
int main(int n,char**){std::uint8_t x=static_cast<std::uint8_t>(n);char y;std::memcpy(&y,&x,1);return y;}
