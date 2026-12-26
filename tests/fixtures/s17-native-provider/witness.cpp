// SPDX-License-Identifier: Apache-2.0
// Ordinary C ABI witness only; deliberately no import.
extern "C" int public_choose(int input) noexcept;
int main() {
    int first = public_choose(7);
    int second = public_choose(8);
    if (first != 42) return 1;
    if (second != 17) return 2;
    return first;
}
