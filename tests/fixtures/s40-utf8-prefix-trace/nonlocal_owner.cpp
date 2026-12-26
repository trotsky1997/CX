// SPDX-License-Identifier: Apache-2.0
#include "support/utf8_prefix_length.h"
static unsigned char namespace_bytes[4]={0xf0,0x90,0x80,0x80};
int main() {
    if (utf8_prefix_length(namespace_bytes,4u)==4u) return 42;
    return 1;
}
