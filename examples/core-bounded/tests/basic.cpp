// SPDX-License-Identifier: Apache-2.0
import std;
import cx.core;

int main() {
    static_assert(cx::integer<int>);
    static_assert(!cx::integer<bool>);

    const std::array<int, 3> table{4, 8, 12};
    auto idx = cx::Bounded<int, 0, 2>::make(2);
    if (!idx || cx::at(table, *idx) != 12)
        return 1;

    auto overflow = cx::try_add(std::numeric_limits<int>::max(), 1);
    if (overflow || overflow.error() != cx::Error::overflow(cx::CoreOperation::try_add))
        return 2;

    auto bad_shift = cx::try_shl(-1, 1);
    if (bad_shift || bad_shift.error().code() != "cx.core.invalid_shift")
        return 3;

    auto narrow = cx::try_cast<std::uint8_t>(-1);
    if (narrow || narrow.error().code() != "cx.core.out_of_range")
        return 4;

    std::vector<int> dyn{10, 20, 30};
    auto tail = cx::slice(dyn, 3, 0);
    if (!tail || !tail->empty())
        return 5;

    auto oob = cx::try_at(dyn, 3);
    if (oob || oob.error() != cx::Error::out_of_range(cx::CoreOperation::try_at))
        return 6;

    return cx::ok() ? 0 : 7;
}
