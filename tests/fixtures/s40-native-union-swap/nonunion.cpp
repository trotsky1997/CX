// SPDX-License-Identifier: Apache-2.0
#include <utility>
struct S{unsigned long value;};
int main(){S a{1},b{2};std::swap(a,b);return 0;}
