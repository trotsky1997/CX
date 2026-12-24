#include <cx/logging.hpp>
#include <array>
#include <iostream>
#include <memory>

int main() {
    using namespace cx::logging;
    auto logger=std::make_shared<Logger>(Level::debug);
    auto terminal=std::make_shared<StreamSink>(std::clog,Format::text);
    if(!logger->add_sink(terminal)) return 1;
    ContextLogger app(logger,"example");
    const std::array fields{Field{"operation",std::string("startup")},Field{"attempt",std::uint64_t(1)}};
    auto context=app.with_fields(fields);
    if(!context) return 1;
    auto delivered=context->log(Level::info,"application started");
    if(!delivered||!delivered->failures.empty()) return 1;
    return logger->flush().failures.empty()?0:1;
}
