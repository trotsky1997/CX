// SPDX-License-Identifier: Apache-2.0
extern "C" int base_guard_impl(int n) noexcept { if (n == 42) return 42; return 0; }
