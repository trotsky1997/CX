// SPDX-License-Identifier: Apache-2.0
#include <cx/core/ring.hpp>
// Compile-only: mutating the slot while its successful loan is live is forbidden (CX2008).
int bad() {
    cx::Ring<int,1> fifo;
    if(!fifo.try_emplace(42)) return 1;
    auto loan=fifo.try_at(0);
    if(!loan) return 2;
    if(!fifo.discard_front()) return 3;
    return loan->get();
}
