// SPDX-License-Identifier: Apache-2.0
// Explicit local fixture for the native owned-child instruction breakpoint test.

extern "C" __declspec(dllexport) __declspec(noinline) void owned_breakpoint_site() {
    // Keep a concrete, callable instruction site in the exported function.
    volatile int marker = 0;
    marker = marker + 1;
    (void)marker;
}

int main() {
    owned_breakpoint_site();
    owned_breakpoint_site();
    owned_breakpoint_site();
    return 0;
}
