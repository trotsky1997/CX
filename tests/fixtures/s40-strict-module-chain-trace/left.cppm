// SPDX-License-Identifier: Apache-2.0
export module trace.left;
import trace.base;
export extern "C" int left_value(int n) noexcept { return base_value(n); }
export extern "C" int left_guard(int n) noexcept { return base_guard(n); }
