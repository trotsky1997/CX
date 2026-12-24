// SPDX-License-Identifier: Apache-2.0
[[gnu::noinline]] int owned_trap_site(int value) {
    asm volatile("int3" ::: "memory");
    volatile int next = value + 1;
    return next;
}

int main() {
    return owned_trap_site(41) == 42 ? 0 : 1;
}
