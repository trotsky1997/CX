// SPDX-License-Identifier: Apache-2.0
static int stale_result(long raw) {
    if (raw < -2147483648l) return -75;
    if (raw > 2147483647l) return -75;
    raw=2147483648l;
    return static_cast<int>(raw);
}
int main() {
    if (stale_result(17l)==17) return 1;
    return 42;
}
