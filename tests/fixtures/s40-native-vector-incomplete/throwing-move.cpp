// SPDX-License-Identifier: Apache-2.0
#include <vector>
struct ThrowingMove{ThrowingMove()=default;ThrowingMove(ThrowingMove&&) noexcept(false){}};
int main(){std::vector<ThrowingMove> invalid;return 0;}
