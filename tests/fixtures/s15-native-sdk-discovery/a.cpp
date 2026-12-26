// SPDX-License-Identifier: Apache-2.0
int sdk_auxiliary(bool selected) noexcept {
    if (selected) return 11;
    return 17;
}
int auxiliary() {
    bool supported = noexcept(sdk_auxiliary(true));
    int first = sdk_auxiliary(supported);
    int second = sdk_auxiliary(false);
    if (!supported) return 1;
    if (first != 11) return 2;
    if (second != 17) return 3;
    return first;
}
