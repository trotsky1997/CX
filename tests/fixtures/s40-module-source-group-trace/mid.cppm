// SPDX-License-Identifier: Apache-2.0
export module multigroup.mid;
import multigroup.base;
extern "C" int mid_value_impl(int n) noexcept;
extern "C" int mid_guard_impl(int n) noexcept;
export extern "C" int mid_value(int n) noexcept { if (base_value(n) != n) return 0; return mid_value_impl(n); }
export extern "C" int mid_guard(int n) noexcept { if (base_guard(n) != 42) return 0; return mid_guard_impl(n); }
