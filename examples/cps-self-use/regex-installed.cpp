// SPDX-License-Identifier: Apache-2.0
#include <cx/core/owned_text.hpp>
#include <cx/regex.hpp>
#include <cx/logging.hpp>
#include <memory>
#include <iostream>

int main() {
    auto source=cx::Text::from_utf8("feature42");
    auto expression=cx::Text::from_utf8("[a-z]+[0-9]+");
    if(!source || !expression) return 1;
    auto pattern_view=expression->view(), source_view=source->view();
    if(!pattern_view || !source_view) return 2;
    cx::CompiledPatternOptions options;
    options.engine=cx::RegexEngine::linear;
    auto pattern=cx::CompiledPattern::compile(*pattern_view,options);
    if(!pattern) return 3;
    auto matched=pattern->full_match(*source_view);
    if(!matched || !matched->has_value()) return 4;
    auto sink=std::make_shared<cx::logging::RingSink>(4);
    cx::logging::Logger logger;
    if(!logger.add_sink(sink)) return 5;
    auto delivery=logger.log(cx::logging::Level::info,"regex",source->utf8());
    if(!delivery || delivery->delivered!=1 || sink->snapshot().front().message!="feature42") return 6;
    std::cout<<"Installed CX Core Regex and Logging consumer ran successfully\n";
}
