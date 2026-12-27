// SPDX-License-Identifier: Apache-2.0
#include "model.hpp"
struct Unrelated {};
int main(){const Unrelated v[1]{};std::vector<Value> x(v,v+1);return 0;}
