// SPDX-License-Identifier: Apache-2.0
#include <vector>
#include <utility>
struct Throwing {Throwing(Throwing&&) noexcept(false){}};
void use(std::vector<Throwing>& v,Throwing&& x){v.emplace_back(std::move(x));}
int main(){return 0;}
