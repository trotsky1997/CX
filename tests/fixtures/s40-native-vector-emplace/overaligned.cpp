// SPDX-License-Identifier: Apache-2.0
#include <vector>
#include <utility>
struct alignas(32) Wide {int value;};
void use(std::vector<Wide>& v,Wide&& x){v.emplace_back(std::move(x));}
int main(){return 0;}
