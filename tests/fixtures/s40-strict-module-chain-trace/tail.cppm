// SPDX-License-Identifier: Apache-2.0
export module trace.tail;
import trace.mid;
import trace.base;
export extern "C" int tail_value(int n) noexcept { if (base_guard(n) != 42) return 0; return mid_value(n); }
export extern "C" int tail_guard(int n) noexcept { return mid_guard(n); }
