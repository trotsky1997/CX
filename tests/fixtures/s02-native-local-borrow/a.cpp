// SPDX-License-Identifier: Apache-2.0
// This independently compiled lexical borrow witness is linked, not called.
int auxiliary() {
    const int owner = 7;
    {
        const int& ref = owner;
        int observed = ref;
        if (observed != 7) return 1;
    }
    return 11;
}
