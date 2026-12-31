// SPDX-License-Identifier: Apache-2.0
static unsigned long stale_end(unsigned long total, unsigned long offset, unsigned long count) {
    if (offset==0ul || offset>total) return 0ul;
    if (count>total-offset) return 0ul;
    offset=18446744073709551615ul;
    return offset+count;
}
int main() {
    if (stale_end(2ul,1ul,1ul)==2ul) return 1;
    return 42;
}
