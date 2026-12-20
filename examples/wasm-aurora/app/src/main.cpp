// SPDX-License-Identifier: Apache-2.0
#if !defined(__wasm__) || defined(__wasi__)
#include <print>
#endif
import aurora.math;

#if defined(__wasm__) && !defined(__wasi__)
extern "C" unsigned blend(unsigned a, unsigned b, unsigned weight) {
    return aurora::blend(a, b, weight);
}
#else
int main() { std::println("aurora {}", aurora::blend(16, 240, 128)); }
#endif
