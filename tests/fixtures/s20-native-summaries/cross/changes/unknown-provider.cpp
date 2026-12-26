// SPDX-License-Identifier: Apache-2.0
extern "C" int different_count(const int& input) noexcept {
    if (input == 7) return 42;
    return 17;
}
