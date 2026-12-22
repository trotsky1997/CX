// SPDX-License-Identifier: Apache-2.0
#include <array>
#include <iostream>
#include <limits>
#include <vector>
#include <cx/core/bounded.hpp>

namespace {

cx::Result<int> lookup(const std::array<int, 4> &table, int raw) {
    using Index = cx::Bounded<int, 0, 3>;
    auto i = Index::make(raw);
    if (!i)
        return std::unexpected(i.error());
    return cx::at(table, *i);
}

} // namespace

int main() {
    const std::array<int, 4> table{10, 20, 30, 40};
    auto ok_val = lookup(table, 2);
    auto bad_val = lookup(table, 4);
    auto sum = cx::try_add(100, 23);
    auto diff = cx::try_sub(100, 23);
    auto prod = cx::try_mul(6, 7);
    auto quot = cx::try_div(84, 2);
    auto rem = cx::try_mod(85, 2);
    auto ovf = cx::try_add(std::numeric_limits<int>::max(), 1);
    auto min_div = cx::try_div(std::numeric_limits<int>::min(), -1);
    auto cast_ok = cx::try_cast<unsigned>(42);
    auto cast_bad = cx::try_cast<unsigned>(-1);
    auto shl_ok = cx::try_shl(1u, 3);
    auto shl_bad = cx::try_shl(-1, 1);

    if (!ok_val || *ok_val != 30 || bad_val || bad_val.error().code() != "cx.core.out_of_range")
        return 1;
    if (!sum || *sum != 123 || !diff || *diff != 77 || !prod || *prod != 42 || !quot ||
        *quot != 42 || !rem || *rem != 1)
        return 2;
    if (ovf || ovf.error().code() != "cx.core.overflow" || min_div ||
        min_div.error().code() != "cx.core.overflow")
        return 3;
    if (!cast_ok || *cast_ok != 42u || cast_bad ||
        cast_bad.error().code() != "cx.core.out_of_range")
        return 4;
    if (!shl_ok || *shl_ok != 8u || shl_bad || shl_bad.error().code() != "cx.core.invalid_shift")
        return 5;

    std::vector<int> dyn{7, 8, 9};
    auto slot = cx::Bounded<unsigned, 0, 99>::make(1);
    if (!slot)
        return 6;

    int cell_val = 0;
    {
        auto cell = cx::try_at(dyn, *slot);
        if (!cell)
            return 7;
        cell_val = cell->get();
    }

    const auto &cdyn = dyn;
    auto part = cx::slice(cdyn, 1, 2);
    auto tail = cx::slice(cdyn, 3, 0);
    auto bad_slice = cx::slice(cdyn, std::numeric_limits<std::size_t>::max(), 1);
    if (cell_val != 8 || !part || part->size() != 2 || (*part)[1] != 9 || !tail ||
        !tail->empty() || bad_slice || bad_slice.error().code() != "cx.core.out_of_range")
        return 8;

    auto total = cx::try_add(*ok_val, *sum);
    if (!total)
        return 9;

    std::cout << "bounded-app ok " << *total << " " << cell_val << "\n";
    return 0;
}
