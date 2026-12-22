// SPDX-License-Identifier: Apache-2.0
import std;
import cx.core;

namespace {

using Slot = cx::Bounded<int, 0, 3>;

cx::Result<int> scaled_lookup(const std::array<int, 4> &weights, int raw_index, int factor) {
    auto index = Slot::make(raw_index);
    if (!index)
        return std::unexpected(index.error());
    const int weight = cx::at(weights, *index);
    return cx::try_mul(weight, factor);
}

cx::Result<void> check_sum_matches(std::span<const int> values, int expected) {
    int total = 0;
    for (int v : values) {
        auto next = cx::try_add(total, v);
        if (!next)
            return std::unexpected(next.error());
        total = *next;
    }
    if (total != expected)
        return std::unexpected(cx::Error::out_of_range());
    return cx::ok();
}

} // namespace

int main() {
    const std::array<int, 4> weights{10, 20, 30, 40};
    auto hit = scaled_lookup(weights, 2, 5);
    if (!hit || *hit != 150)
        return 1;

    auto miss = scaled_lookup(weights, 4, 5);
    if (miss || miss.error().kind() != cx::ErrorCode::out_of_range ||
        miss.error().operation_id() != cx::CoreOperation::bounded_make)
        return 2;

    const std::vector<int> values{3, 7, 11, 13};
    auto slot = Slot::make(1);
    if (!slot)
        return 3;
    auto cell = cx::try_at(values, *slot);
    if (!cell || cell->get() != 7)
        return 4;

    auto window = cx::slice(values, 1, 2);
    if (!window || window->size() != 2)
        return 5;
    auto checked = check_sum_matches(*window, 18);
    if (!checked)
        return 6;

    auto div0 = cx::try_div(10, 0);
    if (div0 || div0.error().code() != "cx.core.division_by_zero")
        return 7;

    std::cout << "core-bounded ok value=" << *hit << " cell=" << cell->get()
              << " slice_sum=18 miss=" << miss.error().code() << "\n";
    return 0;
}
