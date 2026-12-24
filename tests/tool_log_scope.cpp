#include "../src/logging_config.hpp"
#include <cassert>
int main(){
    using namespace cx;
    logging::Logger outer(logging::Level::debug),inner(logging::Level::debug);
    auto a=std::make_shared<logging::MemorySink>(8),b=std::make_shared<logging::MemorySink>(8);
    assert(outer.add_sink(a)&&inner.add_sink(b));
    logging_config::tool_event(logging::Level::info,"cx.test","outside");
    {
        logging_config::ToolLogScope scope(&outer);
        logging_config::tool_event(logging::Level::info,"cxlsp.protocol","received");
        {
            logging_config::ToolLogScope child(&inner);
            logging_config::tool_event(logging::Level::warn,"cxdap.protocol","failed");
        }
        logging_config::tool_event(logging::Level::info,"cxdbg.session","finished");
    }
    assert(a->snapshot().size()==2&&b->snapshot().size()==1);
    logging_config::tool_event(logging::Level::info,"cx.test","outside");
    assert(a->snapshot().size()==2);
}
