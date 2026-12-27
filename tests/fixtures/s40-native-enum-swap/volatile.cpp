// SPDX-License-Identifier: Apache-2.0
#include <utility>
#include "vendor-value-enum.excerpt.hpp"
using Tag=nlohmann::detail::value_t;
int main(){volatile Tag a=Tag::null,b=Tag::discarded;std::swap(a,b);}
