// SPDX-License-Identifier: Apache-2.0
#include <array>
#include <cstdint>
#include <cstddef>
#include <cstdio>
#include <span>
#ifdef CX_CORE_HEADER_CONSUMER
#include <cx/core.hpp>
#else
import cx.core;
#endif

using Index = cx::Bounded<int, -2, 9>;
bool populate(cx::StaticVec<int, 4>&, cx::Ring<int, 3>&);
int observe(const cx::StaticVec<int, 4>&, const cx::Ring<int, 3>&,
            const cx::BoundedMatrixView<int>&, Index);

int retained_byte(const cx::Buffer&, Index);

int main() {
    cx::StaticVec<int, 4> values;
    cx::Ring<int, 3> fifo;
    if (!populate(values, fifo)) return 1;
    auto index = *Index::make(1);
    auto invalid = *Index::make(-1);
    auto past = *Index::make(2); // within the type's range, not the vector's live range
    auto v = values.try_at(index);
    auto first = fifo.try_at(0u);
    auto last = fifo.try_at(past);
    if (!v || !first || !last || first->get() != 7 || last->get() != 11) return 2;
    if (values.try_at(invalid) || values.try_at(past) || fifo.try_at(invalid) ||
        fifo.try_at(UINT64_MAX)) return 3;
    v->get() += 11;

    std::array<int, 6> storage{1, 2, -7, 3, 4, -9};
    auto matrix = cx::BoundedMatrixView<int>::make(std::span<int>(storage), 2, 2, 3, 1);
    if (!matrix || matrix->at(invalid, index) || matrix->at(past, index)) return 4;
    auto cell = matrix->at(index, index);
    if (!cell || &cell->get() != &storage[4]) return 5;
    cell->get() = 24;
    auto row = cx::slice(storage, 3, 2);
    if (!row || row->size() != 2 || &(*row)[1] != &cell->get() ||
        cx::slice(storage, 5, 2) || storage[2] != -7 || storage[5] != -9) return 6;
    int seen = observe(values, fifo, *matrix, index);
    if (seen != 42924) return 7;
    auto bytes = cx::Buffer::with_size(4);
    if (bytes.try_at(invalid) || bytes.slice(invalid, 0)) return 8;
    auto middle = bytes.slice(index, past);
    if (!middle || middle->size() != 2) return 9;
    (*middle)[1] = std::byte{42};
    auto copy = bytes.copy_slice(index, past);
    if (!copy) return 10;
    bytes.clear();
    int owned = retained_byte(*copy, index);
    if (owned != 42 || bytes.try_at(index)) return 11;
    std::printf("collections: live=%d fifo=%d,%d matrix=%d identity=%d padding=%d,%d owned=%d\n",
                v->get(), first->get(), last->get(), cell->get(), seen, storage[2], storage[5], owned);
}
