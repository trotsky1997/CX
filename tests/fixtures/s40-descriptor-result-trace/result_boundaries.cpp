// SPDX-License-Identifier: Apache-2.0
#include <cx/checked_descriptor_result.hpp>

// Actual production descriptor result helper; no descriptor syscall here.
static int observe_result(long raw) {
    return cxc_native_descriptor::checked_descriptor_result(raw);
}
int main() {
    if (observe_result(0l)!=0) return 1;
    if (observe_result(1l)!=1) return 2;
    if (observe_result(2l)!=2) return 3;
    if (observe_result(3l)!=3) return 4;
    if (observe_result(17l)!=17) return 5;
    if (observe_result(1024l)!=1024) return 6;
    if (observe_result(65535l)!=65535) return 7;
    if (observe_result(2147483646l)!=2147483646) return 8;
    if (observe_result(2147483647l)!=2147483647) return 9;
    if (observe_result(-2147483648l)!=(-2147483647 - 1)) return 10;
    if (observe_result(-2147483647l)!=-2147483647) return 11;
    if (observe_result(-1l)!=-1) return 12;
    if (observe_result(-2l)!=-2) return 13;
    if (observe_result(-4l)!=-4) return 14;
    if (observe_result(-9l)!=-9) return 15;
    if (observe_result(-22l)!=-22) return 16;
    if (observe_result(-75l)!=-75) return 17;
    if (observe_result(-110l)!=-110) return 18;
    if (observe_result(-125l)!=-125) return 19;
    if (observe_result(-4095l)!=-4095) return 20;
    if (observe_result(-4096l)!=-4096) return 21;
    if (observe_result(2147483648l)!=-75) return 22;
    if (observe_result(2147483649l)!=-75) return 23;
    if (observe_result(-2147483649l)!=-75) return 24;
    if (observe_result(-2147483650l)!=-75) return 25;
    if (observe_result(9223372036854775806l)!=-75) return 26;
    if (observe_result(9223372036854775807l)!=-75) return 27;
    if (observe_result(-9223372036854775807l)!=-75) return 28;
    return 42;
}
