// SPDX-License-Identifier: Apache-2.0
export module trace.base;
import trace.tail;
export extern "C" int base_value(int n) noexcept { return tail_value(n); }
export extern "C" int base_guard(int n) noexcept { return tail_guard(n); }
