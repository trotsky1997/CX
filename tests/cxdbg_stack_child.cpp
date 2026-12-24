// SPDX-License-Identifier: Apache-2.0
// Explicit child fixture for future owned native stack tests. Not run here.
#include <cstdint>
#if defined(_MSC_VER)
#include <intrin.h>
#define CXDBG_NOINLINE __declspec(noinline)
#elif defined(__GNUC__) || defined(__clang__)
#define CXDBG_NOINLINE __attribute__((noinline))
#else
#define CXDBG_NOINLINE
#endif

CXDBG_NOINLINE std::uint64_t leaf(std::uint64_t input) {
    volatile std::uint64_t value=input+1;
#if defined(_MSC_VER) && defined(_M_X64)
    __debugbreak();
#elif defined(__x86_64__)
    __asm__ volatile("int3");
#endif
    return value;
}
CXDBG_NOINLINE std::uint64_t middle(std::uint64_t input) {
    volatile std::uint64_t value=leaf(input)+1; return value;
}
CXDBG_NOINLINE std::uint64_t outer(std::uint64_t input) {
    volatile std::uint64_t value=middle(input)+1; return value;
}
int main() { return outer(1)==4 ? 0 : 1; }
