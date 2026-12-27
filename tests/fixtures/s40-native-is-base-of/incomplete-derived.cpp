// SPDX-License-Identifier: Apache-2.0
#include <type_traits>
struct Base {};
struct Incomplete;
int main(){return std::is_base_of<Base,Incomplete>::value?1:0;}
