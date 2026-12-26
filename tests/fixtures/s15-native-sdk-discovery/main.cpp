// SPDX-License-Identifier: Apache-2.0
int sdk_primary(bool selected) noexcept {
    if (selected) return 42;
    return 17;
}
int main() {
    bool supported = noexcept(sdk_primary(true));
    int first = sdk_primary(supported);
    int second = sdk_primary(false);
    if (!supported) return 1;
    if (first != 42) return 2;
    if (second != 17) return 3;
    return first;
}
