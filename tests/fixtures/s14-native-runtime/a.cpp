// SPDX-License-Identifier: Apache-2.0
int runtime_auxiliary(bool selected) noexcept {
    if (selected) return 11;
    return 17;
}
int runtime_auxiliary_potentially_throwing(bool selected) {
    if (selected) return 3;
    return 5;
}
int auxiliary() {
    bool admitted = noexcept(runtime_auxiliary(true));
    bool potentially_throwing = noexcept(runtime_auxiliary_potentially_throwing(true));
    int first = runtime_auxiliary(admitted);
    int second = runtime_auxiliary(potentially_throwing);
    if (!admitted) return 1;
    if (potentially_throwing) return 2;
    if (first != 11) return 3;
    if (second != 17) return 4;
    return first;
}
