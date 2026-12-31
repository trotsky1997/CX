// SPDX-License-Identifier: Apache-2.0
#include "model.hpp"
struct Wrong {using value_type=int;};
int main(){const Wrong v[1]{};std::vector<Value> x(v,v+1);return 0;}
