// SPDX-License-Identifier: Apache-2.0
#include <string>
#include <string_view>
int main(){std::string s("a");std::string_view v("b");s.replace(0,1,v);return 0;}
