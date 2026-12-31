// SPDX-License-Identifier: Apache-2.0
#include <type_traits>
struct Throwing { Throwing& operator=(Throwing&&) noexcept(false); };
static_assert(std::is_nothrow_move_assignable<Throwing>::value);
