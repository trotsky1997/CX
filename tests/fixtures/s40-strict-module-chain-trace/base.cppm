// SPDX-License-Identifier: Apache-2.0
export module trace.base;
export extern "C" int base_value(int n) noexcept { return n; }
export extern "C" int base_guard(int n) noexcept { if (n == 42) return 42; return 0; }
