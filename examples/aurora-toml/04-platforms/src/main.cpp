#include <cstdio>

int main() {
#if defined(__aarch64__)
    std::puts("Linux ARM64");
#elif defined(__x86_64__)
    std::puts("Linux x64");
#endif
}
