// SPDX-License-Identifier: Apache-2.0
#include <cx/core/text_newline_normalization.hpp>
#include <cx/logging.hpp>

#include <iostream>
#include <memory>

int main() {
    auto input=cx::Text::from_utf8("started\r\nfinished");
    if(!input) return 1;
    auto view=input->view();
    if(!view) return 2;
    auto normalized=cx::TextNewlineNormalization::create(*view);
    if(!normalized || normalized->text().utf8()!="started\nfinished") return 3;
    auto sink=std::make_shared<cx::logging::RingSink>(4);
    cx::logging::Logger logger;
    if(!logger.add_sink(sink)) return 4;
    auto delivery=logger.log(cx::logging::Level::info,"installed",normalized->text().utf8());
    if(!delivery || !delivery->accepted || delivery->delivered!=1) return 5;
    auto events=sink->snapshot();
    if(events.size()!=1 || events[0].message!="started\nfinished") return 6;
    std::cout<<"Installed CX Core and Logging consumer ran successfully\n";
    return 0;
}
