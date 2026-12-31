// SPDX-License-Identifier: Apache-2.0
#include <utility>
union U{unsigned int value;float real;};
int main(){U a{.value=1},b{.value=2};std::swap(a,b);return 0;}
