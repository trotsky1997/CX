// SPDX-License-Identifier: Apache-2.0
#include <type_traits>
#include <string>
static_assert(std::is_same<typename std::add_pointer<const std::string&>::type,std::string*>::value);
int main(){return 0;}
