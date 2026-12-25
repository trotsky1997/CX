// SPDX-License-Identifier: Apache-2.0
int main() {
    const int owner = 42;
    {
        const int& ref = owner;
        int observed = ref;
        if (observed != 42) return 1;
    }
    return 42;
}
