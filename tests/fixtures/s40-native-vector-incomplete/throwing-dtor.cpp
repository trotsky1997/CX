// SPDX-License-Identifier: Apache-2.0
#include <vector>
struct ThrowingDtor{~ThrowingDtor() noexcept(false){}};
int main(){std::vector<ThrowingDtor> invalid;return 0;}
