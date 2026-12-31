// SPDX-License-Identifier: Apache-2.0
#include <utility>
#include "vendor-value-enum.excerpt.hpp"
using Tag=nlohmann::detail::value_t;
int main(){Tag a=Tag::null;enum class Other:unsigned char{value};Other b=Other::value;std::swap(a,b);}
