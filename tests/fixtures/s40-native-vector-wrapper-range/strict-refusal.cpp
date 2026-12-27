// SPDX-License-Identifier: Apache-2.0
#include "model.hpp"
int main(){const Wrapper w("x",1);std::vector<Value> x(&w,&w+1);return x.empty();}
