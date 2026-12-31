// SPDX-License-Identifier: Apache-2.0
#include <map>
#include <string>
int main(){std::map<std::string,int> m;const std::string k("k");m.emplace(k,1);return m.at(k);}
