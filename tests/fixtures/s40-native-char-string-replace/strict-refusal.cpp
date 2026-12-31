// SPDX-License-Identifier: Apache-2.0
#include <string>
int main(){std::string s("a");const std::string t("b");s.replace(0,1,t);return s[0]=='b'?42:1;}
