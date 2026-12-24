// SPDX-License-Identifier: Apache-2.0
#include <cx/api.hpp>
#include <cx/api_logging.hpp>
#include <cx/logging/sinks.hpp>

#include <cassert>
#include <stdexcept>

using namespace cx::api;
using namespace cx::logging;

namespace {

const FieldValue& field(const Event& event,std::string_view name) {
    for(const auto& item:event.fields)
        if(item.name==name) return item.value;
    throw std::runtime_error("missing log field");
}

RouteSpec route(std::string path,std::string id) {
    RouteSpec spec;
    spec.path=std::move(path);
    spec.operation_id=std::move(id);
    return spec;
}

void access_events() {
    auto logger=std::make_shared<Logger>();
    auto sink=std::make_shared<MemorySink>(16);
    assert(logger->add_sink(sink));

    App app;
    auto middleware=access_log(logger);
    assert(middleware && app.use(std::move(*middleware)));
    assert(app.add(route("/health","health"),[](const RequestContext&) {
        return cx::http::Response{};
    }));
    assert(app.add(route("/failed","failed"),[](const RequestContext&)->cx::http::Response {
        throw std::runtime_error("private detail");
    }));
    assert(app.add(route("/stream","stream"),[](const RequestContext&) {
        cx::http::Response response;
        response.stream=cx::http::ResponseStream::own([]()->cx::http::ChunkResult {
            return std::optional<std::vector<std::byte>>{};
        });
        return response;
    }));
    TestClient client(app);
    TestRequest health("GET","/health");
    health.query("token","local-value").header("Authorization","local-value");
    auto result=client.send(health);
    assert(result && result->response.status==200);
    auto missing=client.send(TestRequest("GET","/missing"));
    assert(missing && missing->response.status==404);
    auto failed=client.send(TestRequest("GET","/failed"));
    assert(failed && failed->response.status==500);
    auto stream=client.send(TestRequest("GET","/stream"));
    assert(stream && stream->response.status==200);
    const auto events=sink->snapshot();
    assert(events.size()==4);
    assert(events[0].level==Level::info && events[1].level==Level::warn && events[2].level==Level::error);
    assert(events[0].category=="cx.api.access");
    assert(events[0].message=="HTTP response prepared");
    assert(std::get<std::string>(field(events[0],"path"))=="/health");
    assert(std::get<std::string>(field(events[0],"method"))=="GET");
    assert(std::get<std::uint64_t>(field(events[2],"status"))==500);
    assert(std::holds_alternative<std::uint64_t>(field(events[0],"handler_us")));
    assert(!std::get<bool>(field(events[0],"streaming")));
    assert(std::get<bool>(field(events[3],"streaming")));
}

void options_and_sink_failure() {
    assert(!access_log({}));
    auto logger=std::make_shared<Logger>();
    auto sink=std::make_shared<MemorySink>(1);
    assert(logger->add_sink(sink));

    AccessLogOptions options;
    options.include_path=false;
    auto middleware=access_log(logger,options);
    assert(middleware);
    App app;
    assert(app.use(std::move(*middleware)));
    TestClient client(app);
    assert(client.send(TestRequest("GET","/one")));
    auto events=sink->snapshot();
    assert(events.size()==1);
    for(const auto& item:events[0].fields) assert(item.name!="path");
    // A full logging sink still allows the actual HTTP response.
    auto other=client.send(TestRequest("GET","/two"));
    assert(other && other->response.status==404);
}

} // namespace

int main() {
    access_events();
    options_and_sink_failure();
}
