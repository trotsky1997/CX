// SPDX-License-Identifier: Apache-2.0
#include <utility>
struct Explicit { explicit Explicit(int) noexcept {} };
std::pair<Explicit,int> invalid(){return {42,7};}
