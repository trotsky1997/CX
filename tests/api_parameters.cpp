// SPDX-License-Identifier: Apache-2.0
#include <cx/api/parameters.hpp>
#include <cx/api/openapi.hpp>
#include <cx/api/typed.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace {
using namespace cx::api;
template<class T> void require(const T& value) { if (!static_cast<bool>(value)) std::abort(); }
std::string body_text(const cx::http::Response& response) {
    std::string out;
    for (const auto byte : response.body) out.push_back(static_cast<char>(std::to_integer<unsigned char>(byte)));
    return out;
}
cx::http::Response text(std::string value) {
    cx::http::Response response;
    for (const unsigned char ch : value) response.body.push_back(static_cast<std::byte>(ch));
    return response;
}
std::unique_ptr<RequestContext> make_context(cx::http::Request request,
    cx::http::RouteParams params = {}) {
    const auto mark = request.target.find('?');
    const auto raw = mark == request.target.npos ? std::string_view{} : std::string_view(request.target).substr(mark + 1);
    cx::http::QueryOptions options; options.plus_as_space = true;
    auto query = cx::http::Query::parse_utf8(raw, options); require(query);
    cx::http::Cookies cookies;
    for (const auto field : request.headers.all("Cookie")) require(cookies.parse(field));
    return std::make_unique<RequestContext>(request, std::move(params), std::move(*query), nullptr, std::move(cookies));
}
RouteSpec route(std::string path, std::string operation) {
    RouteSpec spec; spec.path = std::move(path); spec.operation_id = std::move(operation);
    spec.responses.push_back({200, "Success", {}});
    return spec;
}
const cx::json::value& schema_for(const cx::json::value& doc, const cx::json::value& parameter) {
    const auto& schema = parameter.at("schema");
    const auto ref = schema.at("$ref").as<std::string>();
    constexpr std::string_view prefix = "#/components/schemas/";
    require(ref.starts_with(prefix));
    return doc.at("components").at("schemas").at(ref.substr(prefix.size()));
}

void scalar_and_optional_conversion() {
    auto minimum = parse_parameter<std::int8_t>("-128", "query", "n");
    auto maximum = parse_parameter<std::int8_t>("127", "query", "n");
    auto small_overflow = parse_parameter<std::int8_t>("128", "query", "n");
    auto full_unsigned = parse_parameter<std::uint64_t>("18446744073709551615", "header", "n");
    auto unsigned_overflow = parse_parameter<std::uint64_t>("18446744073709551616", "header", "n");
    require(minimum && *minimum == -128 && maximum && *maximum == 127);
    require(!small_overflow && small_overflow.error().code == "out_of_range");
    require(full_unsigned && *full_unsigned == std::numeric_limits<std::uint64_t>::max());
    require(!unsigned_overflow && unsigned_overflow.error().code == "out_of_range");
    require(!parse_parameter<unsigned>("-1", "query", "n"));
    require(!parse_parameter<int>("+1", "query", "n"));
    require(!parse_parameter<int>(" 1", "query", "n"));
    const auto partial = parse_parameter<int>("12x", "query", "n");
    require(!partial && partial.error().code == "invalid_integer" && partial.error().offset == 2);
    const auto real = parse_parameter<double>("-1.25e2", "query", "number");
    const auto small = parse_parameter<float>("2.5", "query", "number");
    require(real && *real == -125 && small && *small == 2.5f);
    require(!parse_parameter<double>("1,5", "query", "number"));
    require(!parse_parameter<double>("2.0x", "query", "number"));
    require(!parse_parameter<double>("nan", "query", "number"));
    require(!parse_parameter<double>("inf", "query", "number"));
    const auto huge = parse_parameter<double>("1e999", "query", "number");
    require(!huge && huge.error().code == "out_of_range");
    const auto missing = parse_parameter<std::optional<double>>({}, "query", "number");
    const auto empty_number = parse_parameter<std::optional<double>>("", "query", "number");
    const auto empty_string = parse_parameter<std::optional<std::string>>("", "query", "label");
    require(missing && !missing->has_value());
    require(!empty_number && empty_number.error().code == "invalid_number");
    require(empty_string && empty_string->has_value() && (**empty_string).empty());
    require(parse_parameter<bool>("true", "query", "flag").value());
    require(!parse_parameter<bool>("false", "query", "flag").value());
    require(!parse_parameter<bool>("TRUE", "query", "flag"));
    // Previous raw-value entry points retain their already-decoded contract.
    require(path_parameter<int>("id", "-42").value() == -42);
}

void context_locations_and_decoding() {
    cx::http::Request request;
    request.target = "/items/%34%32?q=alpha%252Bbeta+gamma&n=2.5&empty=&bare";
    require(request.headers.set("X-Count", "7"));
    require(request.headers.set("X-Literal", "raw%2F+value"));
    require(request.headers.set("Cookie", "theme=dark; retries=3; enabled=true; raw=a%2Bb"));
    auto context = make_context(std::move(request), {{"id", "%34%32"}, {"name", "a+b%2Fc"}});
    require(path_parameter<int>(*context, "id").value() == 42);
    require(path_parameter<std::string>(*context, "name").value() == "a+b/c");
    require(query_parameter<std::string>(*context, "q").value() == "alpha%2Bbeta gamma");
    require(query_parameter<double>(*context, "n").value() == 2.5);
    require(header_parameter<int>(*context, "x-count").value() == 7);
    require(header_parameter<std::string>(*context, "X-Literal").value() == "raw%2F+value");
    require(cookie_parameter<std::string>(*context, "theme").value() == "dark");
    require(cookie_parameter<int>(*context, "retries").value() == 3);
    require(cookie_parameter<bool>(*context, "enabled").value());
    require(cookie_parameter<std::string>(*context, "raw").value() == "a%2Bb");
    require(query_parameter<std::string>(*context, "empty").value().empty());
    const auto bare = query_parameter<std::optional<std::string>>(*context, "bare");
    require(!bare && bare.error().code == "missing_value");
    require(!query_parameter<std::optional<int>>(*context, "absent").value());
    require(!header_parameter<std::optional<int>>(*context, "absent").value());
    require(!cookie_parameter<std::optional<int>>(*context, "absent").value());
    const auto absent_path = path_parameter<std::optional<int>>(*context, "absent");
    require(!absent_path && absent_path.error().code == "missing");
    const auto owned = bind_parameters(*context, path<std::string>("name"), query<std::string>("q"),
        header<std::string>("X-Literal"), cookie<std::string>("theme"));
    require(owned); context.reset();
    require(std::get<0>(*owned) == "a+b/c" && std::get<1>(*owned) == "alpha%2Bbeta gamma");
    require(std::get<2>(*owned) == "raw%2F+value" && std::get<3>(*owned) == "dark");
    auto bad = make_context({}, {{"bad", "%GG"}, {"nul", "%00"}});
    require(!path_parameter<std::string>(*bad, "bad"));
    require(path_parameter<std::string>(*bad, "nul").error().code == "invalid_encoding");
}

void duplicate_scalar_fields_are_explicit() {
    cx::http::Request request; request.target = "/?n=1&n=1&bare&bare=2&N=3";
    require(request.headers.append("X-Count", "1"));
    require(request.headers.append("x-count", "1"));
    require(request.headers.append("X-List", "1,2"));
    require(request.headers.append("Cookie", "session=one; Session=upper"));
    require(request.headers.append("Cookie", "session=two"));
    auto context = make_context(std::move(request));
    const auto number = query_parameter<std::optional<int>>(*context, "n");
    const auto bare = query_parameter<int>(*context, "bare");
    const auto repeated_header = header_parameter<int>(*context, "X-COUNT");
    const auto repeated_cookie = cookie_parameter<std::string>(*context, "session");
    require(!number && number.error().code == "duplicate");
    require(!bare && bare.error().code == "duplicate");
    require(!repeated_header && repeated_header.error().code == "duplicate");
    require(!repeated_cookie && repeated_cookie.error().code == "duplicate");
    require(query_parameter<int>(*context, "N").value() == 3);
    require(cookie_parameter<std::string>(*context, "Session").value() == "upper");
    require(header_parameter<std::string>(*context, "X-List").value() == "1,2");
    require(!header_parameter<int>(*context, "X-List")); // A single comma value is not split into scalars.
}

void batch_errors_and_problem_fields() {
    cx::http::Request request; request.target = "/?limit=12x";
    require(request.headers.set("X-Enabled", "private-input-value"));
    auto context = make_context(std::move(request), {{"id", "42"}});
    const auto bound = bind_parameters(*context, path<int>("id"), query<int>("limit"),
        header<bool>("X-Enabled"), cookie<int>("missing"));
    require(!bound && bound.error().size() == 3);
    require(bound.error()[0].location == "query" && bound.error()[0].name == "limit" && bound.error()[0].offset == 2);
    require(bound.error()[1].location == "header" && bound.error()[1].code == "invalid_boolean");
    require(bound.error()[2].location == "cookie" && bound.error()[2].code == "missing");
    const auto response = parameter_error_response(bound.error());
    const auto text = body_text(response);
    require(response.status == 422 && response.headers.first("Content-Type") == "application/problem+json");
    require(text.find("query.limit") != text.npos && text.find("header.X-Enabled") != text.npos);
    require(text.find("cookie.missing") != text.npos && text.find("private-input-value") == text.npos);
}

void actual_app_dispatch_and_metadata() {
    App app; unsigned calls = 0;
    auto spec = route("/items/{id}", "parameters");
    // A matching old metadata entry is replaced by the same runtime descriptor.
    spec.parameters.push_back({"id", ParameterLocation::path, true, cx::json::object{{"type", "string"}}, "Item identifier"});
    require(add_parameters(app, std::move(spec),
        std::tuple{path<std::uint64_t>("id"), query<std::optional<double>>("scale"),
            header<int>("X-Count"), cookie<std::optional<std::string>>("theme")},
        [&](const RequestContext& context, std::uint64_t id, std::optional<double> scale,
            int count, std::optional<std::string> theme) {
            ++calls; require(context.request().method == "GET");
            return text(std::to_string(id) + ":" + (scale ? "scaled" : "plain") + ":" +
                std::to_string(count) + ":" + theme.value_or("absent"));
        }));
    cx::http::Request request; request.target = "/items/%34%32?scale=2.5";
    require(request.headers.set("x-count", "7"));
    require(request.headers.set("Cookie", "theme=dark"));
    auto response = app.dispatch(request);
    require(response.status == 200 && body_text(response) == "42:scaled:7:dark" && calls == 1);
    request.target = "/items/42"; request.headers.erase("Cookie");
    require(body_text(app.dispatch(request)) == "42:plain:7:absent" && calls == 2);
    request.target = "/items/42?scale=2&scale=3";
    response = app.dispatch(request);
    require(response.status == 422 && body_text(response).find("query.scale") != std::string::npos && calls == 2);
    request.target = "/items/42?scale=nan";
    response = app.dispatch(request); require(response.status == 422 && calls == 2);
    request.target = "/items/42"; request.headers.erase("X-Count");
    response = app.dispatch(request);
    require(response.status == 422 && body_text(response).find("header.X-Count") != std::string::npos && calls == 2);
    require(request.headers.set("X-Count", "7")); request.target = "/items/not-a-number";
    response = app.dispatch(request);
    require(response.status == 422 && body_text(response).find("path.id") != std::string::npos && calls == 2);

    const auto doc = openapi_document(app, {"Parameters", "1.0", {}});
    const auto& operation = doc.at("paths").at("/items/{id}").at("get");
    const auto& parameters = operation.at("parameters").as<cx::json::array>();
    require(parameters.size() == 4);
    require(parameters[0].at("in").as<std::string>() == "path" && parameters[0].at("required").as<bool>());
    require(parameters[0].at("description").as<std::string>() == "Item identifier");
    const auto& id_schema = schema_for(doc, parameters[0]);
    require(id_schema.at("type").as<std::string>() == "integer");
    require(id_schema.at("maximum").as<std::uint64_t>() == std::numeric_limits<std::uint64_t>::max());
    require(!id_schema.as<cx::json::object>().contains("format"));
    require(!parameters[1].at("required").as<bool>() && schema_for(doc, parameters[1]).at("format").as<std::string>() == "double");
    require(parameters[2].at("in").as<std::string>() == "header" && schema_for(doc, parameters[2]).at("format").as<std::string>() == "int32");
    require(parameters[3].at("in").as<std::string>() == "cookie" && !parameters[3].at("required").as<bool>());
    require(schema_for(doc, parameters[3]).at("type").as<std::string>() == "string");
    require(operation.at("responses").as<cx::json::object>().contains("200"));
    require(operation.at("responses").at("422").at("content").as<cx::json::object>().contains("application/problem+json"));
}

void app_missing_value_private_failure_and_descriptor_duplicates() {
    App app; unsigned calls = 0;
    require(add_parameters(app, route("/number", "number"), std::tuple{query<int>("number")},
        [&](int) { ++calls; return text("ok"); }));
    cx::http::Request request; request.target = "/number?number";
    const auto bare = app.dispatch(request);
    require(bare.status == 422 && body_text(bare).find("missing_value") != std::string::npos && calls == 0);
    request.target = "/number?number=1x";
    require(app.dispatch(request).status == 422 && calls == 0);
    require(add_parameters(app, route("/throws", "throws"), std::tuple{query<std::optional<int>>("number")},
        [](std::optional<int>) -> cx::http::Response { throw std::runtime_error("private handler detail"); }));
    request.target = "/throws";
    const auto failure = app.dispatch(request);
    require(failure.status == 500 && body_text(failure).find("private handler detail") == std::string::npos);
    auto duplicate = add_parameters(app, route("/duplicate", "duplicate"),
        std::tuple{header<int>("X-Count"), header<int>("x-count")},
        [](int, int) { return text("must not register"); });
    require(!duplicate && duplicate.error().code == AppErrorCode::invalid_metadata);
}

void typed_route_keeps_owning_stream_context() {
    App app;
    require(add_parameters(app, route("/stream/{id}", "typedStream"),
        std::tuple{path<int>("id"), query<std::optional<std::string>>("note")},
        [](const RequestContext& context, int id, std::optional<std::string> note) {
            cx::http::Response response;
            response.stream = cx::http::ResponseStream::own(
                [&context, id, note = std::move(note), emitted = false]() mutable -> cx::http::ChunkResult {
                    if (std::exchange(emitted, true)) return std::optional<std::vector<std::byte>>{};
                    return std::optional<std::vector<std::byte>>(
                        text(context.request().target + ":" + std::to_string(id) + ":" + note.value_or("none")).body);
                });
            return response;
        }));
    cx::http::Response response;
    {
        cx::http::Request request; request.target = "/stream/%34%32?note=hello+world";
        response = app.dispatch(request);
    }
    require(response.stream && response.stream->producer);
    auto first = response.stream->producer(); require(first && first->has_value());
    cx::http::Response payload; payload.body = std::move(**first);
    require(body_text(payload) == "/stream/%34%32?note=hello+world:42:hello world");
    auto end = response.stream->producer(); require(end && !end->has_value());
    response.stream.reset();
}
} // namespace

int main() {
    scalar_and_optional_conversion();
    context_locations_and_decoding();
    duplicate_scalar_fields_are_explicit();
    batch_errors_and_problem_fields();
    actual_app_dispatch_and_metadata();
    app_missing_value_private_failure_and_descriptor_duplicates();
    typed_route_keeps_owning_stream_context();
}
