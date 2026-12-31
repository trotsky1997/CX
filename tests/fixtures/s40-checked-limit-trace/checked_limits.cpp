// SPDX-License-Identifier: Apache-2.0
#include "support/checked_u32_limit.h"

// Actual production helper is called with a scalar parameter, not replaced
// by a local reimplementation or a compile-time table.
static unsigned int observe_limit(unsigned long value) {
    return checked_u32_limit(value);
}
int main() {
    if (observe_limit(0ul) != 0u) return 1;
    if (observe_limit(1ul) != 1u) return 2;
    if (observe_limit(2ul) != 2u) return 3;
    if (observe_limit(8ul) != 8u) return 4;
    if (observe_limit(16ul) != 16u) return 5;
    if (observe_limit(256ul) != 256u) return 6;
    if (observe_limit(1024ul) != 1024u) return 7;
    if (observe_limit(4096ul) != 4096u) return 8;
    if (observe_limit(65535ul) != 65535u) return 9;
    if (observe_limit(65536ul) != 65536u) return 10;
    if (observe_limit(1000000ul) != 1000000u) return 11;
    if (observe_limit(2147483647ul) != 2147483647u) return 12;
    if (observe_limit(2147483648ul) != 2147483648u) return 13;
    if (observe_limit(4294967294ul) != 4294967294u) return 14;
    if (observe_limit(4294967295ul) != 4294967295u) return 15;
    if (observe_limit(4294967296ul) != 0u) return 16;
    if (observe_limit(4294967297ul) != 0u) return 17;
    if (observe_limit(8589934591ul) != 0u) return 18;
    if (observe_limit(9223372036854775807ul) != 0u) return 19;
    if (observe_limit(9223372036854775808ul) != 0u) return 20;
    if (observe_limit(18446744073709551615ul) != 0u) return 21;
    return 42;
}
