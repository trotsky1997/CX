// SPDX-License-Identifier: Apache-2.0
#include <iterator>
struct Missing {};
int main(){Missing a;std::begin(a);return 0;}
