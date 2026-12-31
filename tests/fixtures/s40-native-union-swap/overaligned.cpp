// SPDX-License-Identifier: Apache-2.0
#include <utility>
union alignas(16) U{unsigned long value;double real;};
int main(){U a{.value=1},b{.value=2};std::swap(a,b);return 0;}
