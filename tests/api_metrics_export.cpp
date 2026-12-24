// SPDX-License-Identifier: Apache-2.0
#include <cx/api/metrics_export.hpp>
#include <cx/http/model.hpp>

#include <cassert>
#include <chrono>
#include <memory>
#include <string>

namespace {

cx::http::Response get(cx::api::App& app, const std::string& path) {
    cx::http::Request request{};
    request.method = "GET";
    request.target = path;
    return app.dispatch(request);
}

std::string response_text(const cx::http::Response& response) {
    return std::string(reinterpret_cast<const char*>(response.body.data()), response.body.size());
}

void ordinary_dispatch_test() {
    using namespace cx::api;
    using namespace std::chrono;

    App app;
    auto collector = std::make_shared<Metrics>();
    RouteSpec ordinary;
    ordinary.path = "/ordinary";
    auto added = app.add(std::move(ordinary), [](const RequestContext&) {
        cx::http::Response response{};
        response.status = 201;
        return response;
    });
    assert(added);
    auto middleware = app.use(metrics(collector));
    assert(middleware);
    auto json_route = add_metrics_route(app, "/chosen-json", collector, MetricsFormat::json);
    auto text_route = add_metrics_route(app, "/chosen-text", collector, MetricsFormat::prometheus);
    assert(json_route && text_route);

    auto response = get(app, "/ordinary");
    assert(response.status == 201);
    const auto before = collector->snapshot();
    assert(before.started == 1 && before.completed == 1 && before.active == 0);
    assert(before.status_class[2] == 1);

    // The export request itself is active while its handler takes the snapshot.
    auto json = get(app, "/chosen-json");
    assert(json.status == 200);
    assert(response_text(json).find("\"started\":2") != std::string::npos);
    assert(response_text(json).find("\"completed\":1") != std::string::npos);
    assert(response_text(json).find("\"active\":1") != std::string::npos);
    assert(response_text(json).find("\"status_class\":[0,0,1,0,0,0]") != std::string::npos);

    auto text = get(app, "/chosen-text");
    assert(text.status == 200);
    assert(response_text(text).find("cx_api_requests_started_total 3\n") != std::string::npos);
    assert(response_text(text).find("cx_api_responses_total{class=\"2xx\"} 2\n") != std::string::npos);
    assert(collector->snapshot().completed == 3);
}

void snapshot_test() {
    cx::api::Metrics collector;
    collector.begin();
    collector.finish(503, true, true, std::chrono::microseconds(42));
    auto snapshot = collector.snapshot();
    auto json = cx::api::metrics_json(snapshot);
    auto text = cx::api::metrics_prometheus(snapshot);
    assert(json.find("\"handler_microseconds\":42") != std::string::npos);
    assert(json.find("\"streaming\":1") != std::string::npos);
    assert(json.find("\"exceptions\":1") != std::string::npos);
    assert(text.find("cx_api_handler_microseconds_total 42\n") != std::string::npos);
    assert(text.find("cx_api_responses_total{class=\"5xx\"} 1\n") != std::string::npos);
    assert(text.find("cx_api_streaming_total 1\n") != std::string::npos);
}

} // namespace

int main() {
    ordinary_dispatch_test();
    snapshot_test();
}
