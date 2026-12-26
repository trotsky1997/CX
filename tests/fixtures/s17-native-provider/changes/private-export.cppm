// SPDX-License-Identifier: Apache-2.0
export module sdk_provider;
export static int private_choose(int input) noexcept {
    if (input == 7) return 42;
    return 17;
}
export extern "C" int public_choose(int input) noexcept {
    return private_choose(input);
}
