// SPDX-License-Identifier: Apache-2.0
export module trace.mid;
import trace.join;
export extern "C" int mid_value(int n) noexcept { return join_value(n); }
export extern "C" int mid_guard(int n) noexcept { return join_guard(n); }
