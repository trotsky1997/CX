// SPDX-License-Identifier: Apache-2.0
#include <optional>
struct Large { unsigned char bytes[65]; };
static_assert(sizeof(Large)>64);
std::optional<Large> value;
