// SPDX-License-Identifier: Apache-2.0
#include <utility>
union U{unsigned long value;double real;}; union V{unsigned long value;double real;};
int main(){U a{.value=1};V b{.value=2};std::swap(a,b);return 0;}
