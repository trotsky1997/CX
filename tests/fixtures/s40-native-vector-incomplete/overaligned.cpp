// SPDX-License-Identifier: Apache-2.0
#include <vector>
struct alignas(32) Wide {int value;};
int main(){std::vector<Wide> invalid;return 0;}
