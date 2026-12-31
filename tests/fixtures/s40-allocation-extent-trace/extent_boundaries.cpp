// SPDX-License-Identifier: Apache-2.0
#include <cx/checked_allocation_extent.hpp>

// Real allocator extent helper; no memory request is made by this fixture.
static unsigned long observe_extent(unsigned long size, unsigned long overhead) {
    return cx::rt::checked_allocation_extent(size, overhead);
}
int main() {
    if (observe_extent(0ul, 0ul)!=0ul) return 1;
    if (observe_extent(0ul, 31ul)!=31ul) return 2;
    if (observe_extent(1ul, 31ul)!=32ul) return 3;
    if (observe_extent(1ul, 39ul)!=40ul) return 4;
    if (observe_extent(16ul, 31ul)!=47ul) return 5;
    if (observe_extent(8ul, 39ul)!=47ul) return 6;
    if (observe_extent(64ul, 87ul)!=151ul) return 7;
    if (observe_extent(4096ul, 4119ul)!=8215ul) return 8;
    if (observe_extent(9223372036854775807ul, 0ul)!=9223372036854775807ul) return 9;
    if (observe_extent(9223372036854775776ul, 31ul)!=9223372036854775807ul) return 10;
    if (observe_extent(9223372036854775775ul, 31ul)!=9223372036854775806ul) return 11;
    if (observe_extent(9223372036854775777ul, 31ul)!=0ul) return 12;
    if (observe_extent(9223372036854775768ul, 39ul)!=9223372036854775807ul) return 13;
    if (observe_extent(9223372036854775769ul, 39ul)!=0ul) return 14;
    if (observe_extent(9223372036854775720ul, 87ul)!=9223372036854775807ul) return 15;
    if (observe_extent(9223372036854775721ul, 87ul)!=0ul) return 16;
    if (observe_extent(9223372036854771688ul, 4119ul)!=9223372036854775807ul) return 17;
    if (observe_extent(9223372036854771689ul, 4119ul)!=0ul) return 18;
    if (observe_extent(0ul, 9223372036854775807ul)!=9223372036854775807ul) return 19;
    if (observe_extent(1ul, 9223372036854775807ul)!=0ul) return 20;
    if (observe_extent(9223372036854775806ul, 1ul)!=9223372036854775807ul) return 21;
    if (observe_extent(9223372036854775806ul, 2ul)!=0ul) return 22;
    if (observe_extent(9223372036854775808ul, 0ul)!=0ul) return 23;
    if (observe_extent(18446744073709551615ul, 0ul)!=0ul) return 24;
    if (observe_extent(1ul, 18446744073709551615ul)!=0ul) return 25;
    if (observe_extent(18446744073709551615ul, 18446744073709551615ul)!=0ul) return 26;
    if (observe_extent(1ul, 9223372036854775831ul)!=0ul) return 27;
    if (observe_extent(0ul, 9223372036854775808ul)!=0ul) return 28;
    return 42;
}
