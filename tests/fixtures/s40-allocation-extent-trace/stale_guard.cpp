// SPDX-License-Identifier: Apache-2.0
static unsigned long stale_extent(unsigned long size, unsigned long overhead) {
    if (size > 9223372036854775807ul) return 0ul;
    if (overhead > 9223372036854775807ul-size) return 0ul;
    size=9223372036854775807ul;
    return size+overhead;
}
int main() {
    if (stale_extent(1ul,1ul)==9223372036854775807ul) return 1;
    return 42;
}
