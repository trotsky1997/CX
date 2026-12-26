// SPDX-License-Identifier: Apache-2.0
extern "C" int choose_count(const int& input) noexcept;
int relay_count(const int& input) noexcept {
    int first = choose_count(input);
    int repeated = choose_count(input);
    if (first != repeated) return 1;
    return first;
}
int main() {
    const int owner = 42;
    const int other = 17;
    int first = relay_count(owner);
    int second = relay_count(other);
    if (first != 42) return 1;
    if (second != 17) return 2;
    return first;
}
