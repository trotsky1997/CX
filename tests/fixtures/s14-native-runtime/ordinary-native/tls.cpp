// SPDX-License-Identifier: Apache-2.0
thread_local int initialized = 7;
thread_local int zeroed;
int read_initialized() { return initialized; }
int read_zeroed() { return zeroed; }
void update(int first, int second) {
    initialized = first;
    zeroed = second;
}
int main() {
    if (read_initialized() != 7) return 1;
    if (read_zeroed() != 0) return 2;
    update(42, 19);
    if (read_zeroed() != 19) return 3;
    if (read_initialized() != 42) return 4;
    return read_initialized();
}
