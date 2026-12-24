// SPDX-License-Identifier: Apache-2.0
#include <cx/gpui/logging_view.hpp>
#include <cx/logging/logger.hpp>

#include <cassert>
#include <memory>

int main() {
    using namespace cx;
    using logging::Level;

    gpui::LoggingViewModel empty;
    assert(empty.rows().empty());
    assert(!empty.select(1));
    assert(empty.select(std::nullopt));

    auto ring = std::make_shared<logging::RingSink>(3);
    logging::Logger logger(Level::info);
    const auto added = logger.add_sink(ring);
    assert(added);
    const auto emit = [&](Level level, const char* category, const char* message) {
        const auto result = logger.log(level, category, message);
        assert(result && result->failures.empty());
    };

    emit(Level::info, "editor", "Opened");
    emit(Level::info, "storage", "Saved");
    emit(Level::info, "editor", "Changed");
    gpui::LoggingViewModel view(ring, 2);
    assert(view.retained_count() == 3);
    assert(view.matching_count() == 3);
    assert(view.omitted_count() == 1);
    assert(view.rows().size() == 2);
    assert(view.rows()[0].message == "Saved");
    const auto sequence = view.rows()[1].sequence;
    assert(view.select(sequence));
    assert(view.selected() && view.selected()->message == "Changed");

    emit(Level::info, "editor", "Closed");
    // The view owns its snapshot until refreshed.
    assert(view.rows()[0].message == "Saved");
    view.refresh();
    assert(view.overwritten() == 1);
    assert(view.selected_sequence() == sequence);
    assert(view.rows()[0].message == "Changed");

    gpui::LoggingViewFilter filter;
    filter.level = Level::info;
    filter.category = "EDIT";
    filter.text = "clos";
    view.set_filter(filter);
    assert(view.rows().size() == 1);
    assert(view.rows()[0].message == "Closed");
    assert(!view.selected());
    assert(!view.select(sequence));
    filter.text = "absent";
    view.set_filter(filter);
    assert(view.rows().empty());
    assert(view.matching_count() == 0);
    assert(view.overwritten() == 1);

    view.set_filter({});
    view.set_max_rows(0);
    assert(view.rows().empty());
    assert(view.omitted_count() == 3);
    view.set_max_rows(10);
    assert(view.rows().size() == 3);
    ring->clear();
    view.refresh();
    assert(view.rows().empty());
    assert(view.retained_count() == 0);
}
