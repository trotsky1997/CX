// SPDX-License-Identifier: Apache-2.0
// Compile-only: value is outside the represented signed int range.
int auxiliary() {
    int narrowed = 4294967295u;
    return 0;
}
