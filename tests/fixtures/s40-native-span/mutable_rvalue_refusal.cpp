// SPDX-License-Identifier: Apache-2.0
#include <span>
#include <array>
int main() {
    std::span<int> rejected(std::array<int,2>{{1,2}});
    return 0;
}
