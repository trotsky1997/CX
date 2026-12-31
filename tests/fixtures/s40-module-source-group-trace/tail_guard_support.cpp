// SPDX-License-Identifier: Apache-2.0
extern "C" int tail_guard_impl(int n) noexcept { if (n == 42) return 42; return 0; }
