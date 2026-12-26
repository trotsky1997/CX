// SPDX-License-Identifier: Apache-2.0
export module sdk_provider;
import other_provider;
export extern "C" int public_choose(int input) noexcept {
    if (input == 7) return 42;
    return 17;
}
