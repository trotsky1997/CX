// SPDX-License-Identifier: Apache-2.0
#include <cx/linux_wait_status.hpp>

// Synthetic status words exercise the genuine production arithmetic helper;
// no subprocess, signal delivery or wait syscall in this fixture.
static int observe_status(int status) {
    return cx::rt::decode_linux_wait_status(status);
}
int main() {
    if (observe_status(0)!=0) return 1; // exit
    if (observe_status(256)!=1) return 2; // exit
    if (observe_status(512)!=2) return 3; // exit
    if (observe_status(1792)!=7) return 4; // exit
    if (observe_status(10752)!=42) return 5; // exit
    if (observe_status(16384)!=64) return 6; // exit
    if (observe_status(32512)!=127) return 7; // exit
    if (observe_status(32768)!=128) return 8; // exit
    if (observe_status(65024)!=254) return 9; // exit
    if (observe_status(65280)!=255) return 10; // exit
    if (observe_status(1)!=129) return 11; // signal
    if (observe_status(2)!=130) return 12; // signal
    if (observe_status(3)!=131) return 13; // signal
    if (observe_status(6)!=134) return 14; // signal
    if (observe_status(9)!=137) return 15; // signal
    if (observe_status(11)!=139) return 16; // signal
    if (observe_status(13)!=141) return 17; // signal
    if (observe_status(14)!=142) return 18; // signal
    if (observe_status(15)!=143) return 19; // signal
    if (observe_status(17)!=145) return 20; // signal
    if (observe_status(19)!=147) return 21; // signal
    if (observe_status(30)!=158) return 22; // signal
    if (observe_status(31)!=159) return 23; // signal
    if (observe_status(64)!=192) return 24; // signal
    if (observe_status(131)!=131) return 25; // core
    if (observe_status(132)!=132) return 26; // core
    if (observe_status(133)!=133) return 27; // core
    if (observe_status(134)!=134) return 28; // core
    if (observe_status(135)!=135) return 29; // core
    if (observe_status(136)!=136) return 30; // core
    if (observe_status(139)!=139) return 31; // core
    if (observe_status(159)!=159) return 32; // core
    if (observe_status(1407)!=2) return 33; // stopped
    if (observe_status(4991)!=2) return 34; // stopped
    if (observe_status(5247)!=2) return 35; // stopped
    if (observe_status(5503)!=2) return 36; // stopped
    if (observe_status(5759)!=2) return 37; // stopped
    if (observe_status(65535)!=2) return 38; // continued
    if (observe_status(66943)!=2) return 39; // stopped high word
    if (observe_status(263551)!=2) return 40; // stopped high word
    return 42;
}
