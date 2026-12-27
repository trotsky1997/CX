// SPDX-License-Identifier: Apache-2.0
#include <utility>
struct Explicit { explicit Explicit() noexcept {} };
std::pair<Explicit,int> invalid(){return {};}
