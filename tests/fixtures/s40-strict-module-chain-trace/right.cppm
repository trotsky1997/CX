// SPDX-License-Identifier: Apache-2.0
export module trace.right;
import trace.base;
export extern "C" int right_value(int n) noexcept { return base_value(n); }
export extern "C" int right_guard(int n) noexcept { return base_guard(n); }
