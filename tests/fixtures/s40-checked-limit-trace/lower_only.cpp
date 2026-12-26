// SPDX-License-Identifier: Apache-2.0
static unsigned int lower_only(unsigned long value) {
    if (value == 0ul) return 0u;
    return static_cast<unsigned int>(value);
}
int main() {
    if (lower_only(4294967296ul) != 0u) return 1;
    return 42;
}
