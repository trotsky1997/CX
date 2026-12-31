// SPDX-License-Identifier: Apache-2.0
export module multigroup.tail;
import multigroup.mid;
extern "C" int tail_value_impl(int n) noexcept;
extern "C" int tail_guard_impl(int n) noexcept;
extern "C" int base_value_impl(int n) noexcept;
export extern "C" int tail_value(int n) noexcept { if (mid_value(n) != n) return 0; if (base_value_impl(n) != n) return 0; return tail_value_impl(n); }
export extern "C" int tail_guard(int n) noexcept { if (mid_guard(n) != 42) return 0; return tail_guard_impl(n); }
