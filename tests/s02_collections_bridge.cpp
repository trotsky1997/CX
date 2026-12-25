// SPDX-License-Identifier: Apache-2.0
#include <cx/core.hpp>
#include <span>

// This translation unit deliberately uses only installed headers; its caller can
// import cx.core. C++ linkage checks the identity of the concrete public types.
bool populate(cx::StaticVec<int, 4>& values, cx::Ring<int, 3>& fifo) {
    if (!values.try_push(10) || !values.try_push(31)) return false;
    if (!fifo.try_push(5) || !fifo.try_push(7) || !fifo.try_push(9)) return false;
    if (fifo.try_push(13) || !fifo.discard_front() || !fifo.try_push(11)) return false;
    return true;
}
int observe(const cx::StaticVec<int, 4>& v, const cx::Ring<int, 3>& fifo,
            const cx::BoundedMatrixView<int>& m, cx::Bounded<int, -2, 9> index) {
    auto x = v.try_at(index);
    auto y = fifo.try_at(index);
    auto z = m.at(index, index);
    return x && y && z ? 1000*x->get() + 100*y->get() + z->get() : -1;
}
int retained_byte(const cx::Buffer& copy, cx::Bounded<int, -2, 9> index) {
    auto found = copy.try_at(index);
    return found ? std::to_integer<int>(found->get()) : -1;
}
