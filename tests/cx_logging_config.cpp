// SPDX-License-Identifier: Apache-2.0
#include "../src/logging_config.hpp"
#include <cassert>
#include <sstream>

namespace {
using namespace cx;
namespace config = cx::logging_config;

void rejected(const Json &j) {
    bool caught = false;
    try { (void)config::parse(j); }
    catch (const internal::Failure &e) {
        caught = true;
        assert(e.code == "logging.config");
    }
    assert(caught);
}
} // namespace

int main() {
    using namespace cx;
    namespace config = cx::logging_config;
    Temp temp;
    std::ostringstream stream;
    auto absent = config::make_logger(config::parse(nullptr), temp.dir, stream);
    assert(!absent->enabled(logging::Level::fatal));
    assert(stream.str().empty());

    auto settings = config::parse(Json{{"level", "warn"}, {"output", "stderr"},
                                       {"format", "json-lines"}});
    auto logger = config::make_logger(settings, temp.dir, stream);
    assert(logger->log(logging::Level::info, "build", "hidden"));
    assert(stream.str().empty());
    assert(logger->log(logging::Level::error, "build", "visible"));
    assert(stream.str().find("visible") != string::npos);

    auto filtered = config::make_logger(config::parse(Json{{"level", "debug"},
        {"category_regex", "build"}}), temp.dir, stream);
    auto before = stream.str();
    assert(filtered->log(logging::Level::info, "other", "excluded"));
    assert(stream.str() == before);
    assert(filtered->log(logging::Level::info, "build", "included"));
    assert(stream.str().find("included") != string::npos);

    auto categorized=config::parse(Json{{"level","warn"},{"categories",Json::array({
        {{"pattern","build[.]quiet"},{"level","off"}},
        {{"pattern","build[.].*"},{"level","debug"}}})}});
    auto category_logger=config::make_logger(categorized,temp.dir,stream);
    assert(category_logger->log(logging::Level::debug,"build.compile","debug-visible"));
    assert(category_logger->log(logging::Level::fatal,"build.quiet","quiet-hidden"));
    assert(category_logger->log(logging::Level::info,"other","fallback-hidden"));
    assert(stream.str().find("debug-visible")!=string::npos);
    assert(stream.str().find("quiet-hidden")==string::npos);
    assert(stream.str().find("fallback-hidden")==string::npos);

    auto asynchronous=config::parse(Json{{"level","debug"},{"async",{{"capacity",8},{"overflow","block"}}}});
    assert(asynchronous.async && asynchronous.async->capacity==8);
    {
        auto async_logger=config::make_logger(asynchronous,temp.dir,stream);
        assert(async_logger->log(logging::Level::info,"build","async-visible"));
        assert(async_logger->flush().failures.empty());
    }
    assert(stream.str().find("async-visible")!=string::npos);
    rejected(Json{{"async",{{"capacity",0}}}});

    {
        auto process_logger=config::make_logger(config::parse(Json{{"level","debug"},
            {"format","json-lines"}}),temp.dir,stream);
        config::ToolLogScope active(process_logger.get());
        const internal::ProcessResult result{7,"caller-owned stdout","caller-owned stderr"};
        config::tool_process_finished(path("tools/cxc"),result,true,std::chrono::microseconds(42));
        assert(process_logger->flush().failures.empty());
        const auto events=stream.str();
        assert(events.find("cx.process")!=string::npos);
        assert(events.find("stdoutBytes")!=string::npos);
        assert(events.find("caller-owned stdout")==string::npos);
    }
    auto file_settings = config::parse(Json{{"level", "info"}, {"output", "file"},
        {"file", "events.log"}, {"format", "json-lines"}, {"max_bytes", 4096},
        {"retained", 2}, {"category_regex", "build"}});
    {
        auto file_logger = config::make_logger(file_settings, temp.dir, stream);
        assert(file_logger->log(logging::Level::info, "build", "file event"));
        assert(file_logger->flush().failures.empty());
    }
    assert(read(temp.dir / "events.log").find("file event") != string::npos);

    auto timed = config::parse(Json{{"output","file"},{"file","events.log"},
        {"rotate_seconds",60},{"retained",2}});
    assert(timed.rotation.max_age == std::chrono::seconds(60));
    rejected(Json{{"output","file"},{"file","events.log"},{"rotate_seconds",60}});
    int tool_calls=0;
    assert(config::logged_tool(temp.dir,"cxlint","local",[&] { ++tool_calls; return 5; })==5);
    auto manifest=temp.dir / "cx.toml";
    write(manifest,"[package]\nname = \"logging-tool\"\n[logging]\nlevel = \"info\"\nformat = \"json-lines\"\noutput = \"file\"\nfile = \"tool-events.log\"\n");
    assert(config::logged_tool(temp.dir,"cxlint","local",[&] { ++tool_calls; return 0; })==0);
    assert(tool_calls==2);
    assert(read(temp.dir / "tool-events.log").find("cxlint")!=string::npos);
    rejected(Json::array());
    rejected(Json{{"level", "verbose"}});
    rejected(Json{{"level", 2}});
    rejected(Json{{"output", "file"}});
    rejected(Json{{"output", "file"}, {"file", "../outside.log"}});
    rejected(Json{{"format", "xml"}});
    rejected(Json{{"max_bytes", -1}});
    rejected(Json{{"output", "file"}, {"file", "events.log"}, {"max_bytes", 12}});
    rejected(Json{{"unexpected", true}});

    bool bad_regex = false;
    try {
        auto bad = config::parse(Json{{"level", "info"}, {"output", "file"},
            {"file", "never-created.log"}, {"category_regex", "["}});
        (void)config::make_logger(bad, temp.dir, stream);
    } catch (const internal::Failure &e) {
        bad_regex = true;
        assert(e.code == "logging.config");
    }
    assert(bad_regex);
    assert(!fs::exists(temp.dir / "never-created.log"));
}
