#include "cx/gpui/accessibility_selection.hpp"

#include <array>
#include <cassert>
#include <cstdint>
#include <vector>

namespace {
using cx::gpui::SelectionChangeMode;
using cx::gpui::apply_selection_change;

void range_extension_uses_order_and_anchor() {
    constexpr std::array<std::uint64_t, 5> order{10, 20, 30, 40, 50};
    constexpr std::array<std::uint64_t, 1> selected{20};
    const auto result = apply_selection_change(order, selected, 20,
        SelectionChangeMode::Extend, 40, true);
    assert(result);
    assert((result->selected_ids == std::vector<std::uint64_t>{20, 30, 40}));
    assert(result->anchor_id == 20);
}

void unknown_id_is_rejected() {
    constexpr std::array<std::uint64_t, 3> order{1, 2, 3};
    constexpr std::array<std::uint64_t, 0> selected{};
    const auto result = apply_selection_change(order, selected, std::nullopt,
        SelectionChangeMode::Replace, 99, true);
    assert(!result);
}

void removal_preserves_order_and_clears_empty_anchor() {
    constexpr std::array<std::uint64_t, 4> order{4, 1, 3, 2};
    constexpr std::array<std::uint64_t, 3> selected{1, 2, 4};
    const auto result = apply_selection_change(order, selected, 1,
        SelectionChangeMode::Remove, 1, true);
    assert(result);
    assert((result->selected_ids == std::vector<std::uint64_t>{4, 2}));
    assert(result->anchor_id == 4);

    constexpr std::array<std::uint64_t, 1> only{3};
    const auto cleared = apply_selection_change(order, only, 3,
        SelectionChangeMode::Remove, 3, true);
    assert(cleared);
    assert(cleared->selected_ids.empty());
    assert(!cleared->anchor_id);
}

void single_select_keeps_only_requested_id() {
    constexpr std::array<std::uint64_t, 4> order{8, 6, 7, 5};
    constexpr std::array<std::uint64_t, 2> selected{5, 8};
    const auto result = apply_selection_change(order, selected, 5,
        SelectionChangeMode::Add, 7, false);
    assert(result);
    assert((result->selected_ids == std::vector<std::uint64_t>{7}));
    assert(result->anchor_id == 7);
}
void reordered_ids_and_invalid_identity() {
    constexpr std::array<std::uint64_t, 4> order{30, 10, 40, 20};
    constexpr std::array<std::uint64_t, 1> selected{20};
    auto reverse = apply_selection_change(order, selected, 20,
        SelectionChangeMode::Extend, 10, true);
    assert(reverse);
    assert((reverse->selected_ids == std::vector<std::uint64_t>{10, 40, 20}));
    assert(reverse->anchor_id == 20);

    auto clear = apply_selection_change(order, selected, 20,
        SelectionChangeMode::Replace, std::nullopt, true);
    assert(clear && clear->selected_ids.empty() && !clear->anchor_id);
    assert(!apply_selection_change(order, selected, 20,
        SelectionChangeMode::Extend, std::nullopt, true));
    assert(!apply_selection_change(order, selected, 99,
        SelectionChangeMode::Extend, 10, true));
    constexpr std::array<std::uint64_t, 2> duplicate_selected{20, 20};
    assert(!apply_selection_change(order, duplicate_selected, 20,
        SelectionChangeMode::Replace, 10, true));
    constexpr std::array<std::uint64_t, 3> duplicate_order{20, 10, 20};
    assert(!apply_selection_change(duplicate_order, selected, 20,
        SelectionChangeMode::Replace, 10, true));
}
} // namespace

int main() {
    range_extension_uses_order_and_anchor();
    unknown_id_is_rejected();
    removal_preserves_order_and_clears_empty_anchor();
    single_select_keeps_only_requested_id();
    reordered_ids_and_invalid_identity();
    return 0;
}
