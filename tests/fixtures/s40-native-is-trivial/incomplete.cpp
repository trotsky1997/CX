// SPDX-License-Identifier: Apache-2.0
#include <type_traits>
struct Incomplete;
int main(){return std::is_trivial<Incomplete>::value?1:0;}
