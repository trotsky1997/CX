// SPDX-License-Identifier: Apache-2.0
#include <vector>
#include <utility>
struct Incomplete;
void use(std::vector<Incomplete>& v,Incomplete&& x){v.emplace_back(std::move(x));}
int main(){return 0;}
