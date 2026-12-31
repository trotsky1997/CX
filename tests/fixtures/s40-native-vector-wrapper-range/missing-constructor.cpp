// SPDX-License-Identifier: Apache-2.0
#include "model.hpp"
struct NoConstructor {using value_type=Value;};
int main(){const NoConstructor v[1]{};std::vector<Value> x(v,v+1);return 0;}
