// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/logging.hpp>
#include <array>
#include <iostream>
#include <memory>

namespace logging_cpp2_demo {
inline bool attach(cx::logging::Logger& logger) {
    return logger.add_sink(std::make_shared<cx::logging::StreamSink>(std::cerr,cx::logging::Format::json_lines)).has_value();
}
inline int emit(cx::logging::Logger& logger) {
    const std::array fields{cx::logging::Field{"language",std::string("Cpp2")}};
    auto event=logger.log(cx::logging::Level::info,"example.cpp2","native logging",fields);
    if(!event || !event->failures.empty()) return 1;
    return logger.flush().failures.empty()?0:1;
}
}
