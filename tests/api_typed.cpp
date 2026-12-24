// SPDX-License-Identifier: Apache-2.0
#include <cx/api/typed.hpp>

#include <cstddef>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

struct Input {
    std::string name;
    int count{};
    static constexpr auto cx_fields() {
        return cx::model::fields(cx::model::field<&Input::name>("name"),
                                 cx::model::field<&Input::count>("count"));
    }
};

struct Output {
    std::string greeting;
    static constexpr auto cx_fields() {
        return cx::model::fields(cx::model::field<&Output::greeting>("greeting"));
    }
};

struct Context {
    cx::http::Request value;
    const cx::http::Request& request() const { return value; }
};

Context request(std::string_view body, std::string_view type = "application/json") {
    Context context;
    (void)context.value.headers.set("Content-Type", std::string(type));
    for (char ch : body) context.value.body.push_back(static_cast<std::byte>(ch));
    return context;
}

std::string body_text(const cx::http::Response& response) {
    std::string text;
    for (auto byte : response.body) text.push_back(static_cast<char>(byte));
    return text;
}

bool is_problem(const cx::http::Response& response, unsigned status) {
    const auto type = response.headers.first("content-type");
    return response.status == status && type && *type == "application/problem+json";
}

bool accepted_body() {
    auto context = request(R"({"name":"Mina","count":2})");
    auto callable = [](Input input, Context&) { return Output{input.name}; };
    auto response = cx::api::invoke_typed<Input, Output>(context, callable, 201);
    if (response.status != 201) return false;
    auto decoded = cx::http::decode_json<Output>(request(body_text(response)).value);
    return decoded && decoded->greeting == "Mina";
}

bool invalid_bodies() {
    bool called = false;
    auto callable = [&](Input) { called = true; return Output{}; };
    auto wrong_type = request(R"({"name":false,"count":"bad"})");
    auto response = cx::api::invoke_typed<Input, Output>(wrong_type, callable);
    const auto text = body_text(response);
    if (!is_problem(response, 422) || called || text.find("name") == std::string::npos ||
        text.find("count") == std::string::npos) return false;
    auto malformed = request("{");
    auto malformed_response = cx::api::invoke_typed<Input, Output>(malformed, callable);
    if ((malformed_response.status != 400 && malformed_response.status != 422) || called)
        return false;
    auto media = request("{}", "text/plain");
    auto media_response = cx::api::invoke_typed<Input, Output>(media, callable);
    return is_problem(media_response, 415) && !called;
}

bool server_failures() {
    auto context = request(R"({"name":"Mina","count":2})");
    auto throws = [](Input) -> Output { throw std::runtime_error("private detail"); };
    auto response = cx::api::invoke_typed<Input, Output>(context, throws);
    if (!is_problem(response, 500) || body_text(response).find("private detail") != std::string::npos)
        return false;
    auto large = [](Input) { return Output{std::string(200, 'x')}; };
    cx::http::JsonOptions options;
    options.max_bytes = 100;
    return is_problem(cx::api::invoke_typed<Input, Output>(context, large, 200, options), 500);
}

bool parameters() {
    auto number = cx::api::path_parameter<int>("id", "-42");
    auto partial = cx::api::path_parameter<int>("id", "12x");
    auto overflow = cx::api::path_parameter<int>("id", "999999999999999999999999999");
    auto missing = cx::api::path_parameter<std::string>("name", std::nullopt);
    if (!number || *number != -42 || partial || partial.error().offset != 2 ||
        overflow || overflow.error().code != "out_of_range" || missing ||
        missing.error().location != "path") return false;
    auto query = cx::http::Query::parse_utf8("flag=true&name=hello&n=1&n=2&bad=TRUE");
    if (!query) return false;
    auto flag = cx::api::query_parameter<bool>(*query, "flag");
    auto name = cx::api::query_parameter<std::string>(*query, "name");
    auto duplicate = cx::api::query_parameter<int>(*query, "n");
    auto bad = cx::api::query_parameter<bool>(*query, "bad");
    return flag && *flag && name && *name == "hello" && !duplicate &&
           duplicate.error().code == "duplicate" && !bad && bad.error().code == "invalid_boolean";
}

struct RecordingApp {
    std::optional<cx::api::RouteSpec> route;
    void add(cx::api::RouteSpec spec, cx::api::Handler) { route = std::move(spec); }
};

bool route_metadata() {
    RecordingApp app;
    cx::api::RouteSpec spec{};
    cx::api::add_typed<Input, Output>(app, std::move(spec),
        [](Input input) { return Output{std::move(input.name)}; }, 201);
    return app.route && app.route->request_body && !app.route->responses.empty() &&
           app.route->responses.back().status == 201 && app.route->responses.back().body.has_value();
}

} // namespace

int main() {
    return accepted_body() && invalid_bodies() && server_failures() && parameters() &&
           route_metadata() ? 0 : 1;
}
