// SPDX-License-Identifier: Apache-2.0
export module trace.join;
import trace.left;
import trace.right;
export extern "C" int join_value(int n) noexcept { if (left_value(n) != n) return 0; return right_value(n); }
export extern "C" int join_guard(int n) noexcept { if (left_guard(n) != 42) return 0; return right_guard(n); }
