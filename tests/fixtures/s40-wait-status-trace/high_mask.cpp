// SPDX-License-Identifier: Apache-2.0
static int unchecked_signal(int status) {
    int signal=status & 2147483647;
    return 128+signal;
}
int main() {
    if (unchecked_signal(0)!=128) return 1;
    return 42;
}
