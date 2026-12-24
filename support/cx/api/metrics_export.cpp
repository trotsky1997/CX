// SPDX-License-Identifier: Apache-2.0
#include <cx/api/metrics_export.hpp>
#include <cx/http/model.hpp>

#include <span>
#include <utility>

namespace cx::api {
namespace {

void json_number(std::string& out, const char* name, std::uint64_t value) {
    out += '"';
    out += name;
    out += "\":";
    out += std::to_string(value);
    out += ',';
}

void prometheus_number(std::string& out, const char* name,
                       std::uint64_t value) {
    out += name;
    out += ' ';
    out += std::to_string(value);
    out += '\n';
}

cx::http::Response export_response(const MetricsSnapshot& snapshot,
                                   MetricsFormat format) {
    cx::http::Response response{};
    response.status = 200;
    const bool json = format == MetricsFormat::json;
    const auto payload = json ? metrics_json(snapshot) : metrics_prometheus(snapshot);
    const auto bytes = std::as_bytes(std::span<const char>(payload.data(), payload.size()));
    response.body.assign(bytes.begin(), bytes.end());
    (void)response.headers.set("Content-Type", json ? "application/json" :
        "text/plain; version=0.0.4; charset=utf-8");
    return response;
}

} // namespace

std::string metrics_json(const MetricsSnapshot& s) {
    std::string out = "{";
    json_number(out, "started", s.started);
    json_number(out, "completed", s.completed);
    json_number(out, "active", s.active);
    json_number(out, "handler_microseconds", s.handler_microseconds);
    json_number(out, "streaming", s.streaming);
    json_number(out, "exceptions", s.exceptions);
    out += "\"status_class\":[";
    for (std::size_t i = 0; i < s.status_class.size(); ++i) {
        if (i) out += ',';
        out += std::to_string(s.status_class[i]);
    }
    out += "]}";
    return out;
}

std::string metrics_prometheus(const MetricsSnapshot& s) {
    std::string out;
    out += "# TYPE cx_api_requests_started_total counter\n";
    prometheus_number(out, "cx_api_requests_started_total", s.started);
    out += "# TYPE cx_api_requests_completed_total counter\n";
    prometheus_number(out, "cx_api_requests_completed_total", s.completed);
    out += "# TYPE cx_api_requests_active gauge\n";
    prometheus_number(out, "cx_api_requests_active", s.active);
    out += "# TYPE cx_api_handler_microseconds_total counter\n";
    prometheus_number(out, "cx_api_handler_microseconds_total", s.handler_microseconds);
    out += "# TYPE cx_api_streaming_total counter\n";
    prometheus_number(out, "cx_api_streaming_total", s.streaming);
    out += "# TYPE cx_api_exceptions_total counter\n";
    prometheus_number(out, "cx_api_exceptions_total", s.exceptions);
    out += "# TYPE cx_api_responses_total counter\n";
    for (std::size_t i = 0; i < s.status_class.size(); ++i) {
        out += "cx_api_responses_total{class=\"";
        out += i == 0 ? "other" : std::to_string(i) + "xx";
        out += "\"} ";
        out += std::to_string(s.status_class[i]);
        out += '\n';
    }
    return out;
}

std::expected<void, AppError> add_metrics_route(
    App& app, std::string path, std::shared_ptr<Metrics> collector,
    MetricsFormat format) {
    if (!collector || (format != MetricsFormat::json && format != MetricsFormat::prometheus)) {
        return std::unexpected(AppError{AppErrorCode::invalid_metadata,
            "A metrics collector and valid format are required", std::nullopt});
    }
    RouteSpec spec;
    spec.method = "GET";
    spec.path = std::move(path);
    spec.include_in_schema = false;
    return app.add(std::move(spec),
        [collector = std::move(collector), format](const RequestContext&) {
            return export_response(collector->snapshot(), format);
        });
}

} // namespace cx::api
