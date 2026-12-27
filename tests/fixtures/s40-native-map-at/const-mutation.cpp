// SPDX-License-Identifier: Apache-2.0
#include <map>
#include <string>
void bad(const std::map<std::string,int>& m,const std::string& k){m.at(k)=2;}
