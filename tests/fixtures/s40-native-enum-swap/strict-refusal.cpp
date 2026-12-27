// SPDX-License-Identifier: Apache-2.0
#include <utility>
#include "vendor-value-enum.excerpt.hpp"
using Tag=nlohmann::detail::value_t;
int main(){Tag a=Tag::null,b=Tag::discarded;std::swap(a,b);return a==Tag::discarded&&b==Tag::null?42:1;}
