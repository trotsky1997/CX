// SPDX-License-Identifier: Apache-2.0
#include <cx/gpui/logging.hpp>
#include <cx/logging/ring_sink.hpp>
#include <array>
#include <cassert>
int main() {
    auto logger=std::make_shared<cx::logging::Logger>();
    auto ring=std::make_shared<cx::logging::RingSink>(2);
    assert(logger->add_sink(ring));
    cx::gpui::UiLog ui(logger);
    std::array<cx::logging::Field,1> fields{{{"rows",std::uint64_t{4}}}};
    assert(ui.record(cx::logging::Level::info,"table.updated",fields));
    fields[0].value=std::uint64_t{99};
    auto snapshot=ring->snapshot();
    assert(snapshot.size()==1 && snapshot[0].category=="cx.gpui");
    assert(std::get<std::uint64_t>(snapshot[0].fields[0].value)==4);
    assert(ui.record(cx::logging::Level::info,"frame.submitted"));
    assert(ui.record(cx::logging::Level::info,"window.closed"));
    snapshot=ring->snapshot();
    assert(snapshot.size()==2 && snapshot[0].message=="frame.submitted" && ring->overwritten()==1);
    cx::gpui::UiLog disabled;
    assert(disabled.record(cx::logging::Level::info,"optional"));
}
