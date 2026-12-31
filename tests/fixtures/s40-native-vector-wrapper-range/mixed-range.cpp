// SPDX-License-Identifier: Apache-2.0
#include "model.hpp"
int main(){Wrapper w("x",1);const Wrapper* p=&w;std::vector<Value> x(&w,p+1);return 0;}
