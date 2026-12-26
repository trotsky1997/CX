// SPDX-License-Identifier: Apache-2.0
int runtime_primary(bool selected) noexcept {
    if (selected) return 42;
    return 17;
}
int runtime_primary_potentially_throwing(bool selected) {
    if (selected) return 3;
    return 5;
}
int main() {
    bool admitted = noexcept(runtime_primary(true));
    bool potentially_throwing = noexcept(runtime_primary_potentially_throwing(true));
    int first = runtime_primary(admitted);
    int second = runtime_primary(potentially_throwing);
    if (!admitted) return 1;
    if (potentially_throwing) return 2;
    if (first != 42) return 3;
    if (second != 17) return 4;
    return first;
}
