// SPDX-License-Identifier: Apache-2.0
export module multigroup.base;
extern "C" int base_value_impl(int n) noexcept;
extern "C" int base_guard_impl(int n) noexcept;
export extern "C" int base_value(int n) noexcept { return base_value_impl(n); }
export extern "C" int base_guard(int n) noexcept { return base_guard_impl(n); }
