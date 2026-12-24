// SPDX-License-Identifier: Apache-2.0
// Freestanding PE/PDB fixture for the owned DAP source breakpoint session.
extern "C" __declspec(noinline) int cxdap_source_site(int input) {
    volatile int result = input * 2 + 1; // Source breakpoint
    return result;
}

extern "C" int mainCRTStartup() {
    const int first = cxdap_source_site(2);
    const int second = cxdap_source_site(7);
    const int third = cxdap_source_site(11);
    return first == 5 && second == 15 && third == 23 ? 0 : 1;
}
