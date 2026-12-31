// SPDX-License-Identifier: Apache-2.0
#include "support/checked_input_range_end.h"

// Actual production arithmetic helper, not a vector or pointer operation.
static unsigned long observe_range(unsigned long total, unsigned long offset, unsigned long count) {
    return cxc::interpretation::checked_input_range_end(total, offset, count);
}
int main() {
    if (observe_range(0ul, 0ul, 0ul)!=0ul) return 1;
    if (observe_range(0ul, 1ul, 0ul)!=0ul) return 2;
    if (observe_range(1ul, 0ul, 1ul)!=0ul) return 3;
    if (observe_range(1ul, 1ul, 0ul)!=1ul) return 4;
    if (observe_range(1ul, 1ul, 1ul)!=0ul) return 5;
    if (observe_range(2ul, 1ul, 1ul)!=2ul) return 6;
    if (observe_range(2ul, 1ul, 2ul)!=0ul) return 7;
    if (observe_range(2ul, 2ul, 0ul)!=2ul) return 8;
    if (observe_range(10ul, 3ul, 0ul)!=3ul) return 9;
    if (observe_range(10ul, 3ul, 7ul)!=10ul) return 10;
    if (observe_range(10ul, 3ul, 8ul)!=0ul) return 11;
    if (observe_range(10ul, 10ul, 0ul)!=10ul) return 12;
    if (observe_range(10ul, 11ul, 0ul)!=0ul) return 13;
    if (observe_range(256ul, 1ul, 255ul)!=256ul) return 14;
    if (observe_range(256ul, 256ul, 0ul)!=256ul) return 15;
    if (observe_range(256ul, 256ul, 1ul)!=0ul) return 16;
    if (observe_range(65535ul, 17ul, 65518ul)!=65535ul) return 17;
    if (observe_range(65535ul, 17ul, 65519ul)!=0ul) return 18;
    if (observe_range(18446744073709551615ul, 1ul, 18446744073709551614ul)!=18446744073709551615ul) return 19;
    if (observe_range(18446744073709551615ul, 1ul, 18446744073709551615ul)!=0ul) return 20;
    if (observe_range(18446744073709551615ul, 18446744073709551615ul, 0ul)!=18446744073709551615ul) return 21;
    if (observe_range(18446744073709551615ul, 18446744073709551615ul, 2ul)!=0ul) return 22;
    if (observe_range(18446744073709551615ul, 18446744073709551614ul, 1ul)!=18446744073709551615ul) return 23;
    if (observe_range(18446744073709551615ul, 18446744073709551614ul, 3ul)!=0ul) return 24;
    if (observe_range(18446744073709551614ul, 18446744073709551615ul, 0ul)!=0ul) return 25;
    if (observe_range(18446744073709551614ul, 18446744073709551614ul, 0ul)!=18446744073709551614ul) return 26;
    if (observe_range(18446744073709551614ul, 1ul, 18446744073709551613ul)!=18446744073709551614ul) return 27;
    if (observe_range(18446744073709551614ul, 1ul, 18446744073709551614ul)!=0ul) return 28;
    if (observe_range(18446744073709551615ul, 0ul, 18446744073709551615ul)!=0ul) return 29;
    if (observe_range(18446744073709551615ul, 9223372036854775808ul, 9223372036854775807ul)!=18446744073709551615ul) return 30;
    return 42;
}
