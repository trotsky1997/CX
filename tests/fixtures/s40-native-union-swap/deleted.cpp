// SPDX-License-Identifier: Apache-2.0
#include <utility>
union U{const unsigned long immutable;double real;};
int main(){U a{.immutable=1},b{.immutable=2};std::swap(a,b);return 0;}
