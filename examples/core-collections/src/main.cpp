// SPDX-License-Identifier: Apache-2.0
import cx.core;

int main() {
    cx::StaticVec<int, 2> values;
    if (!values.try_push(10) || !values.try_push(20)) return 1;
    auto full = values.try_push(30);
    if (full || full.error() != cx::StaticVecError::full ||
        cx::error_code(full.error()).compare("cx.core.full") != 0) return 2;
    {
        auto first = values.try_at(0);
        if (!first || first->get() != 10) return 3;
    }
    auto last = values.try_pop();
    if (!last || *last != 20 || values.size() != 1) return 4;

    cx::Ring<int, 3> fifo;
    if (!fifo.try_push(1) || !fifo.try_push(2) || !fifo.try_push(3)) return 5;
    auto ring_full = fifo.try_push(4);
    if (ring_full || ring_full.error() != cx::RingError::full ||
        cx::error_code(ring_full.error()).compare("cx.core.full") != 0) return 6;
    {
        auto first = fifo.try_front();
        if (!first || first->get() != 1) return 7;
    }
    auto first = fifo.try_pop();
    if (!first || *first != 1 || !fifo.try_push(4)) return 8;
    {
        auto next = fifo.try_front();
        if (!next || next->get() != 2) return 9;
    }
    auto second = fifo.try_pop();
    auto third = fifo.try_pop();
    auto wrapped = fifo.try_pop();
    if (!second || !third || !wrapped || *second != 2 || *third != 3 || *wrapped != 4)
        return 10;
    return fifo.empty() && !fifo.try_pop() ? 0 : 11;
}
